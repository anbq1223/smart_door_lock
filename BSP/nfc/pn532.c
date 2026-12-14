#include "pn532.h"
#include "stm32f1xx_hal.h"
#include "Sys/delay.h"
#include <string.h>

/* TM1650 与 PN532 的七位地址同为 0x24，不能共用键盘的 PB8/PB9。 */
#define SCL GPIO_PIN_0
#define SDA GPIO_PIN_1
#define PN_WRITE 0x48U
#define PN_READ  0x49U
#define BYTE_BUDGET 4U /* 包含地址和状态字节，分段时由主机保持 SCL 为低。 */
#define HALF_US 20U
#define STRETCH_BUDGET_US 250U /* 每轮共享，防止逐位拉伸时钟拖延键盘任务。 */
#define STATUS_MS 8U

enum { SAM, VERSION, RETRIES, SCAN };
enum { PAUSE, SEND, WAIT_ACK, WAIT_DATA, RECEIVE };
/* 首字节为命令长度。限制无卡重试次数，使移卡也能得到确定的响应。 */
static const uint8_t commands[][6] = {
    {4, 0x14, 0x01, 0x14, 0x01}, {1, 0x02},
    {5, 0x32, 0x05, 0xFF, 0x01, 0x02}, {3, 0x4A, 0x01, 0x00}
};
static const uint8_t ack[] = {0, 0, 0xFF, 0, 0xFF, 0};
static uint8_t frame[64], command, state, pos, size, reading_ack;
static uint32_t since, pause_ms, last_status;
static uint16_t stretch_left;

/*
 * 函数名：raise_clock
 * 函数功能：释放时钟线并限制从机拉低时钟的等待时间
 * 函数参数：无
 * 函数返回值：时钟已拉高返回 1，超时返回 0
 * */
static uint8_t raise_clock(void)
{
    HAL_GPIO_WritePin(GPIOC, SCL, GPIO_PIN_SET);
    while (HAL_GPIO_ReadPin(GPIOC, SCL) == GPIO_PIN_RESET) {
        if (!stretch_left) return 0U;
        --stretch_left;
        delay_us(1U);
    }
    delay_us(HALF_US);
    return 1U;
}

/*
 * 函数名：stop_bus
 * 函数功能：发送停止信号并释放两根开漏线
 * 函数参数：无
 * 函数返回值：两根线均已释放返回 1，否则返回 0
 * */
static uint8_t stop_bus(void)
{
    uint8_t ready;
    HAL_GPIO_WritePin(GPIOC, SCL | SDA, GPIO_PIN_RESET);
    delay_us(HALF_US);
    ready = raise_clock();
    HAL_GPIO_WritePin(GPIOC, SDA, GPIO_PIN_SET);
    delay_us(HALF_US);
    return ready && HAL_GPIO_ReadPin(GPIOC, SDA) == GPIO_PIN_SET;
}

/*
 * 函数名：recover_bus
 * 函数功能：握手前若数据线被占用，最多发送九个时钟让从机交还总线
 * 函数参数：无
 * 函数返回值：总线空闲返回 1，恢复失败返回 0
 * */
static uint8_t recover_bus(void)
{
    uint8_t count;
    HAL_GPIO_WritePin(GPIOC, SDA, GPIO_PIN_SET);
    if (!raise_clock()) return 0U;
    if (HAL_GPIO_ReadPin(GPIOC, SDA) == GPIO_PIN_SET) return 1U;
    for (count = 0U; count < 9U; ++count) {
        HAL_GPIO_WritePin(GPIOC, SCL, GPIO_PIN_RESET);
        delay_us(HALF_US);
        if (!raise_clock()) return 0U;
        if (HAL_GPIO_ReadPin(GPIOC, SDA) == GPIO_PIN_SET) break;
    }
    return stop_bus();
}

/*
 * 函数名：transfer_byte
 * 函数功能：交换八位数据并处理第九位应答，返回时保持时钟为低
 * 函数参数：out：发送字节；in：接收地址，发送时为空；last：末字节或状态字节标记
 * 函数返回值：成功返回 1，时钟超时或发送无应答返回 0
 * */
