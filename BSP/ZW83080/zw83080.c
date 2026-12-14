#include "main.h"
#include "zw83080.h"
#include <string.h>

/* ============================================================================
 * ZW83080 端口层：驱动里唯一接触硬件的文件
 *
 * 引脚分配
 *   PC12 : UART5_TX   MCU -> 模组 RX
 *   PD2  : UART5_RX   模组 TX -> MCU
 *   PC13 : TOUCH_OUT  由应用层检测触摸
 *
 * 接收为什么直接读寄存器而不用 HAL_UART_Receive_IT：
 *   HAL_UART_IRQHandler 在“只有帧错误(FE)或噪声(NE)、没有溢出(ORE)”时不会去读 DR，
 *   RXNE 会一直保持，中断被反复进入，主循环得不到运行。
 *   这里先读 SR 再读 DR，一次清掉 RXNE / ORE / NE / FE / PE，不会出现上述情况。
 * ========================================================================== */

#define ZW83080_TX_PORT             GPIOC
#define ZW83080_TX_PIN              GPIO_PIN_12
#define ZW83080_RX_PORT             GPIOD
#define ZW83080_RX_PIN              GPIO_PIN_2

static uint8_t tx_buf[ZW83080_FRAME_MAX];
static volatile uint16_t tx_pos, tx_len;

#if (ZW83080_RX_RING_SIZE & (ZW83080_RX_RING_SIZE - 1U)) != 0
#error "ZW83080_RX_RING_SIZE must be a power of two"
#endif

static UART_HandleTypeDef s_uart;

/* 接收环形缓冲：中断写 head，主循环读 tail，两者都是 16 位，读写本身是原子的 */
static volatile uint8_t  s_rx_ring[ZW83080_RX_RING_SIZE];
static volatile uint16_t s_rx_head;
static volatile uint16_t s_rx_tail;
static volatile uint16_t s_rx_overflow;


/*
 * 函数名：zw83080_port_init
 * 函数功能：配置 UART5 的 PC12 发送、PD2 接收及串口中断
 * 函数参数：无
 * 函数返回值：无
 * */
static void zw83080_port_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    HAL_NVIC_DisableIRQ(UART5_IRQn);
    s_rx_head = s_rx_tail = s_rx_overflow = 0U;
    tx_pos = tx_len = 0U;
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_AFIO_CLK_ENABLE();
    __HAL_RCC_UART5_CLK_ENABLE();

    gpio.Mode  = GPIO_MODE_AF_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    gpio.Pin   = ZW83080_TX_PIN;
    HAL_GPIO_Init(ZW83080_TX_PORT, &gpio);

    /* RX 加内部上拉：模组没有上电时引脚保持高电平，不会因为悬空噪声不停进中断 */
    gpio.Mode  = GPIO_MODE_INPUT;
    gpio.Pull  = GPIO_PULLUP;
    gpio.Pin   = ZW83080_RX_PIN;
    HAL_GPIO_Init(ZW83080_RX_PORT, &gpio);

    s_uart.Instance            = UART5;
    s_uart.Init.BaudRate       = ZW83080_UART_BAUDRATE;
    s_uart.Init.WordLength     = UART_WORDLENGTH_8B;
    s_uart.Init.StopBits       = UART_STOPBITS_1;
    s_uart.Init.Parity         = UART_PARITY_NONE;
    s_uart.Init.Mode           = UART_MODE_TX_RX;
    s_uart.Init.HwFlowCtl      = UART_HWCONTROL_NONE;
    s_uart.Init.OverSampling   = UART_OVERSAMPLING_16;
    (void)HAL_UART_Init(&s_uart);

    __HAL_UART_DISABLE_IT(&s_uart, UART_IT_TXE);
    __HAL_UART_CLEAR_OREFLAG(&s_uart);
    HAL_NVIC_ClearPendingIRQ(UART5_IRQn);
    HAL_NVIC_SetPriority(UART5_IRQn, ZW83080_IRQ_PRIORITY, 0U);
    HAL_NVIC_EnableIRQ(UART5_IRQn);
    __HAL_UART_ENABLE_IT(&s_uart, UART_IT_RXNE);
}

/*
 * 函数名：UART5_IRQHandler
 * 函数功能：发送待发字节并将有效接收数据写入环形缓冲区
 * 函数参数：无
 * 函数返回值：无
 * */
void UART5_IRQHandler(void)
{
    uint32_t sr = UART5->SR;
    uint8_t ch;
    uint16_t next;

    if ((sr & USART_SR_TXE) && (UART5->CR1 & USART_CR1_TXEIE))
    {
        UART5->DR = tx_buf[tx_pos++];
        if (tx_pos == tx_len) __HAL_UART_DISABLE_IT(&s_uart, UART_IT_TXE);
    }
    if (!(sr & (USART_SR_RXNE | USART_SR_ORE | USART_SR_NE | USART_SR_FE))) return;
    ch = (uint8_t)UART5->DR;
    if (sr & (USART_SR_ORE | USART_SR_NE | USART_SR_FE)) return;

    next = (uint16_t)((s_rx_head + 1U) & (ZW83080_RX_RING_SIZE - 1U));
    if (next != s_rx_tail)
    {
        s_rx_ring[s_rx_head] = ch;
        s_rx_head = next;
    }
    else
    {
        s_rx_overflow++;                   /* 主循环来不及取走数据：丢弃并计数 */
    }
}


