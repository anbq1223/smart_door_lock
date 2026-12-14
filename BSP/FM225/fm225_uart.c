#include "fm225_uart.h"  /* 声明串口接口和应答结构。 */
#include <string.h>  /* 提供 memcpy，用于复制协议数据。 */

#define FM225_BAUDRATE          115200U  /* UART4 与模组约定的波特率。 */
#define FM225_SYNC_HIGH         0xEFU  /* 同步字的第一个字节。 */
#define FM225_SYNC_LOW          0xAAU  /* 同步字的第二个字节。 */
#define FM225_REPLY_ID          0x00U  /* 模组应答帧的消息类型。 */
#define FM225_HEADER_LENGTH     5U  /* 同步字、消息类型和长度字段共 5 字节。 */
#define FM225_FRAME_OVERHEAD    6U  /* 帧头和末尾校验字节共 6 字节。 */
#define FM225_REPLY_PREFIX      2U  /* 应答数据区开头的原命令码和结果码共 2 字节。 */
#define FM225_RX_CAPACITY       1024U  /* UART4 环形接收缓冲区的容量，单位为字节。 */

static UART_HandleTypeDef module_uart;  /* 保存 UART4 的 HAL 句柄。 */
static uint8_t initialized;  /* 记录驱动是否已初始化成功。 */
static uint8_t frame[FM225_UART_MAX_DATA_LENGTH + FM225_FRAME_OVERHEAD];
static uint8_t tx_frame[sizeof(frame)];
static volatile uint16_t tx_pos, tx_length;
static uint16_t used, total;
static uint32_t started, timeout;
static uint8_t active;
static volatile uint8_t rx_bytes[FM225_RX_CAPACITY];  /* 缓存中断收到且主循环尚未处理的字节。 */
static volatile uint16_t rx_head;  /* 中断下一次写入的位置。 */
static volatile uint16_t rx_tail;  /* 主循环下一次读取的位置。 */
static volatile uint8_t rx_fault;  /* 记录接收错误或缓冲区溢出。 */

/*
 * 函数名：UART4_IRQHandler
 * 函数功能：缓存人脸模组接收数据并在发送寄存器空时写入下一字节
 * 函数参数：无
 * 函数返回值：无
 * */
void UART4_IRQHandler(void)
{
    uint32_t flags = UART4->SR;  /* 先读状态寄存器，获取接收和错误标志。 */
    const uint32_t errors = USART_SR_ORE | USART_SR_FE | USART_SR_NE;  /* 关注溢出、帧格式和噪声错误。 */

    if ((flags & (USART_SR_RXNE | errors)) != 0U) {  /* 有待取字节或有接收错误时处理数据寄存器。 */
        uint8_t byte = (uint8_t)UART4->DR;  /* 在读 SR 之后读 DR，清除 STM32F1 的接收相关标志。 */
        uint16_t next = (rx_head + 1U) % FM225_RX_CAPACITY;  /* 计算写入后的索引，到缓冲区末尾后回绕。 */

        if ((flags & errors) != 0U || next == rx_tail) {  /* 串口接收出错或下一个位置追上读索引，缓冲区无法接收此字节。 */
            rx_fault = 1U;  /* 置位故障标志，主循环据此终止本次接收。 */
        } else {  /* 有空位且字节有效时入队。 */
            rx_bytes[rx_head] = byte;  /* 把字节存到当前写入位置。 */
            rx_head = next;  /* 写入完成后再更新写索引。 */
        }
    }
    if ((flags & USART_SR_TXE) && (UART4->CR1 & USART_CR1_TXEIE)) {
        UART4->DR = tx_frame[tx_pos++];
        if (tx_pos == tx_length) __HAL_UART_DISABLE_IT(&module_uart, UART_IT_TXE);
    }
}

/*
 * 函数名：fm225_reset_rx
 * 函数功能：丢弃未读接收字节并清除故障标志。修改缓冲区状态时保持中断互斥
 * 函数参数：无
 * 函数返回值：无
 * */
static void fm225_reset_rx(void)
{
    uint32_t primask = __get_PRIMASK();  /* 保存进入临界区前的全局中断屏蔽状态。 */

    __disable_irq();  /* 暂时屏蔽中断，防止接收端同时修改缓冲区状态。 */
    rx_tail = rx_head;  /* 将读索引追到写索引，丢弃尚未处理的旧字节。 */
    rx_fault = 0U;  /* 清除上次接收的故障标志。 */
    __set_PRIMASK(primask);  /* 恢复调用前的中断屏蔽状态。 */
}

/*
 * 函数名：FM225_UART_Init
 * 函数功能：初始化模组串口 UART4。PC10 发送，PC11 接收，格式为 115200 8N1
 * 函数参数：无
 * 函数返回值：HAL 初始化状态，HAL_OK 表示初始化成功
 * */
