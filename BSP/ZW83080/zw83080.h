#ifndef ZW83080_H
#define ZW83080_H

#include <stdint.h>
#include <stdbool.h>
/* ------------------------------ 可调参数 ------------------------------ */
#ifndef ZW83080_UART_BAUDRATE
#define ZW83080_UART_BAUDRATE      57600U   /* 规格书：默认 57600bps，8 位数据，1 位停止，无校验 */
#endif

#ifndef ZW83080_RX_RING_SIZE
#define ZW83080_RX_RING_SIZE       512U     /* 接收环形缓冲字节数，必须是 2 的幂 */
#endif

#ifndef ZW83080_IRQ_PRIORITY
#define ZW83080_IRQ_PRIORITY       1U       /* 串口接收中断的抢占优先级：SysTick 为 15，按键 EXTI 为 1 */
#endif

/* ============================================================================
 * ZW83080 编解码层：纯函数，不依赖 HAL，也不占用任何硬件
 * 依据：《指纹模组产品用户手册 V1.5.1》第 3 章
 *
 * 帧格式（多字节字段高字节在前）
 *   包头 2 字节  EF 01
 *   设备地址 4 字节
 *   包标识 1 字节  命令包 01 / 数据包 02 / 应答包 07 / 结束数据包 08
 *   包长度 2 字节  = 指令码(或数据) + 参数 + 校验和(2) 的字节数，不含包标识
 *   内容          指令码 + 参数；或 确认码 + 返回参数；或 数据
 *   校验和 2 字节  从包标识到校验和前一字节的累加和，取低 16 位
 * ========================================================================== */

#define ZW83080_DEVICE_ADDR         0xFFFFFFFFUL    /* 设备地址，出厂默认值 */

#define ZW83080_PAYLOAD_MAX         128U            /* 数据包单包数据上限（手册 4.1.2：目前只支持 128） */
#define ZW83080_PACKET_MAX          (ZW83080_PAYLOAD_MAX + 2U)   /* 包长度字段的最大值：数据 + 校验和 */
#define ZW83080_FRAME_MAX           (ZW83080_PACKET_MAX + 9U)    /* 一帧的最大字节数：包头 2 + 地址 4 + 包标识 1 + 包长度 2 + 包内容 */

/* 包标识 */
#define ZW83080_PID_CMD             0x01U   /* 命令包 */
#define ZW83080_PID_DATA            0x02U   /* 数据包，后面还有 */
#define ZW83080_PID_ACK             0x07U   /* 应答包 */
#define ZW83080_PID_DATA_END        0x08U   /* 最后一个数据包 */

/* 指令码（手册 3.3 / 3.4 / 3.5） */
enum
{
    ZW83080_CMD_GET_IMAGE        = 0x01,   /* 3.3.1.1  验证用获取图像 */
    ZW83080_CMD_GEN_CHAR         = 0x02,   /* 3.3.1.2  生成特征 */
    ZW83080_CMD_SEARCH           = 0x04,   /* 3.3.1.4  搜索指纹 */
    ZW83080_CMD_REG_MODEL        = 0x05,   /* 3.3.1.5  合并特征（生成模板） */
    ZW83080_CMD_STORE_CHAR       = 0x06,   /* 3.3.1.6  储存模板 */
    ZW83080_CMD_UP_IMAGE         = 0x0A,   /* 3.4.1.1  上传 4bit 图像，应答之后是数据包 */
    ZW83080_CMD_DELETE           = 0x0C,   /* 3.3.1.10 删除模板 */
    ZW83080_CMD_EMPTY            = 0x0D,   /* 3.3.1.11 清空指纹库 */
    ZW83080_CMD_READ_SYS_PARA    = 0x0F,   /* 3.3.1.13 读模组基本参数，返回 16 字节 */
    ZW83080_CMD_VALID_NUM        = 0x1D,   /* 3.3.1.15 读有效模板个数 */
    ZW83080_CMD_READ_INDEX       = 0x1F,   /* 3.3.1.16 读索引表，每页 32 字节位图 */
    ZW83080_CMD_GET_ENROLL_IMAGE = 0x29,   /* 3.3.1.17 注册用获取图像 */
    ZW83080_CMD_CANCEL           = 0x30,   /* 取消自动注册 / 自动验证 */
    ZW83080_CMD_AUTO_ENROLL      = 0x31,   /* 3.3.2.2  自动注册模板 */
    ZW83080_CMD_HANDSHAKE        = 0x35,   /* 3.4.4    握手 */
    ZW83080_CMD_CHECK_SENSOR     = 0x36,   /* 3.4.5    校验传感器 */
    ZW83080_CMD_GET_IMAGE_INFO   = 0x3D,   /* 3.5.8    获取图像基本信息：图像面积、图像质量 */
    ZW83080_CMD_READ_ADD_PARA    = 0x62    /* 3.3.1.18 读模组附加参数 */
};