/*
 * 函数名：zw83080_port_read_byte
 * 函数功能：从指纹模组接收环形缓冲取出一个字节（驱动 poll 喂帧解码器用）
 * 函数参数：byte：出参：接收到的字节
 * 函数返回值：true=取到字节；false=缓冲空
 * */
static bool zw83080_port_read_byte(uint8_t *byte)
{
    uint16_t head = s_rx_head;

    if (head == s_rx_tail)
    {
        return false;
    }
    *byte = s_rx_ring[s_rx_tail];
    s_rx_tail = (uint16_t)((s_rx_tail + 1U) & (ZW83080_RX_RING_SIZE - 1U));
    return true;
}

/*
 * 函数名：zw83080_port_rx_overflow
 * 函数功能：读取接收缓冲溢出累计次数（诊断用：溢出说明 poll 喂数不够快或应答异常密集）
 * 函数参数：无
 * 函数返回值：上电以来累计溢出次数
 * */
static uint16_t zw83080_port_rx_overflow(void)
{
    return s_rx_overflow;
}


/*
 * 函数名：zw83080_port_send
 * 函数功能：将指纹帧复制到发送缓冲区并开启发送中断
 * 函数参数：buf：待发送数据；len：发送字节数
 * 函数返回值：成功启动返回 true，参数无效或上一帧尚未发完返回 false
 * */
static bool zw83080_port_send(const uint8_t *buf, uint16_t len)
{
    if (!buf || !len || len > sizeof(tx_buf) || tx_pos != tx_len) return false;
    memcpy(tx_buf, buf, len);
    tx_pos = 0U;
    tx_len = len;
    __HAL_UART_ENABLE_IT(&s_uart, UART_IT_TXE);
    return true;
}


/*
 * 函数名：zw83080_port_millis
 * 函数功能：系统毫秒时基（基于 HAL_GetTick，上电起累计），驱动所有超时/重试/流程节奏的时钟源
 * 函数参数：无
 * 函数返回值：上电以来毫秒数（约 49.7 天回绕）
 * */
static uint32_t zw83080_port_millis(void)
{
    return HAL_GetTick();
}

/* 解码状态 */
enum
{
    DEC_HUNT_H = 0,   /* 找包头高字节 EF */
    DEC_HUNT_L,       /* 找包头低字节 01 */
    DEC_ADDR,        /* 设备地址 4 字节 */
    DEC_PID,         /* 包标识 */
    DEC_LEN_H,       /* 包长度高字节 */
    DEC_LEN_L,       /* 包长度低字节 */
    DEC_BODY         /* 内容 + 校验和，共 length 字节 */
};

/*
 * 函数名：zw83080_encode
 * 函数功能：编码指纹指令帧并计算校验和
 * 函数参数：out：帧输出地址；cap：缓冲区字节数；cmd：命令码；params：参数数据地址；param_len：参数字节数
 * 函数返回值：成功返回帧字节数，长度或容量不符时返回 0
 * */
uint16_t zw83080_encode(uint8_t *out, uint16_t cap, uint8_t cmd,
                        const uint8_t *params, uint16_t param_len)
{
    uint16_t length = (uint16_t)(param_len + 3U);   /* 指令码 + 参数 + 校验和 2 字节 */
    uint16_t n = 0U;
    uint16_t sum = (uint16_t)(ZW83080_PID_CMD + cmd);
    uint16_t i;

    if ((length > ZW83080_PACKET_MAX) || (cap < (uint16_t)(length + 9U)))
    {
        return 0U;
    }

    out[n++] = 0xEFU;
    out[n++] = 0x01U;
    out[n++] = (uint8_t)(ZW83080_DEVICE_ADDR >> 24);
    out[n++] = (uint8_t)(ZW83080_DEVICE_ADDR >> 16);
    out[n++] = (uint8_t)(ZW83080_DEVICE_ADDR >> 8);
    out[n++] = (uint8_t)(ZW83080_DEVICE_ADDR);
    out[n++] = ZW83080_PID_CMD;
    out[n++] = (uint8_t)(length >> 8);
    out[n++] = (uint8_t)(length);

    out[n++] = cmd;
    for (i = 0U; i < param_len; i++)
    {
        out[n++] = params[i];
        sum = (uint16_t)(sum + params[i]);
    }
    sum = (uint16_t)(sum + (uint8_t)(length >> 8) + (uint8_t)(length));

    out[n++] = (uint8_t)(sum >> 8);
    out[n++] = (uint8_t)(sum);

    return n;
}


