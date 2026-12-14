#ifndef __AT24C02_H__
#define __AT24C02_H__

#include "main.h"

#define AT24C02_SLAVE_ADDR_WRITE 0xA0U
#define AT24C02_SLAVE_ADDR_READ  0xA1U
#define AT24C02_PAGE_SIZE        8U

/*
 * 函数名：at24c02_init
 * 函数功能：初始化 AT24C02 的 I2C 接口
 * 函数参数：无
 * 函数返回值：成功返回 HAL_OK，否则返回相应的 HAL 错误状态
 * */
HAL_StatusTypeDef at24c02_init(void);
/*
 * 函数名：at24c02_write_byte
 * 函数功能：向指定地址写入一个字节
 * 函数参数：memAddr：起始存储地址；data：要发送的数据
 * 函数返回值：成功返回 HAL_OK，否则返回相应的 HAL 错误状态
 * */
HAL_StatusTypeDef at24c02_write_byte(uint8_t memAddr, uint8_t data);
/*
 * 函数名：at24c02_write_page
 * 函数功能：从指定地址开始在同一页内写入数据
 * 函数参数：memAddr：起始存储地址；buffer：数据缓冲区；size：字节数
 * 函数返回值：成功返回 HAL_OK，否则返回相应的 HAL 错误状态
 * */
HAL_StatusTypeDef at24c02_write_page(uint8_t memAddr, const uint8_t *buffer, uint8_t size);

/*
 * 函数名：at24c02_write_page_start
 * 函数功能：发送一页内的数据后立即返回，内部写周期由调用方等待
 * 函数参数：memAddr：起始地址；buffer：待写数据；size：字节数
 * 函数返回值：收到应答返回 HAL_OK，否则返回 HAL_ERROR
 * */
HAL_StatusTypeDef at24c02_write_page_start(uint8_t memAddr, const uint8_t *buffer, uint8_t size);
/*
 * 函数名：at24c02_read_byte
 * 函数功能：从指定地址读取一个字节
 * 函数参数：memAddr：起始存储地址；data：接收字节的输出地址
 * 函数返回值：成功返回 HAL_OK，否则返回相应的 HAL 错误状态
 * */
HAL_StatusTypeDef at24c02_read_byte(uint8_t memAddr, uint8_t *data);
/*
 * 函数名：at24c02_random_addr_read
 * 函数功能：从指定地址开始连续读取数据
 * 函数参数：memAddr：起始存储地址；buffer：数据缓冲区；size：字节数
 * 函数返回值：成功返回 HAL_OK，否则返回相应的 HAL 错误状态
 * */
HAL_StatusTypeDef at24c02_random_addr_read(uint8_t memAddr, uint8_t *buffer, uint8_t size);

#endif