/* 驱动内部结果码。模组确认码只用 00H~40H，内部结果码从 80H 起，不会冲突 */
#define ZW83080_RESULT_TIMEOUT      0x80U   /* 重试用尽仍无应答，或流程超时且模组没有给出原因 */
#define ZW83080_RESULT_UNKNOWN      0x81U   /* 改写指纹库的指令没有等到应答，且核对不出最终状态 */
#define ZW83080_RESULT_CANCELLED    0x82U   /* 被 zw83080_cancel() 取消 */
#define ZW83080_RESULT_BUSY         0x83U   /* 指令队列已满，流程没能启动 */
#define ZW83080_RESULT_NO_FINGER    0x84U   /* 验证超时，期间一直没有采到指纹图像 */
#define ZW83080_RESULT_PRESS_TIMEOUT 0x85U  /* 注册超时，按压次数没有按满，且模组没有给出过原因 */

/* 单字节解码结果 */
#define ZW83080_DEC_WAITING         0       /* 还需要更多字节 */
#define ZW83080_DEC_OK_ACK         1       /* 收到一帧合法的应答包 */
#define ZW83080_DEC_OK_DATA        2       /* 收到一帧合法的数据包 */
#define ZW83080_DEC_ERR_ADDR      (-1)     /* 设备地址不符 */
#define ZW83080_DEC_ERR_PID       (-2)     /* 包标识非法 */
#define ZW83080_DEC_ERR_LEN       (-3)     /* 包长度非法 */
#define ZW83080_DEC_ERR_SUM       (-4)     /* 校验和错误 */

/* 解码器状态。数据先累计在 buf 里，地址、长度、校验和全部通过后才写入调用方的帧结构，
 * 出错时 buf 保留现场，用来在调试日志里打印。 */
typedef struct
{
    uint8_t  state;
    uint8_t  pid;         /* 正在接收的包的包标识 */
    uint8_t  count;
    uint16_t length;      /* 包长度字段的值 */
    uint16_t fill;        /* buf 中已累计的字节数 */
    uint16_t sum;          /* 从包标识开始的累加和 */
    uint32_t addr;        /* 累计中的设备地址 */
    uint8_t  buf[ZW83080_PACKET_MAX + 3U];   /* 包标识(1) + 包长度(2) + 包内容(length) */
} zw83080_decoder_t;

/* 解码得到的一帧。data 指向解码器内部缓冲，只在下一次调用解码器之前有效 */
typedef struct
{
    uint8_t        pid;       /* ZW83080_PID_ACK / ZW83080_PID_DATA / ZW83080_PID_DATA_END */
    uint8_t        confirm;   /* 应答包的确认码；数据包为 0 */
    const uint8_t *data;      /* 应答包：返回参数（不含确认码）；数据包：数据本身 */
    uint16_t       data_len;
} zw83080_frame_t;

/*
 * 函数名：zw83080_encode
 * 函数功能：编码指纹指令帧并计算校验和
 * 函数参数：out：帧输出地址；cap：缓冲区字节数；cmd：命令码；params：参数数据地址；param_len：参数字节数
 * 函数返回值：成功返回帧字节数，长度或容量不符时返回 0
 * */
uint16_t zw83080_encode(uint8_t *out, uint16_t cap, uint8_t cmd,
                        const uint8_t *params, uint16_t param_len);

/*
 * 函数名：zw83080_decoder_reset
 * 函数功能：复位帧解码器到帧头等待态，丢弃未完成的半包数据
 * 函数参数：dec：解码器实例
 * 函数返回值：无
 * */
void zw83080_decoder_reset(zw83080_decoder_t *dec);