/*
 * 函数名：zw83080_decoder_reset
 * 函数功能：复位帧解码器到帧头等待态，丢弃未完成的半包数据
 * 函数参数：dec：解码器实例
 * 函数返回值：无
 * */
void zw83080_decoder_reset(zw83080_decoder_t *dec)
{
    dec->state = DEC_HUNT_H;
    dec->fill  = 0U;
}


/*
 * 函数名：zw83080_decoder_feed
 * 函数功能：逐字节驱动帧解码状态机：帧头 EF 01/EF 02→模组地址→包标识→包长度→包内容→校验和；支持在任意字节流中失步后自动重新同步
 * 函数参数：dec：解码器实例；byte：新收到的单个字节；frame：出参：解析出的完整帧（仅返回 DECODER_OK 时有效）
 * 函数返回值：ZW83080_DEC_OK=解析出完整帧；ZW83080_DEC_WAITING=还需更多字节；负值=地址/包标识/长度/校验和错误（内部已自动复位到帧头）
 * */
int zw83080_decoder_feed(zw83080_decoder_t *dec, uint8_t byte, zw83080_frame_t *frame)
{
    int result = ZW83080_DEC_WAITING;
    uint16_t rx_sum;

    switch (dec->state)
    {
    case DEC_HUNT_H:
        if (byte == 0xEFU)
        {
            dec->state = DEC_HUNT_L;
        }
        break;

    case DEC_HUNT_L:
        if (byte == 0x01U)
        {
            dec->state = DEC_ADDR;
            dec->addr  = 0U;
            dec->count = 0U;
            dec->fill  = 0U;
        }
        else if (byte != 0xEFU)
        {
            dec->state = DEC_HUNT_H;      /* 连续的 EF 之后继续等 01 */
        }
        break;

    case DEC_ADDR:
        dec->addr = (dec->addr << 8) | byte;
        dec->buf[dec->fill] = byte;       /* 先存下来，地址不符时可以在日志里看到 */
        dec->fill++;
        dec->count++;
        if (dec->count >= 4U)
        {
            if (dec->addr != ZW83080_DEVICE_ADDR)
            {
                result = ZW83080_DEC_ERR_ADDR;
            }
            else
            {
                dec->state = DEC_PID;
                dec->fill  = 0U;
            }
        }
        break;

    case DEC_PID:
        dec->buf[0] = byte;
        dec->fill   = 1U;
        if ((byte == ZW83080_PID_ACK) || (byte == ZW83080_PID_DATA) || (byte == ZW83080_PID_DATA_END))
        {
            dec->pid   = byte;
            dec->sum   = byte;
            dec->state = DEC_LEN_H;
        }
        else
        {
            result = ZW83080_DEC_ERR_PID;
        }
        break;

    case DEC_LEN_H:
        dec->buf[1] = byte;
        dec->fill   = 2U;
        dec->length = (uint16_t)((uint16_t)byte << 8);
        dec->state  = DEC_LEN_L;
        break;

    case DEC_LEN_L:
        dec->buf[2] = byte;
        dec->fill   = 3U;
        dec->length = (uint16_t)(dec->length | byte);
        if ((dec->length < 3U) || (dec->length > ZW83080_PACKET_MAX))
        {
            result = ZW83080_DEC_ERR_LEN;
        }
        else
        {
            dec->sum  = (uint16_t)(dec->sum + dec->buf[1] + dec->buf[2]);
            dec->state = DEC_BODY;
        }
        break;

    case DEC_BODY:
        /* buf 布局：[0] 包标识  [1..2] 包长度  [3..] 内容(length-2 字节) + 校验和(2 字节) */
        dec->buf[dec->fill] = byte;
        dec->fill++;
        if (dec->fill <= (uint16_t)(dec->length + 1U))
        {
            dec->sum = (uint16_t)(dec->sum + byte);      /* 校验和不包含它自己的 2 字节 */
        }
        if (dec->fill >= (uint16_t)(dec->length + 3U))
        {
            rx_sum = (uint16_t)(((uint16_t)dec->buf[dec->length + 1U] << 8) | dec->buf[dec->length + 2U]);
            if (rx_sum != dec->sum)
            {
                result = ZW83080_DEC_ERR_SUM;
            }
            else
            {
                dec->state = DEC_HUNT_H;
                frame->pid = dec->pid;
                if (dec->pid == ZW83080_PID_ACK)
                {
                    frame->confirm = dec->buf[3];
                    frame->data    = &dec->buf[4];
                    frame->data_len = (uint16_t)(dec->length - 3U);
                    result = ZW83080_DEC_OK_ACK;
                }
                else
                {
                    frame->confirm = 0U;
                    frame->data    = &dec->buf[3];
                    frame->data_len = (uint16_t)(dec->length - 2U);
                    result = ZW83080_DEC_OK_DATA;
                }
            }
        }
        break;

    default:
        dec->state = DEC_HUNT_H;
        break;
    }

    if (result < 0)
    {
        dec->state = DEC_HUNT_H;        /* 出错后丢弃当前候选帧，从下一个字节重新找包头 */
    }
    return result;
}