HAL_StatusTypeDef FM225_UART_Init(void)
{
    GPIO_InitTypeDef gpio = {0};  /* 清零 GPIO 配置，再逐项填入引脚设置。 */
    HAL_StatusTypeDef status;  /* 保存 HAL 串口初始化的返回状态。 */

    initialized = 0U;  /* 初始化期间清除就绪标志。 */
    active = 0U;
    HAL_NVIC_DisableIRQ(UART4_IRQn);  /* 配置引脚和串口期间，先关闭 UART4 的 NVIC 中断。 */
    __HAL_RCC_GPIOC_CLK_ENABLE();  /* 开启 PC10、PC11 所在 GPIOC 的时钟。 */
    __HAL_RCC_UART4_CLK_ENABLE();  /* 开启 UART4 外设时钟。 */

    gpio.Pin = GPIO_PIN_10;  /* 选中 PC10，作为 UART4 的发送引脚。 */
    gpio.Mode = GPIO_MODE_AF_PP;  /* 发送引脚使用复用推挽输出。 */
    gpio.Pull = GPIO_NOPULL;  /* 发送引脚使用默认的无上下拉配置。 */
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;  /* 设置发送引脚的输出速度。 */
    HAL_GPIO_Init(GPIOC, &gpio);  /* 写入 PC10 的配置。 */

    gpio.Pin = GPIO_PIN_11;  /* 切换到 PC11，作为 UART4 的接收引脚。 */
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;  /* 模组启动时保持空闲高电平，防止悬空误收。 */
    HAL_GPIO_Init(GPIOC, &gpio);

    module_uart.Instance = UART4;  /* 将句柄绑定到 UART4。 */
    module_uart.Init.BaudRate = FM225_BAUDRATE;  /* 设置与模组相同的波特率。 */
    module_uart.Init.WordLength = UART_WORDLENGTH_8B;  /* 每个串口字符使用 8 位数据。 */
    module_uart.Init.StopBits = UART_STOPBITS_1;  /* 配置 1 位停止位。 */
    module_uart.Init.Parity = UART_PARITY_NONE;  /* 关闭奇偶校验。 */
    module_uart.Init.Mode = UART_MODE_TX_RX;  /* 同时启用发送和接收。 */
    module_uart.Init.HwFlowCtl = UART_HWCONTROL_NONE;  /* 关闭硬件流控。 */
    module_uart.Init.OverSampling = UART_OVERSAMPLING_16;  /* 配置 16 倍过采样。 */

    status = HAL_UART_Init(&module_uart);  /* 按上述配置初始化 UART4。 */
    if (status == HAL_OK) {  /* HAL 初始化成功后再打开接收中断。 */
        __HAL_UART_DISABLE_IT(&module_uart, UART_IT_TXE);
        fm225_reset_rx();  /* 复位软件接收缓冲区状态。 */
        __HAL_UART_CLEAR_OREFLAG(&module_uart);  /* 清除 UART4 残留的接收溢出标志。 */
        HAL_NVIC_ClearPendingIRQ(UART4_IRQn);  /* 清除 NVIC 中待响应的 UART4 中断。 */
        HAL_NVIC_SetPriority(UART4_IRQn, 2U, 0U);  /* 配置 UART4 的抢占优先级和子优先级。 */
        __HAL_UART_ENABLE_IT(&module_uart, UART_IT_RXNE);  /* 在串口外设中启用接收非空中断。 */
        HAL_NVIC_EnableIRQ(UART4_IRQn);  /* 在 NVIC 中允许响应 UART4 中断。 */
        initialized = 1U;  /* 标记驱动可用，允许发送命令。 */
    }
    return status;  /* 返回 HAL 初始化结果。 */
}

/*
 * 函数名：fm225_checksum
 * 函数功能：对指定字节范围逐字节异或，计算协议校验值
 * 函数参数：data：待计算的数据起始地址；length：参与计算的字节数
 * 函数返回值：异或校验值
 * */
static uint8_t fm225_checksum(const uint8_t *data, uint16_t length)
{
    uint8_t checksum = 0U;  /* 从 0 开始累积异或值。 */
    uint16_t index;  /* 指向当前参与计算的字节。 */

    for (index = 0U; index < length; ++index) {  /* 按顺序遍历指定的字节范围。 */
        checksum ^= data[index];  /* 把当前字节异或到累计值中。 */
    }
    return checksum;  /* 返回计算出的校验字节。 */
}

/*
 * 函数名：FM225_UART_Start
 * 函数功能：构造一帧人脸命令并启动发送中断
 * 函数参数：command：命令码；data：请求数据，长度为零时可为空；length：数据字节数；timeout_ms：超时时间（毫秒）
 * 函数返回值：启动成功返回 HAL_OK，已有事务返回 HAL_BUSY，参数或初始化异常返回 HAL_ERROR
 * */
