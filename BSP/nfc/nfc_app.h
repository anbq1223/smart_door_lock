#ifndef NFC_APP_H
#define NFC_APP_H

#include <stdint.h>

/*
 * 函数名：nfc_init
 * 函数功能：启动读卡器并安排分批加载卡库
 * 函数参数：无
 * 函数返回值：无
 * */
void nfc_init(void);

/*
 * 函数名：nfc_managing
 * 函数功能：判断是否正在等待管理刷卡或更新卡库
 * 函数参数：无
 * 函数返回值：管理中返回 1，否则返回 0
 * */
uint8_t nfc_managing(void);

/*
 * 函数名：nfc_manage
 * 函数功能：开始一次已通过密码验证的卡片管理操作
 * 函数参数：remove_card：非零删除所刷的卡，零录入新卡
 * 函数返回值：无
 * */
void nfc_manage(uint8_t remove_card);

/*
 * 函数名：App_NFC_Service
 * 函数功能：轮询读卡器、处理卡片验证并推进卡库读写
 * 函数参数：无
 * 函数返回值：无
 * */
void App_NFC_Service(void);

#endif