/*
 * 函数名：zw83080_ack_is_final
 * 函数功能：判断应答是否终结当前指令。仅自动注册 31H 存在中间应答（手册表 3-52）：确认码 00H 且步骤参数≠06H、或确认码 07H 且步骤参数=02H 为中间应答；其余指令一律最终应答
 * 函数参数：cmd：在途指令码；ack：收到的应答帧
 * 函数返回值：true=最终应答（在途指令结束）；false=中间应答（仅报进度，不结束在途）
 * */
bool zw83080_ack_is_final(uint8_t cmd, const zw83080_frame_t *ack)
{
    uint8_t step = (ack->data_len >= 1U) ? ack->data[0] : 0U;

    switch (cmd)
    {
    case ZW83080_CMD_AUTO_ENROLL:
        /* 手册 3.3.2.2（表 3-52 及指令说明）：只有两类是中间步骤，其余应答都是最终结果
         *   确认码 00H 且参数 1 不是 06H：采图、生成特征、手指离开、合并模板、查重
         *   确认码 07H 且参数 1 是 02H：生成特征失败，模组自己回到“等待采图”继续注册 */
        return !(((ack->confirm == 0x00U) && (step != 0x06U)) ||
                 ((ack->confirm == 0x07U) && (step == 0x02U)));

    default:
        return true;
    }
}


/*
 * 函数名：zw83080_cmd_is_read_only
 * 函数功能：查询指令只读属性：只读指令超时后可安全原样重发；会改写指纹库或触发采集动作的指令不重发
 * 函数参数：cmd：指令码（ZW83080_CMD_xxx）
 * 函数返回值：true=只读（读参数/索引表/个数/附加参数/校验传感器/握手/图像信息等）；false=写操作（采图/生成特征/合并/存储/删除/清空/自动注册/取消等）
 * */
bool zw83080_cmd_is_read_only(uint8_t cmd)
{
    switch (cmd)
    {
    case ZW83080_CMD_GET_IMAGE:
    case ZW83080_CMD_GEN_CHAR:
    case ZW83080_CMD_SEARCH:
    case ZW83080_CMD_READ_SYS_PARA:
    case ZW83080_CMD_VALID_NUM:
    case ZW83080_CMD_READ_INDEX:
    case ZW83080_CMD_READ_ADD_PARA:
    case ZW83080_CMD_HANDSHAKE:
    case ZW83080_CMD_GET_ENROLL_IMAGE:     /* 只把图像放进图像缓冲区 */
    case ZW83080_CMD_REG_MODEL:            /* 只把特征合并到模板缓冲区 */
    case ZW83080_CMD_CHECK_SENSOR:
    case ZW83080_CMD_GET_IMAGE_INFO:
    case ZW83080_CMD_UP_IMAGE:
        return true;

    default:
        return false;
    }
}


/*
 * 函数名：zw83080_strerror
 * 函数功能：把模组确认码/固件错误码翻译为英文短句，用于调试打印
 * 函数参数：code：确认码或错误码（00H~0DH、1xH、22H、27H、2AH~2EH 及固件 8xH 系列）
 * 函数返回值：英文描述；未知码返回 "unknown code"
 * */
const char *zw83080_strerror(uint8_t code)
{
    switch (code)
    {
    case 0x00: return "OK";
    case 0x01: return "packet receive error";
    case 0x02: return "no finger on sensor";
    case 0x03: return "fail to enroll fingerprint image";
    case 0x04: return "fingerprint image too dry or too light";
    case 0x05: return "fingerprint image too wet or too blurry";
    case 0x06: return "fingerprint image too messy";
    case 0x07: return "too few feature points or area too small";
    case 0x08: return "fingerprints do not match";
    case 0x09: return "no matching fingerprint found";
    case 0x0A: return "fail to merge features";
    case 0x0B: return "page ID out of range";
    case 0x0C: return "fail to read template or template invalid";
    case 0x0D: return "fail to upload features";
    case 0x0E: return "module cannot receive data packets";
    case 0x0F: return "fail to upload image";
    case 0x10: return "fail to delete template";
    case 0x11: return "fail to empty fingerprint library";
    case 0x12: return "fail to enter low power state";
    case 0x13: return "wrong password";
    case 0x14: return "fail to reset system";
    case 0x15: return "no valid image in buffer";
    case 0x17: return "residual fingerprint or finger not moved";
    case 0x18: return "flash read or write error";
    case 0x1A: return "invalid register number";
    case 0x1B: return "invalid register content";
    case 0x1C: return "invalid notepad page";
    case 0x1D: return "port operation failed";
    case 0x1E: return "auto enroll failed";
    case 0x1F: return "fingerprint library full";
    case 0x20: return "device address error";
    case 0x21: return "password error";
    case 0x22: return "fingerprint template not empty";
    case 0x23: return "fingerprint template empty";
    case 0x24: return "fingerprint library empty";
    case 0x25: return "enroll times setting error";
    case 0x26: return "timeout";
    case 0x27: return "fingerprint already exists";
    case 0x28: return "fingerprint templates are related";
    case 0x29: return "sensor init failed";
    case 0x2A: return "module info not empty";
    case 0x2B: return "module info empty";
    case 0x2E: return "key pair does not exist";
    case 0x33: return "image area too small";
    case 0x34: return "image unusable";
    case 0x35: return "invalid data";
    case 0x40: return "enroll count below required count";

    case ZW83080_RESULT_TIMEOUT:       return "no response from module";
    case ZW83080_RESULT_UNKNOWN:       return "final state unknown";
    case ZW83080_RESULT_CANCELLED:     return "cancelled";
    case ZW83080_RESULT_BUSY:          return "command queue full";
    case ZW83080_RESULT_NO_FINGER:      return "timeout, no finger detected";
    case ZW83080_RESULT_PRESS_TIMEOUT:  return "timeout, presses not completed";

    default: return "unknown code";
    }
}