/*
 * 函数名：zw83080_decoder_feed
 * 函数功能：逐字节驱动帧解码状态机：帧头 EF 01/EF 02→模组地址→包标识→包长度→包内容→校验和；支持在任意字节流中失步后自动重新同步
 * 函数参数：dec：解码器实例；byte：新收到的单个字节；frame：出参：解析出的完整帧（仅返回 DECODER_OK 时有效）
 * 函数返回值：ZW83080_DEC_OK=解析出完整帧；ZW83080_DEC_WAITING=还需更多字节；负值=地址/包标识/长度/校验和错误（内部已自动复位到帧头）
 * */
int zw83080_decoder_feed(zw83080_decoder_t *dec, uint8_t byte, zw83080_frame_t *frame);

/*
 * 函数名：zw83080_ack_is_final
 * 函数功能：判断应答是否终结当前指令。仅自动注册 31H 存在中间应答（手册表 3-52）：确认码 00H 且步骤参数≠06H、或确认码 07H 且步骤参数=02H 为中间应答；其余指令一律最终应答
 * 函数参数：cmd：在途指令码；ack：收到的应答帧
 * 函数返回值：true=最终应答（在途指令结束）；false=中间应答（仅报进度，不结束在途）
 * */
bool zw83080_ack_is_final(uint8_t cmd, const zw83080_frame_t *ack);

/*
 * 函数名：zw83080_cmd_is_read_only
 * 函数功能：查询指令只读属性：只读指令超时后可安全原样重发；会改写指纹库或触发采集动作的指令不重发
 * 函数参数：cmd：指令码（ZW83080_CMD_xxx）
 * 函数返回值：true=只读（读参数/索引表/个数/附加参数/校验传感器/握手/图像信息等）；false=写操作（采图/生成特征/合并/存储/删除/清空/自动注册/取消等）
 * */
bool zw83080_cmd_is_read_only(uint8_t cmd);

/*
 * 函数名：zw83080_strerror
 * 函数功能：把模组确认码/固件错误码翻译为英文短句，用于调试打印
 * 函数参数：code：确认码或错误码（00H~0DH、1xH、22H、27H、2AH~2EH 及固件 8xH 系列）
 * 函数返回值：英文描述；未知码返回 "unknown code"
 * */
const char *zw83080_strerror(uint8_t code);


/* ------------------------------ 可调参数 ------------------------------ */
#define ZW83080_TIMEOUT_MS          500U    /* 等待应答的超时（指令没有单独指定时） */
#define ZW83080_RETRY_MAX           3U      /* 只读指令超时后的最大重试次数 */
#define ZW83080_PARAM_MAX           8U      /* 一条指令的参数最大字节数 */
#define ZW83080_CMD_QUEUE_DEPTH     4U      /* 指令队列深度：最多 4 条排队，加上 1 条在途 */
#define ZW83080_EVENT_QUEUE_DEPTH   8U      /* 事件队列深度 */
#define ZW83080_EVENT_DATA_MAX      32U      /* 事件携带的返回参数上限（读索引表返回 32 字节） */
#define ZW83080_ENROLL_TIMES        5U       /* 注册时需要按压的总次数（产品需求），范围 1~255 */

/* 同步返回值 */
#define ZW83080_OK                  0
#define ZW83080_ERR_BUSY           (-1)     /* 已有流程在执行，或指令队列已满 */
#define ZW83080_ERR_PARAM          (-2)     /* 参数非法 */

/* 事件类型 */
typedef enum
{
    ZW83080_EVT_NONE = 0,
    ZW83080_EVT_ACK,        /* zw83080_request() 发出的指令收到了应答包 */
    ZW83080_EVT_TIMEOUT,    /* 指令重试用尽仍无应答 */
    ZW83080_EVT_ABORT,      /* 指令被取消或流程超时，没有等到应答 */
    ZW83080_EVT_VERIFY,     /* 验证流程结束 */
    ZW83080_EVT_ENROLL,     /* 注册流程结束；带 INTERIM 标志时表示注册进度 */
    ZW83080_EVT_DELETE,     /* 删除流程结束 */
    ZW83080_EVT_CLEAR,      /* 清空流程结束 */
    ZW83080_EVT_LIST        /* 一键查询结束：data 为索引表位图，page_id 为已注册个数 */
} zw83080_event_type_t;

