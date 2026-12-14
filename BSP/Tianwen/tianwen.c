#include "tianwen.h"
#include <string.h>

static UART_HandleTypeDef tianwen_uart;
static Tianwen_Prompt pending = TIANWEN_PROMPT_COUNT;
static uint32_t sent_at;
static uint8_t ready, spacing;

static const char * const commands[TIANWEN_PROMPT_COUNT] =
{
    [TIANWEN_UNLOCK] = "kaisuo\r\n",
    [TIANWEN_FACE_SUCCESS] = "facesuccess\r\n",
    [TIANWEN_FACE_FAILED] = "facefaild\r\n",
    [TIANWEN_FACE_ADD_SUCCESS] = "faceaddsuccesss\r\n",
    [TIANWEN_FACE_ADD_FAILED] = "faceaddfaild\r\n",
    [TIANWEN_FACE_DELETE_SUCCESS] = "facedelsuccess\r\n",
    [TIANWEN_FACE_DELETE_FAILED] = "facedelfaild\r\n",
    [TIANWEN_TOUCH_SUCCESS] = "touchsuccess\r\n",
    [TIANWEN_TOUCH_FAILED] = "touchfaild\r\n",
    [TIANWEN_TOUCH_ADD_SUCCESS] = "touchaddsuccesss\r\n",
    [TIANWEN_TOUCH_ADD_FAILED] = "touchaddfaild\r\n",
    [TIANWEN_TOUCH_DELETE_SUCCESS] = "touchdelsuccesss\r\n",
    [TIANWEN_TOUCH_DELETE_FAILED] = "touchdelfaild\r\n",
};

/*
 * 函数名：Tianwen_Init
 * 函数功能：配置天问 USART2，PA2 发送、PA3 接收，格式为 8N1
 * 函数参数：baud_rate：串口波特率
 * 函数返回值：串口初始化状态
 * */
HAL_StatusTypeDef Tianwen_Init(uint32_t baud_rate)
{
    GPIO_InitTypeDef gpio = {0};
    HAL_StatusTypeDef status;

    ready = spacing = 0U;
    pending = TIANWEN_PROMPT_COUNT;
    __HAL_RCC_AFIO_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_USART2_CLK_ENABLE();
    __HAL_AFIO_REMAP_USART2_DISABLE();

    gpio.Pin = GPIO_PIN_2;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &gpio);

    gpio.Pin = GPIO_PIN_3;
    gpio.Mode = GPIO_MODE_AF_INPUT;
    gpio.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOA, &gpio);

    tianwen_uart.Instance = USART2;
    tianwen_uart.Init.BaudRate = baud_rate;
    tianwen_uart.Init.WordLength = UART_WORDLENGTH_8B;
    tianwen_uart.Init.StopBits = UART_STOPBITS_1;
    tianwen_uart.Init.Parity = UART_PARITY_NONE;
    tianwen_uart.Init.Mode = UART_MODE_TX_RX;
    tianwen_uart.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    tianwen_uart.Init.OverSampling = UART_OVERSAMPLING_16;
    status = HAL_UART_Init(&tianwen_uart);
    if (status == HAL_OK) {
        HAL_NVIC_SetPriority(USART2_IRQn, 3U, 0U);
        HAL_NVIC_EnableIRQ(USART2_IRQn);
        ready = 1U;
    }
    return status;
}

/*
 * 函数名：USART2_IRQHandler
 * 函数功能：由 HAL 中断驱动天问指令发送
 * 函数参数：无
 * 函数返回值：无
 * */
void USART2_IRQHandler(void)
{
    HAL_UART_IRQHandler(&tianwen_uart);
}

/*
 * 函数名：Tianwen_Play
 * 函数功能：提交播报请求，用最新结果替换尚未发送的提示
 * 函数参数：prompt：语音枚举值
 * 函数返回值：已提交返回 HAL_OK，参数错误或串口未就绪返回 HAL_ERROR
 * */
HAL_StatusTypeDef Tianwen_Play(Tianwen_Prompt prompt)
{
    if (!ready || (unsigned int)prompt >= TIANWEN_PROMPT_COUNT) return HAL_ERROR;
    pending = prompt;
    return HAL_OK;
}

/*
 * 函数名：Tianwen_Service
 * 函数功能：按播报间隔启动一次中断发送，串口忙时留待下次轮询
 * 函数参数：无
 * 函数返回值：无
 * */
void Tianwen_Service(void)
{
    const char *command;
    HAL_StatusTypeDef status;
    if (spacing && (uint32_t)(HAL_GetTick() - sent_at) < TIANWEN_GAP_MS) return;
    spacing = 0U;
    if (pending == TIANWEN_PROMPT_COUNT) return;
    command = commands[pending];
    status = HAL_UART_Transmit_IT(&tianwen_uart, (uint8_t *)command, (uint16_t)strlen(command));
    if (status == HAL_BUSY) return;
    pending = TIANWEN_PROMPT_COUNT;
    if (status == HAL_OK) {
        sent_at = HAL_GetTick();
        spacing = 1U;
    }
}

/*
 * 函数名：Tianwen_ParseCommand
 * 函数功能：匹配不含回车换行的完整语音指令
 * 函数参数：command：以空字符结尾的指令文本
 * 函数返回值：匹配的枚举值，未匹配返回 TIANWEN_PROMPT_COUNT
 * */
Tianwen_Prompt Tianwen_ParseCommand(const char *command)
{
    size_t length;
    unsigned int index;

    if (command == NULL)
    {
        return TIANWEN_PROMPT_COUNT;
    }

    length = strlen(command);
    for (index = 0; index < TIANWEN_PROMPT_COUNT; ++index)
    {
        if (length == strlen(commands[index]) - 2U &&
            memcmp(command, commands[index], length) == 0)
        {
            return (Tianwen_Prompt)index;
        }
    }

    return TIANWEN_PROMPT_COUNT;
}
