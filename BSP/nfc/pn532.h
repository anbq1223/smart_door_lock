#ifndef PN532_H
#define PN532_H

#include <stdint.h>

typedef struct {
    uint8_t length;
    uint8_t uid[10];
} PN532_Card;

typedef enum { PN532_PENDING, PN532_EMPTY, PN532_CARD, PN532_ERROR } PN532_Event;

/*
 * 函数名：pn532_init
 * 函数功能：初始化 PC0 时钟线、PC1 数据线并安排上电握手
 * 函数参数：无
 * 函数返回值：无
 * */
void pn532_init(void);

/*
 * 函数名：pn532_poll
 * 函数功能：推进握手、寻卡或故障重连，每轮仅处理有限字节
 * 函数参数：card：读卡成功时接收完整卡号
 * 函数返回值：等待中、无卡、读到卡或通信异常
 * */
PN532_Event pn532_poll(PN532_Card *card);

#endif