HAL_StatusTypeDef FM225_UART_Start(uint8_t command, const uint8_t *data,
                                   uint16_t length, uint32_t timeout_ms)
{
    if (active) return HAL_BUSY;
    if (!initialized || !timeout_ms || length > FM225_UART_MAX_DATA_LENGTH ||
        (length && !data)) return HAL_ERROR;

    tx_frame[0] = FM225_SYNC_HIGH;
    tx_frame[1] = FM225_SYNC_LOW;
    tx_frame[2] = command;
    tx_frame[3] = (uint8_t)(length >> 8);
    tx_frame[4] = (uint8_t)length;
    if (length) memcpy(tx_frame + FM225_HEADER_LENGTH, data, length);
    tx_frame[FM225_HEADER_LENGTH + length] = fm225_checksum(tx_frame + 2U, length + 3U);
    tx_length = length + FM225_FRAME_OVERHEAD;
    tx_pos = 0U;
    used = 0U;
    fm225_reset_rx();
    started = HAL_GetTick();
    timeout = timeout_ms;
    active = 1U;
    __HAL_UART_ENABLE_IT(&module_uart, UART_IT_TXE);
    return HAL_OK;
}

/*
 * 函数名：fm225_finish
 * 函数功能：关闭发送中断并结束当前串口事务
 * 函数参数：status：事务完成状态
 * 函数返回值：传入的 HAL 状态
 * */
static HAL_StatusTypeDef fm225_finish(HAL_StatusTypeDef status)
{
    __HAL_UART_DISABLE_IT(&module_uart, UART_IT_TXE);
    active = 0U;
    return status;
}

/*
 * 函数名：FM225_UART_Poll
 * 函数功能：限量解析人脸串口数据并校验应答命令和校验和
 * 函数参数：response：应答输出地址
 * 函数返回值：未完成返回 HAL_BUSY，成功返回 HAL_OK，超时返回 HAL_TIMEOUT，异常返回 HAL_ERROR
 * */
HAL_StatusTypeDef FM225_UART_Poll(FM225_UART_Response *response)
{
    uint16_t budget = 128U;
    if (!active) return HAL_ERROR;
    if (!response || rx_fault) return fm225_finish(HAL_ERROR);
    if ((uint32_t)(HAL_GetTick() - started) >= timeout) return fm225_finish(HAL_TIMEOUT);
    if (tx_pos != tx_length) return HAL_BUSY;

    while (budget-- && rx_tail != rx_head) {
        uint8_t byte = rx_bytes[rx_tail];
        rx_tail = (rx_tail + 1U) % FM225_RX_CAPACITY;
        if (used == 0U && byte != FM225_SYNC_HIGH) continue;
        if (used == 1U && byte != FM225_SYNC_LOW) {
            used = (byte == FM225_SYNC_HIGH) ? 1U : 0U;
            continue;
        }
        frame[used++] = byte;
        if (used < FM225_HEADER_LENGTH) continue;
        if (used == FM225_HEADER_LENGTH) {
            uint16_t len = ((uint16_t)frame[3] << 8) | frame[4];
            if (len > FM225_UART_MAX_DATA_LENGTH) return fm225_finish(HAL_ERROR);
            total = len + FM225_FRAME_OVERHEAD;
        }
        if (used < total) continue;
        used = 0U;
        if (rx_fault || fm225_checksum(frame + 2U, total - 2U)) return fm225_finish(HAL_ERROR);
        if (frame[2] != FM225_REPLY_ID) continue; /* 跳过采集进度通知。 */
        if (total < FM225_FRAME_OVERHEAD + FM225_REPLY_PREFIX) return fm225_finish(HAL_ERROR);
        if (frame[FM225_HEADER_LENGTH] != tx_frame[2]) continue;
        response->result = frame[FM225_HEADER_LENGTH + 1U];
        response->length = total - FM225_FRAME_OVERHEAD - FM225_REPLY_PREFIX;
        memcpy(response->data, frame + FM225_HEADER_LENGTH + FM225_REPLY_PREFIX, response->length);
        return fm225_finish(HAL_OK);
    }
    return HAL_BUSY;
}

/*
 * 函数名：FM225_UART_Transact
 * 函数功能：同步发送命令并等待应答，轮询任务应改用 Start 和 Poll
 * 函数参数：command：命令码；data：请求数据，长度为零时可为空；length：数据字节数；response：应答输出地址；timeout_ms：超时时间（毫秒）
 * 函数返回值：成功返回 HAL_OK，否则返回对应的 HAL 错误状态
 * */
HAL_StatusTypeDef FM225_UART_Transact(uint8_t command, const uint8_t *data,
                                     uint16_t length, FM225_UART_Response *response,
                                     uint32_t timeout_ms)
{
    HAL_StatusTypeDef status;
    if (!response) return HAL_ERROR;
    status = FM225_UART_Start(command, data, length, timeout_ms);
    if (status != HAL_OK) return status;
    do {
        status = FM225_UART_Poll(response);
    } while (status == HAL_BUSY);
    return status;
}