/* ============================================================================
 * ZW83080 事务层
 *
 * 规则：
 *   1. 同一时刻最多只有一条指令在途，其余指令在队列里排队
 *   2. 发送前先清空接收缓冲里的残留字节，旧应答不会被当成本次的结果
 *   3. 应答包属于当前在途的指令；没有在途指令时收到的应答直接丢弃
 *   4. 超时后只读指令重发，会改写指纹库的指令不重发
 *   5. 数据包（手册 3.1）：包标识 02H 表示后面还有数据包，08H 是最后一个。
 *      应答的确认码为 00H 之后才会收到数据包（手册 3.2、3.4.1.1），收到后交给发出这条
 *      指令时登记的数据回调；没有登记回调的指令，数据包直接丢弃。
 *      数据包收到一半后超时不再重发
 * ========================================================================== */

#define ZW83080_CMD_FRAME_MAX   (9U + 3U + ZW83080_PARAM_MAX)   /* 包头 9 字节 + 指令码 + 参数 + 校验和 */

typedef struct
{
    zw83080_request_t req;
    bool     active;
    uint8_t  attempts;      /* 已经发送的次数 */
    uint32_t last_ms;       /* 最近一次发送、收到中间应答或数据包的时刻，超时从这里开始算 */
    bool     expect_data;   /* 应答的确认码为 00H，随后是数据包 */
    bool     got_data;      /* 已经收到过数据包 */
} zw83080_inflight_t;

static zw83080_request_t s_cmd_queue[ZW83080_CMD_QUEUE_DEPTH];
static uint8_t            s_cmd_head;      /* 入队位置 */
static uint8_t            s_cmd_tail;      /* 出队位置 */
static uint8_t            s_cmd_count;

static zw83080_event_t    s_event_queue[ZW83080_EVENT_QUEUE_DEPTH];
static uint8_t            s_ev_head;
static uint8_t            s_ev_tail;
static uint8_t            s_ev_count;

static zw83080_decoder_t  s_decoder;
static zw83080_inflight_t s_inflight;
static zw83080_stats_t    s_stats;
static zw83080_event_notify_t s_event_notify;
static zw83080_event_notify_t s_flow_handler;

/* ------------------------------ 事件队列 ------------------------------ */


/*
 * 函数名：zw83080_set_event_notify
 * 函数功能：注册事件观察者回调：此后每个事件在入队前都会先同步调用一次该回调，与调试层打印互不影响；再次调用可替换回调，传 NULL 取消注册
 * 函数参数：fn：事件回调函数指针；在 zw83080_poll 调用上下文执行，内部禁止阻塞或再调用驱动接口，NULL=取消注册
 * 函数返回值：无
 * */
void zw83080_set_event_notify(zw83080_event_notify_t fn)
{
    s_event_notify = fn;
}

/*
 * 函数名：zw83080_event_push
 * 函数功能：通知观察者并将事件入队；队满时丢弃新进度，结束事件覆盖最旧事件
 * 函数参数：ev：待入队事件，不允许 NULL
 * 函数返回值：无
 * */
void zw83080_event_push(const zw83080_event_t *ev)
{
    if (s_event_notify != NULL)
    {
        s_event_notify(ev);
    }
    if (s_ev_count >= ZW83080_EVENT_QUEUE_DEPTH)
    {
        s_stats.events_dropped++;
        if (ev->flags & ZW83080_EVT_FLAG_INTERIM) return;
        /* 结束事件必须保留，避免应用一直等不到本轮结果。 */
        s_ev_tail = (uint8_t)((s_ev_tail + 1U) % ZW83080_EVENT_QUEUE_DEPTH);
        s_ev_count--;
    }
    s_event_queue[s_ev_head] = *ev;
    s_ev_head = (uint8_t)((s_ev_head + 1U) % ZW83080_EVENT_QUEUE_DEPTH);
    s_ev_count++;
}