/* 事件标志 */
#define ZW83080_EVT_FLAG_INTERIM    0x01U   /* 自动注册(31H)会连续返回多个应答包：这个应答不是最后一个 */
#define ZW83080_EVT_FLAG_RECORDED    0x02U   /* 注册进度事件：一次按压已经录入 */
#define ZW83080_EVT_FLAG_DATA        0x04U   /* 应答之后的数据包已经全部接收（上传图像等指令） */

/* 没有读到图像信息（手册 3.5.8）时，事件里的图像面积、图像质量字段填这个值 */
#define ZW83080_INFO_NONE            0xFFU

/* 注册进度事件（type = ZW83080_EVT_ENROLL 且带 INTERIM 标志），应用程序据此在每次按压前后给出提示：
 *   result = 00H，不带 RECORDED   可以开始下一次按压：提示“请按压手指录入指纹 (score+1)/总次数”
 *   result = 00H，带 RECORDED    第 score 次按压已经录入（zw83080_enroll_start() 的流程才会产生）
 *   result = 确认码               本次按压无效，result 是无效的原因（例如 07H 特征点太少）：
 *                                  data[1] = 模组给出的图像面积（百分比），data[2] = 图像质量
 *                                  （00H 合格，其余不合格），没有读到时都是 ZW83080_INFO_NONE；
 *                                  自动注册时同一个原因只上报一次
 *   score  = 已经录入的按压次数，data[0] = 需要按压的总次数，page_id = 目标指纹号 */

typedef struct
{
    uint8_t  type;       /* zw83080_event_type_t */
    uint8_t  cmd;        /* ACK / TIMEOUT / ABORT：对应的指令码 */
    uint8_t  flags;
    uint8_t  result;     /* 00H 成功；其余为模组确认码，或 ZW83080_RESULT_xxx 内部结果码 */
    uint16_t page_id;    /* 验证成功时：匹配到的指纹号 */
    uint16_t score;      /* 验证成功时：匹配得分 */
    uint16_t data_len;   /* data 中的字节数 */
    uint8_t  data[ZW83080_EVENT_DATA_MAX];   /* 应答包的返回参数（不含确认码）。验证事件共 5 字节：
                                              * data[0]=最后一个非 00 确认码，data[1..2]=采到图像的次数（大端），
                                              * data[3]=最近一次图像面积，data[4]=最近一次图像质量 */
} zw83080_event_t;

/* 链路统计，用来判断通信是否稳定 */
typedef struct
{
    uint16_t tx_frames;       /* 已发送的指令帧数（含重发） */
    uint16_t tx_errors;       /* 串口发送失败次数 */
    uint16_t rx_frames;       /* 收到并通过校验的应答包数 */
    uint16_t rx_errors;       /* 因地址、包标识、长度、校验和错误被丢弃的帧数 */
    uint16_t timeouts;        /* 重试用尽仍无应答的指令数 */
    uint16_t retries;         /* 超时后重发的次数 */
    uint16_t stale_bytes;     /* 发送前清掉的残留字节数 */
    uint16_t data_dropped;    /* 被丢弃的数据包数 */
    uint16_t unsolicited;     /* 没有在途指令时收到的应答包数 */
    uint16_t events_dropped;  /* 事件队列已满而丢弃的事件数 */
    uint16_t rx_overflow;     /* 接收环形缓冲溢出次数 */
} zw83080_stats_t;

/* ------------------------------ 对外接口 ------------------------------ */

/* 已校验的指令结果由轮询任务投递，不在串口中断里执行。 */
typedef void (*zw83080_event_notify_t)(const zw83080_event_t *ev);
/*
 * 函数名：zw83080_init
 * 函数功能：初始化串口、帧解析和事务队列
 * 函数参数：handler：应用流程的应答回调
 * 函数返回值：无
 * */
void zw83080_init(zw83080_event_notify_t handler);

/*
 * 函数名：zw83080_poll
 * 函数功能：解析指纹应答并处理超时和重试
 * 函数参数：无
 * 函数返回值：无
 * */
void zw83080_poll(void);

/*
 * 函数名：zw83080_driver_busy
 * 函数功能：查询驱动忙闲状态
 * 函数参数：无
 * 函数返回值：true=存在待发送或在途的指令；false=空闲
 * */
bool zw83080_driver_busy(void);

