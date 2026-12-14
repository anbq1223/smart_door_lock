#include "at24c02.h"
#include "Sys/delay.h"

#define AT24C02_SCL_PIN GPIO_PIN_10
#define AT24C02_SDA_PIN GPIO_PIN_11

/*
 * 函数名：at24c02_sda_output
 * 函数功能：将 EEPROM 数据线切换为开漏输出
 * 函数参数：无
 * 函数返回值：无
 * */
static void at24c02_sda_output(void)
{
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = AT24C02_SDA_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_OD;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOB, &gpio);
}

/*
 * 函数名：at24c02_sda_input
 * 函数功能：将 EEPROM 数据线切换为输入以采样电平
 * 函数参数：无
 * 函数返回值：无
 * */
static void at24c02_sda_input(void)
{
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = AT24C02_SDA_PIN;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOB, &gpio);
}

/*
 * 函数名：at24c02_start
 * 函数功能：产生 EEPROM 总线起始信号
 * 函数参数：无
 * 函数返回值：无
 * */
static void at24c02_start(void)
{
    at24c02_sda_output();
    HAL_GPIO_WritePin(GPIOB, AT24C02_SCL_PIN | AT24C02_SDA_PIN, GPIO_PIN_SET);
    delay_us(5U);
    HAL_GPIO_WritePin(GPIOB, AT24C02_SDA_PIN, GPIO_PIN_RESET);
    delay_us(5U);
    HAL_GPIO_WritePin(GPIOB, AT24C02_SCL_PIN, GPIO_PIN_RESET);
}

/*
 * 函数名：at24c02_stop
 * 函数功能：产生 EEPROM 总线停止信号
 * 函数参数：无
 * 函数返回值：无
 * */
static void at24c02_stop(void)
{
    at24c02_sda_output();
    HAL_GPIO_WritePin(GPIOB, AT24C02_SCL_PIN | AT24C02_SDA_PIN, GPIO_PIN_RESET);
    delay_us(5U);
    HAL_GPIO_WritePin(GPIOB, AT24C02_SCL_PIN, GPIO_PIN_SET);
    delay_us(5U);
    HAL_GPIO_WritePin(GPIOB, AT24C02_SDA_PIN, GPIO_PIN_SET);
    delay_us(5U);
}

/*
 * 函数名：at24c02_write_data
 * 函数功能：发送一个字节并采样从机应答
 * 函数参数：data：要发送的数据
 * 函数返回值：1 表示收到应答，0 表示未收到应答
 * */
static uint8_t at24c02_write_data(uint8_t data)
{
    uint8_t bit;
    GPIO_PinState ack;

    at24c02_sda_output();
    for (bit = 0U; bit < 8U; bit++)
    {
        HAL_GPIO_WritePin(GPIOB, AT24C02_SCL_PIN, GPIO_PIN_RESET);
        HAL_GPIO_WritePin(GPIOB, AT24C02_SDA_PIN,
                          (data & 0x80U) != 0U ? GPIO_PIN_SET : GPIO_PIN_RESET);
        delay_us(5U);
        HAL_GPIO_WritePin(GPIOB, AT24C02_SCL_PIN, GPIO_PIN_SET);
        delay_us(5U);
        data <<= 1;
    }

    HAL_GPIO_WritePin(GPIOB, AT24C02_SCL_PIN, GPIO_PIN_RESET);
    at24c02_sda_input();
    delay_us(5U);
    HAL_GPIO_WritePin(GPIOB, AT24C02_SCL_PIN, GPIO_PIN_SET);
    delay_us(5U);
    ack = HAL_GPIO_ReadPin(GPIOB, AT24C02_SDA_PIN);
    HAL_GPIO_WritePin(GPIOB, AT24C02_SCL_PIN, GPIO_PIN_RESET);
    at24c02_sda_output();
    return ack == GPIO_PIN_RESET;
}

/*
 * 函数名：at24c02_read_data
 * 函数功能：读取一个字节并向从机发送应答或非应答
 * 函数参数：data：接收字节的输出地址；acknowledge：非零发送应答，零发送非应答
 * 函数返回值：读取完成后返回 1
 * */
static uint8_t at24c02_read_data(uint8_t *data, uint8_t acknowledge)
{
    uint8_t bit;
    uint8_t value = 0U;

    at24c02_sda_input();
    for (bit = 0U; bit < 8U; bit++)
    {
        HAL_GPIO_WritePin(GPIOB, AT24C02_SCL_PIN, GPIO_PIN_RESET);
        delay_us(5U);
        HAL_GPIO_WritePin(GPIOB, AT24C02_SCL_PIN, GPIO_PIN_SET);
        delay_us(5U);
        value = (uint8_t)((value << 1) | HAL_GPIO_ReadPin(GPIOB, AT24C02_SDA_PIN));
    }

    HAL_GPIO_WritePin(GPIOB, AT24C02_SCL_PIN, GPIO_PIN_RESET);
    at24c02_sda_output();
    HAL_GPIO_WritePin(GPIOB, AT24C02_SDA_PIN,
                      acknowledge != 0U ? GPIO_PIN_RESET : GPIO_PIN_SET);
    delay_us(5U);
    HAL_GPIO_WritePin(GPIOB, AT24C02_SCL_PIN, GPIO_PIN_SET);
    delay_us(5U);
    HAL_GPIO_WritePin(GPIOB, AT24C02_SCL_PIN, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOB, AT24C02_SDA_PIN, GPIO_PIN_SET);
    *data = value;
    return 1U;
}