/*
 * 函数名：zw83080_event_pop
 * 函数功能：从队列取出最早的指纹事件，由应用统一消费
 * 函数参数：ev：出参：接收到的事件，不允许 NULL
 * 函数返回值：取到事件返回 true，队列为空返回 false
 * */
bool zw83080_event_pop(zw83080_event_t *ev)
{
    if (s_ev_count == 0U)
    {
        return false;
    }
    *ev = s_event_queue[s_ev_tail];
    s_ev_tail = (uint8_t)((s_ev_tail + 1U) % ZW83080_EVENT_QUEUE_DEPTH);
    s_ev_count--;
    return true;
}


/*
 * 函数名：deliver
 * 函数功能：按请求的 sink 把指令结果事件分发到目的地：FLOW→流程层状态机；APP→事件队列；NONE→丢弃
 * 函数参数：ev：结果事件；sink：事件去向，ZW83080_SINK_FLOW / ZW83080_SINK_APP / ZW83080_SINK_NONE
 * 函数返回值：无
 * */
static void deliver(const zw83080_event_t *ev, uint8_t sink)
{
    if (sink == ZW83080_SINK_FLOW)
    {
        if (s_flow_handler) s_flow_handler(ev);
    }
    else if (sink == ZW83080_SINK_APP)
    {
        zw83080_event_push(ev);
    }
    else
    {
        /* ZW83080_SINK_NONE：不关心结果 */
    }
}

/* ------------------------------ 发送与调度 ------------------------------ */


/*
 * 函数名：discard_stale_rx
 * 函数功能：清空旧应答字节并重置未解完的半帧
 * 函数参数：无
 * 函数返回值：无
 * */
static void discard_stale_rx(void)
{
    uint16_t head = s_rx_head;
    s_stats.stale_bytes += (head - s_rx_tail) & (ZW83080_RX_RING_SIZE - 1U);
    s_rx_tail = head;
    zw83080_decoder_reset(&s_decoder);
}


/*
 * 函数名：send_request
 * 函数功能：将指纹请求编码为协议帧并提交给串口发送
 * 函数参数：req：已就绪的请求（cmd/params/param_len/sink/retries）
 * 函数返回值：提交成功返回 true，否则返回 false
 * */
static bool send_request(const zw83080_request_t *req)
{
    uint8_t  frame[ZW83080_CMD_FRAME_MAX];
    uint16_t len = zw83080_encode(frame, (uint16_t)sizeof(frame), req->cmd, req->params, req->param_len);

    if ((len == 0U) || (!zw83080_port_send(frame, len)))
    {
        return false;
    }
    s_stats.tx_frames++;
    return true;
}

/*
 * 函数名：start_next
 * 函数功能：在没有在途指令时取出并发送队首请求
 * 函数参数：无
 * 函数返回值：无
 * */
static void start_next(void);


/*
 * 函数名：finish_inflight
 * 函数功能：清除在途标记并向请求指定的接收方投递结束事件
 * 函数参数：ev：在途指令的结束事件（EVT_ACK/EVT_TIMEOUT 等）
 * 函数返回值：无
 * */
static void finish_inflight(zw83080_event_t *ev)
{
    uint8_t sink = s_inflight.req.sink;

    ev->cmd = s_inflight.req.cmd;
    s_inflight.active = false;
    deliver(ev, sink);
}


/*
 * 函数名：start_next
 * 函数功能：在没有在途指令时取出并发送队首请求
 * 函数参数：无
 * 函数返回值：无
 * */
static void start_next(void)
{
    zw83080_request_t req;
    zw83080_event_t   ev;

    if (s_inflight.active || (s_cmd_count == 0U) || tx_pos != tx_len)
    {
        return;
    }

    req = s_cmd_queue[s_cmd_tail];
    s_cmd_tail = (uint8_t)((s_cmd_tail + 1U) % ZW83080_CMD_QUEUE_DEPTH);
    s_cmd_count--;

    discard_stale_rx();

    memset(&s_inflight, 0, sizeof(s_inflight));
    s_inflight.req = req;
    if (send_request(&req))
    {
        s_inflight.active  = true;
        s_inflight.attempts = 1U;
        s_inflight.last_ms  = zw83080_port_millis();
        return;
    }

    /* 失败回调可能提交后续请求，留到下一轮处理，避免递归发送。 */
    s_stats.tx_errors++;
    memset(&ev, 0, sizeof(ev));
    ev.type   = ZW83080_EVT_TIMEOUT;
    ev.result = ZW83080_RESULT_TIMEOUT;
    ev.cmd = req.cmd;
    deliver(&ev, req.sink);
}


/*
 * 函数名：zw83080_request_submit
 * 函数功能：将指纹请求入队，由轮询任务启动发送
 * 函数参数：req：请求（cmd/params/param_len/sink/retries 均已填好）
 * 函数返回值：true=已入队；false=请求队列已满
 * */