static uint8_t transfer_byte(uint8_t out, uint8_t *in, uint8_t last)
{
    uint8_t mask, value = 0U, ok;
    for (mask = 0x80U; mask; mask >>= 1) {
        HAL_GPIO_WritePin(GPIOC, SDA, (out & mask) ? GPIO_PIN_SET : GPIO_PIN_RESET);
        delay_us(HALF_US);
        if (!raise_clock()) return 0U;
        if (in && HAL_GPIO_ReadPin(GPIOC, SDA) == GPIO_PIN_SET) value |= mask;
        HAL_GPIO_WritePin(GPIOC, SCL, GPIO_PIN_RESET);
    }
    /* 状态字节未就绪时立即结束；就绪时在同一事务内接收完整帧。 */
    if (in) {
        *in = value;
        if (last == 2U) last = !(value & 1U);
    }
    HAL_GPIO_WritePin(GPIOC, SDA, (!in || last) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    delay_us(HALF_US);
    if (!raise_clock()) return 0U;
    ok = in || HAL_GPIO_ReadPin(GPIOC, SDA) == GPIO_PIN_RESET;
    HAL_GPIO_WritePin(GPIOC, SCL, GPIO_PIN_RESET);
    return ok;
}

/*
 * 函数名：start_bus
 * 函数功能：检查空闲电平，发送起始信号和设备地址
 * 函数参数：address：含读写位的总线地址
 * 函数返回值：设备应答返回 1，否则返回 0
 * */
static uint8_t start_bus(uint8_t address)
{
    if (!raise_clock() || HAL_GPIO_ReadPin(GPIOC, SDA) == GPIO_PIN_RESET) return 0U;
    HAL_GPIO_WritePin(GPIOC, SDA, GPIO_PIN_RESET);
    delay_us(HALF_US);
    HAL_GPIO_WritePin(GPIOC, SCL, GPIO_PIN_RESET);
    return transfer_byte(address, NULL, 0U);
}

/*
 * 函数名：schedule_command
 * 函数功能：指定下一条命令和最短等待间隔
 * 函数参数：next：命令下标；ms：间隔毫秒数
 * 函数返回值：无
 * */
static void schedule_command(uint8_t next, uint32_t ms)
{
    command = next;
    pause_ms = ms;
    since = HAL_GetTick();
    state = PAUSE;
}

/*
 * 函数名：pn532_init
 * 函数功能：初始化 PC0 时钟线、PC1 数据线并安排上电握手
 * 函数参数：无
 * 函数返回值：无
 * */
void pn532_init(void)
{
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_GPIOC_CLK_ENABLE();
    HAL_GPIO_WritePin(GPIOC, SCL | SDA, GPIO_PIN_SET);
    gpio.Pin = SCL | SDA;
    gpio.Mode = GPIO_MODE_OUTPUT_OD;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_MEDIUM;
    HAL_GPIO_Init(GPIOC, &gpio);
    schedule_command(SAM, 200U);
}

/*
 * 函数名：build_frame
 * 函数功能：生成主机命令帧及长度、数据校验字节
 * 函数参数：无
 * 函数返回值：无
 * */
static void build_frame(void)
{
    const uint8_t *cmd = commands[command];
    uint8_t i, sum = 0xD4U;
    frame[0] = frame[1] = 0U;
    frame[2] = 0xFFU;
    frame[3] = cmd[0] + 1U;
    frame[4] = (uint8_t)(0U - frame[3]);
    frame[5] = sum;
    for (i = 0; i < cmd[0]; ++i) {
        frame[6U + i] = cmd[1U + i];
        sum += cmd[1U + i];
    }
    frame[6U + i] = (uint8_t)(0U - sum);
    frame[7U + i] = 0U;
    size = 8U + i;
    pos = 0U;
}

/*
 * 函数名：decode_response
 * 函数功能：校验响应帧的边界、校验和及命令号，再解析单张 A 类卡
 * 函数参数：card：卡号输出地址
 * 函数返回值：初始化进行中、无卡、有卡或错误
 * */
static PN532_Event decode_response(PN532_Card *card)
{
    uint8_t i, sum = 0U, len = frame[3];
    if (frame[0] || frame[1] || frame[2] != 0xFFU || (uint8_t)(len + frame[4]) ||
        frame[5] != 0xD5U || frame[6] != commands[command][1] + 1U || frame[size - 1U])
        return PN532_ERROR;
    for (i = 5U; i < size - 1U; ++i) sum += frame[i];
    if (sum) return PN532_ERROR;
    if (command != SCAN) {
        if (command == VERSION ? (len != 6U || frame[7] != 0x32U) : len != 2U)
            return PN532_ERROR;
        schedule_command(command + 1U, 0U);
        return PN532_PENDING;
    }
    schedule_command(SCAN, 100U);
    if (len == 3U && frame[7] == 0U) return PN532_EMPTY;
    if (len < 8U || frame[7] != 1U || frame[8] != 1U) return PN532_ERROR;
    i = frame[12];
    if ((i != 4U && i != 7U && i != 10U) || len < 8U + i) return PN532_ERROR;
    card->length = i;
    memcpy(card->uid, frame + 13, i);
    return PN532_CARD;
}

/*
 * 函数名：pn532_poll
 * 函数功能：推进握手、寻卡或故障重连，每轮仅处理有限字节
 * 函数参数：card：读卡成功时接收完整卡号
 * 函数返回值：等待中、无卡、读到卡或通信异常
 * */
PN532_Event pn532_poll(PN532_Card *card)
{
    uint8_t budget = BYTE_BUDGET, status;
    PN532_Event event;
    uint32_t elapsed = HAL_GetTick() - since;
    if (!card) return PN532_ERROR;
    stretch_left = STRETCH_BUDGET_US;
    if (state == PAUSE) {
        if (elapsed < pause_ms) return PN532_PENDING;
        if (command == SAM && !recover_bus()) goto fail;
        build_frame();
        if (!start_bus(PN_WRITE)) goto fail;
        --budget;
        state = SEND;
    }
    if (state == SEND) {
        while (pos < size && budget--) {
            if (!transfer_byte(frame[pos++], NULL, 0U)) goto fail;
        }
        if (pos == size) {
            if (!stop_bus()) goto retry;
            since = HAL_GetTick();
            last_status = since - STATUS_MS;
            state = WAIT_ACK;
        }
        return PN532_PENDING;
    }
    if (state == WAIT_ACK || state == WAIT_DATA) {
        reading_ack = state == WAIT_ACK;
        if (elapsed >= (reading_ack ? 600U : 1500U)) goto fail;
        if ((uint32_t)(HAL_GetTick() - last_status) < STATUS_MS) return PN532_PENDING;
        last_status = HAL_GetTick();
        if (!start_bus(PN_READ) || !transfer_byte(0xFFU, &status, 2U)) goto fail;
        budget -= 2U;
        if (!(status & 1U)) {
            if (!stop_bus()) goto retry;
            return PN532_PENDING;
        }
        pos = 0U;
        size = reading_ack ? sizeof(ack) : sizeof(frame);
        state = RECEIVE;
    }
    while (pos < size && budget--) {
        if (!transfer_byte(0xFFU, &frame[pos], pos + 1U == size)) goto fail;
        ++pos;
        if (!reading_ack && pos == 4U) {
            if (frame[3] < 2U || frame[3] > sizeof(frame) - 7U) goto fail;
            size = frame[3] + 7U;
        }
    }
    if (pos < size) return PN532_PENDING;
    if (!stop_bus()) goto retry;
    if (reading_ack) {
        if (memcmp(frame, ack, sizeof(ack))) goto retry;
        since = HAL_GetTick();
        state = WAIT_DATA;
        return PN532_PENDING;
    }
    event = decode_response(card);
    if (event != PN532_ERROR) return event;
    goto retry;
fail:
    (void)stop_bus();
retry:
    schedule_command(SAM, 1000U);
    return PN532_ERROR;
}