/*
 * 函数名：at24c02_init
 * 函数功能：初始化 AT24C02 的 I2C 接口
 * 函数参数：无
 * 函数返回值：成功返回 HAL_OK，否则返回相应的 HAL 错误状态
 * */
HAL_StatusTypeDef at24c02_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOB_CLK_ENABLE();
    gpio.Pin = AT24C02_SCL_PIN | AT24C02_SDA_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_OD;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOB, &gpio);
    HAL_GPIO_WritePin(GPIOB, AT24C02_SCL_PIN | AT24C02_SDA_PIN, GPIO_PIN_SET);
    return HAL_OK;
}

/*
 * 函数名：at24c02_write_byte
 * 函数功能：向指定地址写入一个字节
 * 函数参数：memAddr：起始存储地址；data：要发送的数据
 * 函数返回值：成功返回 HAL_OK，否则返回相应的 HAL 错误状态
 * */
HAL_StatusTypeDef at24c02_write_byte(uint8_t memAddr, uint8_t data)
{
    return at24c02_write_page(memAddr, &data, 1U);
}

/*
 * 函数名：at24c02_write_page
 * 函数功能：从指定地址开始在同一页内写入数据
 * 函数参数：memAddr：起始存储地址；buffer：数据缓冲区；size：字节数
 * 函数返回值：成功返回 HAL_OK，否则返回相应的 HAL 错误状态
 * */
HAL_StatusTypeDef at24c02_write_page(uint8_t memAddr, const uint8_t *buffer, uint8_t size)
{
    HAL_StatusTypeDef status = at24c02_write_page_start(memAddr, buffer, size);
    if (status == HAL_OK) HAL_Delay(5U);
    return status;
}

/*
 * 函数名：at24c02_write_page_start
 * 函数功能：发送一页内的数据后立即返回，内部写周期由调用方等待
 * 函数参数：memAddr：起始地址；buffer：待写数据；size：字节数
 * 函数返回值：收到应答返回 HAL_OK，否则返回 HAL_ERROR
 * */
HAL_StatusTypeDef at24c02_write_page_start(uint8_t memAddr, const uint8_t *buffer, uint8_t size)
{
    uint8_t i;
    uint8_t acknowledged;

    if (buffer == NULL || size == 0U || size > AT24C02_PAGE_SIZE ||
        (memAddr % AT24C02_PAGE_SIZE) + size > AT24C02_PAGE_SIZE)
    {
        return HAL_ERROR;
    }

    at24c02_start();
    acknowledged = at24c02_write_data(AT24C02_SLAVE_ADDR_WRITE);
    if (acknowledged != 0U) acknowledged = at24c02_write_data(memAddr);
    for (i = 0U; i < size && acknowledged != 0U; i++)
    {
        acknowledged = at24c02_write_data(buffer[i]);
    }
    at24c02_stop();
    if (acknowledged == 0U)
    {
        return HAL_ERROR;
    }

    return HAL_OK;
}

/*
 * 函数名：at24c02_read_byte
 * 函数功能：从指定地址读取一个字节
 * 函数参数：memAddr：起始存储地址；data：接收字节的输出地址
 * 函数返回值：成功返回 HAL_OK，否则返回相应的 HAL 错误状态
 * */
HAL_StatusTypeDef at24c02_read_byte(uint8_t memAddr, uint8_t *data)
{
    return at24c02_random_addr_read(memAddr, data, 1U);
}

/*
 * 函数名：at24c02_random_addr_read
 * 函数功能：从指定地址开始连续读取数据
 * 函数参数：memAddr：起始存储地址；buffer：数据缓冲区；size：字节数
 * 函数返回值：成功返回 HAL_OK，否则返回相应的 HAL 错误状态
 * */
HAL_StatusTypeDef at24c02_random_addr_read(uint8_t memAddr, uint8_t *buffer, uint8_t size)
{
    uint8_t i;
    uint8_t acknowledged;

    if (buffer == NULL || size == 0U)
    {
        return HAL_ERROR;
    }

    at24c02_start();
    acknowledged = at24c02_write_data(AT24C02_SLAVE_ADDR_WRITE);
    if (acknowledged != 0U) acknowledged = at24c02_write_data(memAddr);
    if (acknowledged != 0U)
    {
        at24c02_start();
        acknowledged = at24c02_write_data(AT24C02_SLAVE_ADDR_READ);
    }
    for (i = 0U; i < size && acknowledged != 0U; i++)
    {
        at24c02_read_data(&buffer[i], i + 1U < size);
    }
    at24c02_stop();
    return acknowledged != 0U ? HAL_OK : HAL_ERROR;
}