bool zw83080_request_submit(const zw83080_request_t *req)
{
    if ((req->param_len > ZW83080_PARAM_MAX) || (s_cmd_count >= ZW83080_CMD_QUEUE_DEPTH))
    {
        return false;
    }
    s_cmd_queue[s_cmd_head] = *req;
    s_cmd_head = (uint8_t)((s_cmd_head + 1U) % ZW83080_CMD_QUEUE_DEPTH);
    s_cmd_count++;
    return true;
}


/*
 * 函数名：zw83080_request_abort
 * 函数功能：中止当前在途指令并清空整个请求队列，逐条以指定原因投递结束事件；用于取消流程/命令抢占场景
 * 函数参数：result：中止原因码，如 ZW83080_RESULT_CANCELLED / ZW83080_RESULT_TIMEOUT
 * 函数返回值：无
 * */
void zw83080_request_abort(uint8_t result)
{
    zw83080_event_t ev;

    memset(&ev, 0, sizeof(ev));
    ev.type   = ZW83080_EVT_ABORT;
    ev.result = result;

    while (s_cmd_count != 0U)
    {
        ev.cmd = s_cmd_queue[s_cmd_tail].cmd;
        deliver(&ev, s_cmd_queue[s_cmd_tail].sink);
        s_cmd_tail = (uint8_t)((s_cmd_tail + 1U) % ZW83080_CMD_QUEUE_DEPTH);
        s_cmd_count--;
    }
    if (s_inflight.active)
    {
        finish_inflight(&ev);
    }
}

/* ------------------------------ 接收处理 ------------------------------ */


/*
 * 函数名：data_expected
 * 函数功能：判断当前在途指令成功应答后是否还会跟随独立的数据帧
 * 函数参数：无
 * 函数返回值：true=有数据段（读参数 0FH / 索引表 1FH / 模板个数 1DH / 附加参数 62H / 上传图像 0AH）；false=无
 * */
static bool data_expected(void)
{
    return s_inflight.active && s_inflight.expect_data;
}

/*
 * 函数名：on_frame
 * 函数功能：分发当前指纹请求的应答及后续数据包，统计无对应请求的帧
 * 函数参数：frame：解码完成的完整帧
 * 函数返回值：无
 * */
static void on_frame(const zw83080_frame_t *frame)
{
    zw83080_event_t ev;
    uint16_t i;
    uint16_t n;
    bool    interim;

    if (frame->pid != ZW83080_PID_ACK)
    {
        /* 数据包只在“确认码 00H 的应答”之后接收，并交给发出指令时登记的回调 */
        if (!data_expected() || (s_inflight.req.data_fn == NULL))
        {
            s_stats.data_dropped++;
            return;
        }
        s_inflight.last_ms = zw83080_port_millis();
        s_inflight.got_data = true;
        s_inflight.req.data_fn(frame->data, frame->data_len, frame->pid == ZW83080_PID_DATA_END);
        if (frame->pid == ZW83080_PID_DATA_END)
        {
            /* 最后一个数据包收完，这条指令才结束 */
            memset(&ev, 0, sizeof(ev));
            ev.type   = ZW83080_EVT_ACK;
            ev.flags  = ZW83080_EVT_FLAG_DATA;
            finish_inflight(&ev);
            start_next();
        }
        return;
    }

    if (!s_inflight.active)
    {
        s_stats.unsolicited++;
        return;
    }

    memset(&ev, 0, sizeof(ev));
    ev.type   = ZW83080_EVT_ACK;
    ev.result = frame->confirm;

    n = frame->data_len;
    if (n > ZW83080_EVENT_DATA_MAX)
    {
        n = ZW83080_EVENT_DATA_MAX;
    }
    for (i = 0U; i < n; i++)
    {
        ev.data[i] = frame->data[i];
    }
    ev.data_len = n;

    interim = !zw83080_ack_is_final(s_inflight.req.cmd, frame);
    if ((s_inflight.req.data_fn != NULL) && (frame->confirm == 0x00U))
    {
        /* 手册 3.4.1.1：确认码 00H 表示接着发送后续数据包，指令要等数据包收完才结束 */
        interim = true;
        s_inflight.expect_data = true;
    }
    if (interim)
    {
        /* 自动注册的中间步骤，或数据包之前的应答：通知接收方，指令继续保持在途 */
        ev.flags |= ZW83080_EVT_FLAG_INTERIM;
        ev.cmd     = s_inflight.req.cmd;
        s_inflight.last_ms = zw83080_port_millis();
        deliver(&ev, s_inflight.req.sink);
        return;
    }

    finish_inflight(&ev);
    start_next();
}


/*
 * 函数名：check_timeout
 * 函数功能：在途指令超时检查：超过 ZW83080_TIMEOUT_MS(500ms) 时，只读指令且重试次数未用尽则原样重发（发送前丢弃旧应答）；否则投递 EVT_TIMEOUT 结束该指令。会改写指纹库的指令不做自动重发
 * 函数参数：无
 * 函数返回值：无
 * */
