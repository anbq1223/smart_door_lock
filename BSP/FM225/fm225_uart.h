#ifndef FM225_UART_H  /* 头文件保护，避免同一翻译单元重复声明。 */
#define FM225_UART_H

#include "stm32f1xx_hal.h"  /* 提供 STM32F1 HAL 类型和串口状态定义。 */

#define FM225_UART_MAX_DATA_LENGTH  256U  /* 协议数据区的容量，含原命令码与结果码。 */

typedef struct {  /* 保存校验通过且命令码匹配的模组应答。 */
    uint8_t result;                                 /* 模组结果码，0 表示成功。 */
    uint16_t length;                                /* 应答业务数据的字节数。 */
    uint8_t data[FM225_UART_MAX_DATA_LENGTH - 2U];   /* 原命令码、结果码之后的数据。 */
} FM225_UART_Response;

/*
 * 函数名：FM225_UART_Start
 * 函数功能：构造一帧人脸命令并启动发送中断
 * 函数参数：command：命令码；data：请求数据，长度为零时可为空；length：数据字节数；timeout_ms：超时时间（毫秒）
 * 函数返回值：启动成功返回 HAL_OK，已有事务返回 HAL_BUSY，参数或初始化异常返回 HAL_ERROR
 * */
HAL_StatusTypeDef FM225_UART_Start(uint8_t command, const uint8_t *data,
                                   uint16_t length, uint32_t timeout_ms);
/*
 * 函数名：FM225_UART_Poll
 * 函数功能：限量解析人脸串口数据并校验应答命令和校验和
 * 函数参数：response：应答输出地址
 * 函数返回值：未完成返回 HAL_BUSY，成功返回 HAL_OK，超时返回 HAL_TIMEOUT，异常返回 HAL_ERROR
 * */
HAL_StatusTypeDef FM225_UART_Poll(FM225_UART_Response *response);

/*
 * 函数名：FM225_UART_Init
 * 函数功能：初始化模组串口 UART4。PC10 发送，PC11 接收，格式为 115200 8N1
 * 函数参数：无
 * 函数返回值：HAL 初始化状态，HAL_OK 表示初始化成功
 * */
HAL_StatusTypeDef FM225_UART_Init(void);

/*
 * 函数名：FM225_UART_Transact
 * 函数功能：同步发送命令并等待应答，轮询任务应改用 Start 和 Poll
 * 函数参数：command：命令码；data：请求数据，长度为零时可为空；length：数据字节数；response：应答输出地址；timeout_ms：超时时间（毫秒）
 * 函数返回值：成功返回 HAL_OK，否则返回对应的 HAL 错误状态
 * */
HAL_StatusTypeDef FM225_UART_Transact(uint8_t command, const uint8_t *data,
                                     uint16_t length, FM225_UART_Response *response,
                                     uint32_t timeout_ms);

#endif  /* 结束头文件保护。 */