/*
 * 函数名：zw83080_request
 * 函数功能：通用便捷入口：按默认属性提交单条指令——结果事件给应用层（sink=APP），只读指令超时自动重试 ZW83080_RETRY_MAX=3 次
 * 函数参数：cmd：指令码（ZW83080_CMD_xxx，见 zw83080.h）；params：指令参数缓冲区；param_len=0 时允许传 NULL；param_len：参数字节数，取值范围 0~ZW83080_PARAM_MAX(8)
 * 函数返回值：ZW83080_OK=已提交；ZW83080_ERR_PARAM=参数非法；ZW83080_ERR_BUSY=请求队列满
 * */
int zw83080_request(uint8_t cmd, const uint8_t *params, uint8_t param_len);

/*
 * 函数名：zw83080_event_pop
 * 函数功能：从队列取出最早的指纹事件，由应用统一消费
 * 函数参数：ev：出参：接收到的事件，不允许 NULL
 * 函数返回值：取到事件返回 true，队列为空返回 false
 * */
bool zw83080_event_pop(zw83080_event_t *ev);

/*
 * 函数名：zw83080_stats_get
 * 函数功能：读取运行统计诊断计数
 * 函数参数：stats：出参：接收统计（收/发帧数、错误帧、未请求应答、事件溢出、请求溢出等）
 * 函数返回值：无
 * */
void zw83080_stats_get(zw83080_stats_t *stats);

/* ------------------------ 内部接口：流程层使用 ------------------------ */

/* 指令完成后，结果送到哪里 */
typedef enum
{
    ZW83080_SINK_NONE = 0,   /* 不需要结果 */
    ZW83080_SINK_APP,       /* 放入事件队列，由 zw83080_event_pop() 取走 */
    ZW83080_SINK_FLOW       /* 直接交给流程层 */
} zw83080_sink_t;

/* 数据包的回调（手册 3.1：包标识 02H 为数据包，08H 为最后一个数据包）。
 * 应答确认码为 00H 之后收到的数据包，按到达顺序交给这个回调；last 为 true 表示这是最后一个 */
typedef void (*zw83080_data_fn)(const uint8_t *data, uint16_t len, bool last);

typedef struct
{
    uint8_t  cmd;
    uint8_t  param_len;
    uint8_t  params[ZW83080_PARAM_MAX];
    uint8_t  retries;       /* 超时后最多重发的次数 */
    uint8_t  sink;
    uint16_t timeout_ms;    /* 等待应答的超时，填 0 使用 ZW83080_TIMEOUT_MS */
    zw83080_data_fn data_fn; /* 需要接收数据包的指令（上传图像等）填写，其它指令为 NULL */
} zw83080_request_t;

/*
 * 函数名：zw83080_request_submit
 * 函数功能：将指纹请求入队，由轮询任务启动发送
 * 函数参数：req：请求（cmd/params/param_len/sink/retries 均已填好）
 * 函数返回值：true=已入队；false=请求队列已满
 * */
bool zw83080_request_submit(const zw83080_request_t *req);

/*
 * 函数名：zw83080_request_abort
 * 函数功能：中止当前在途指令并清空整个请求队列，逐条以指定原因投递结束事件；用于取消流程/命令抢占场景
 * 函数参数：result：中止原因码，如 ZW83080_RESULT_CANCELLED / ZW83080_RESULT_TIMEOUT
 * 函数返回值：无
 * */
void zw83080_request_abort(uint8_t result);

/*
 * 函数名：zw83080_event_push
 * 函数功能：通知观察者并将事件入队；队满时丢弃新进度，结束事件覆盖最旧事件
 * 函数参数：ev：待入队事件，不允许 NULL
 * 函数返回值：无
 * */
void zw83080_event_push(const zw83080_event_t *ev);

/*
 * 函数名：zw83080_set_event_notify
 * 函数功能：注册事件观察者回调：此后每个事件在入队前都会先同步调用一次该回调，与调试层打印互不影响；再次调用可替换回调，传 NULL 取消注册
 * 函数参数：fn：事件回调函数指针；在 zw83080_poll 调用上下文执行，内部禁止阻塞或再调用驱动接口，NULL=取消注册
 * 函数返回值：无
 * */
void zw83080_set_event_notify(zw83080_event_notify_t fn);

#endif /* ZW83080_H */