static void check_timeout(void)
{
    zw83080_event_t ev;
    uint32_t now = zw83080_port_millis();
    uint16_t timeout_ms = s_inflight.req.timeout_ms;

    if (!s_inflight.active)
    {
        return;
    }
    if (timeout_ms == 0U)
    {
        timeout_ms = (uint16_t)ZW83080_TIMEOUT_MS;
    }
    if ((now - s_inflight.last_ms) < timeout_ms)
    {
        return;
    }

    if (!s_inflight.got_data && (s_inflight.attempts <= s_inflight.req.retries))
    {
        discard_stale_rx();
        if (send_request(&s_inflight.req))
        {
            s_inflight.attempts++;
            s_inflight.last_ms = now;
            s_stats.retries++;
            return;
        }
    }

    s_stats.timeouts++;
    memset(&ev, 0, sizeof(ev));
    ev.type   = ZW83080_EVT_TIMEOUT;
    ev.result = ZW83080_RESULT_TIMEOUT;
    finish_inflight(&ev);
    start_next();
}

/* ------------------------------ 对外接口 ------------------------------ */


/*
 * 函数名：zw83080_init
 * 函数功能：初始化串口、帧解析和事务队列
 * 函数参数：handler：应用流程的应答回调
 * 函数返回值：无
 * */
void zw83080_init(zw83080_event_notify_t handler)
{
    s_cmd_head = s_cmd_tail = s_cmd_count = 0U;
    s_ev_head = s_ev_tail = s_ev_count = 0U;
    memset(&s_inflight, 0, sizeof(s_inflight));
    zw83080_decoder_reset(&s_decoder);
    memset(&s_stats, 0, sizeof(s_stats));
    s_flow_handler = handler;
    zw83080_port_init();
}

/*
 * 函数名：zw83080_poll
 * 函数功能：解析指纹应答并处理超时和重试
 * 函数参数：无
 * 函数返回值：无
 * */
void zw83080_poll(void)
{
    uint8_t  byte;
    int      rc;

    uint8_t budget = 64U;
    while (budget-- && zw83080_port_read_byte(&byte))
    {
        zw83080_frame_t frame;

        rc = zw83080_decoder_feed(&s_decoder, byte, &frame);
        if (rc == ZW83080_DEC_WAITING)
        {
            continue;
        }
        if (rc > 0)
        {
            s_stats.rx_frames++;
            on_frame(&frame);
        }
        else
        {
            s_stats.rx_errors++;
            zw83080_decoder_reset(&s_decoder);
        }
    }

    check_timeout();
    start_next();
}


/*
 * 函数名：zw83080_driver_busy
 * 函数功能：查询驱动忙闲状态
 * 函数参数：无
 * 函数返回值：true=存在待发送或在途的指令；false=空闲
 * */
bool zw83080_driver_busy(void)
{
    return s_inflight.active || (s_cmd_count != 0U) || tx_pos != tx_len;
}

/*
 * 函数名：zw83080_request
 * 函数功能：通用便捷入口：按默认属性提交单条指令——结果事件给应用层（sink=APP），只读指令超时自动重试 ZW83080_RETRY_MAX=3 次
 * 函数参数：cmd：指令码（ZW83080_CMD_xxx，见 zw83080.h）；params：指令参数缓冲区；param_len=0 时允许传 NULL；param_len：参数字节数，取值范围 0~ZW83080_PARAM_MAX(8)
 * 函数返回值：ZW83080_OK=已提交；ZW83080_ERR_PARAM=参数非法；ZW83080_ERR_BUSY=请求队列满
 * */
int zw83080_request(uint8_t cmd, const uint8_t *params, uint8_t param_len)
{
    zw83080_request_t req;

    if ((param_len > ZW83080_PARAM_MAX) || ((params == NULL) && (param_len != 0U)))
    {
        return ZW83080_ERR_PARAM;
    }
    memset(&req, 0, sizeof(req));
    req.cmd      = cmd;
    req.param_len = param_len;
    if (param_len != 0U)
    {
        memcpy(req.params, params, param_len);
    }
    req.retries = zw83080_cmd_is_read_only(cmd) ? (uint8_t)ZW83080_RETRY_MAX : 0U;
    req.sink    = ZW83080_SINK_APP;
    return zw83080_request_submit(&req) ? ZW83080_OK : ZW83080_ERR_BUSY;
}


/*
 * 函数名：zw83080_stats_get
 * 函数功能：读取运行统计诊断计数
 * 函数参数：stats：出参：接收统计（收/发帧数、错误帧、未请求应答、事件溢出、请求溢出等）
 * 函数返回值：无
 * */
void zw83080_stats_get(zw83080_stats_t *stats)
{
    *stats = s_stats;
    stats->rx_overflow = zw83080_port_rx_overflow();
}
