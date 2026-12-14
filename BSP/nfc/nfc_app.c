#include "nfc_app.h"
#include "pn532.h"
#include "task/task_exec.h"
#include "at24c02/at24c02.h"
#include "Tm1650/keypad_app.h"
#include "LCD/lcd_control.h"
#include <string.h>

/* AT24C02：0x00～0x05 为密码，0x06～0x0F 保留；卡库 0x10～0xFF。 */
#define CARD_BASE 0x10U
#define RECORD_SIZE 16U
#define CARD_COUNT ((256U - CARD_BASE) / RECORD_SIZE)
#define MANAGE_MS 15000U
#define WRITE_MS 8U
#define CLEAR_SAMPLES 2U /* 连续两次寻卡均为空，才允许再次刷卡。 */
#if AT24C02_PAGE_SIZE != 8U || (CARD_BASE % AT24C02_PAGE_SIZE) || CARD_BASE < 0x10U
#error Invalid_NFC_EEPROM_layout
#endif

enum { IDLE, WAIT_CLEAR, WAIT_CARD, WRITE_PAGE, CHECK_PAGE };
static PN532_Card cards[CARD_COUNT];
static uint8_t loaded, state, deleting, slot, page_offset, clear_needed;
static uint8_t record[RECORD_SIZE];
static uint32_t started, written, load_tick;

/*
 * 函数名：record_crc
 * 函数功能：对卡号、长度和格式标记计算 CRC16
 * 函数参数：data：十六字节卡记录
 * 函数返回值：前十四字节的校验值
 * */
static uint16_t record_crc(const uint8_t *data)
{
    uint16_t crc = 0xFFFFU;
    uint8_t i, bit;
    for (i = 0U; i < RECORD_SIZE - 2U; ++i) {
        crc ^= (uint16_t)data[i] << 8;
        for (bit = 0U; bit < 8U; ++bit)
            crc = (uint16_t)((crc << 1) ^ ((crc & 0x8000U) ? 0x1021U : 0U));
    }
    return crc;
}

/*
 * 函数名：load_record
 * 函数功能：检查卡号长度、格式和校验值，空槽或损坏记录不参与开锁
 * 函数参数：card：内存卡槽；data：读出的卡记录
 * 函数返回值：无
 * */
static void load_record(PN532_Card *card, const uint8_t *data)
{
    uint8_t len = data[10];
    memset(card, 0, sizeof(*card));
    if ((len != 4U && len != 7U && len != 10U) || data[11] != 'N' ||
        data[12] != 'F' || data[13] != 1U ||
        record_crc(data) != ((uint16_t)data[14] << 8 | data[15])) return;
    card->length = len;
    memcpy(card->uid, data, len);
}

/*
 * 函数名：nfc_init
 * 函数功能：启动读卡器并安排分批加载卡库
 * 函数参数：无
 * 函数返回值：无
 * */
void nfc_init(void)
{
    loaded = state = deleting = 0U;
    clear_needed = CLEAR_SAMPLES;
    load_tick = HAL_GetTick();
    pn532_init();
}

/*
 * 函数名：nfc_managing
 * 函数功能：判断是否正在等待管理刷卡或更新卡库
 * 函数参数：无
 * 函数返回值：管理中返回 1，否则返回 0
 * */
uint8_t nfc_managing(void)
{
    return state != IDLE;
}

/*
 * 函数名：finish_manage
 * 函数功能：结束本次管理并提示结果，移卡前禁止再次验证
 * 函数参数：result：卡操作结果
 * 函数返回值：无
 * */
static void finish_manage(LCD_CardState_t result)
{
    state = IDLE;
    clear_needed = CLEAR_SAMPLES;
    bio_activity();
    LCD_CardStatus_Update(result, deleting);
}

/*
 * 函数名：nfc_manage
 * 函数功能：开始一次已通过密码验证的卡片管理操作
 * 函数参数：remove_card：非零删除所刷的卡，零录入新卡
 * 函数返回值：无
 * */
void nfc_manage(uint8_t remove_card)
{
    if (nfc_managing()) return;
    deleting = remove_card;
    if (loaded != CARD_COUNT) { finish_manage(LCD_CARD_ERROR); return; }
    started = HAL_GetTick();
    state = WAIT_CLEAR;
    LCD_CardStatus_Update(clear_needed ? LCD_CARD_REMOVE : LCD_CARD_CHECK, deleting);
}

/*
 * 函数名：prepare_change
 * 函数功能：确定写入槽位，新增时先写卡号页再提交校验页，删除时顺序相反
 * 函数参数：card：本次卡号；match：匹配槽位；empty：空槽位
 * 函数返回值：无
 * */
static void prepare_change(const PN532_Card *card, uint8_t match, uint8_t empty)
{
    uint16_t crc;
    if (deleting && match == CARD_COUNT) { finish_manage(LCD_CARD_UNKNOWN); return; }
    if (!deleting && match != CARD_COUNT) { finish_manage(LCD_CARD_DUPLICATE); return; }
    if (!deleting && empty == CARD_COUNT) { finish_manage(LCD_CARD_FULL); return; }
    slot = deleting ? match : empty;
    page_offset = deleting ? AT24C02_PAGE_SIZE : 0U;
    memset(record, 0, sizeof(record));
    if (!deleting) {
        memcpy(record, card->uid, card->length);
        record[10] = card->length;
        record[11] = 'N';
        record[12] = 'F';
        record[13] = 1U;
        crc = record_crc(record);
        record[14] = (uint8_t)(crc >> 8);
        record[15] = (uint8_t)crc;
    }
    state = WRITE_PAGE;
}

/*
 * 函数名：update_record
 * 函数功能：每轮最多写入或回读一页，两页均核对通过才更新缓存
 * 函数参数：无
 * 函数返回值：无
 * */
static void update_record(void)
{
    uint8_t check[AT24C02_PAGE_SIZE];
    uint16_t addr = CARD_BASE + slot * RECORD_SIZE + page_offset;
    if (addr < CARD_BASE || addr + sizeof(check) > 256U) goto error;
    if (state == WRITE_PAGE) {
        if (at24c02_write_page_start((uint8_t)addr, record + page_offset, sizeof(check)) != HAL_OK)
            goto error;
        written = HAL_GetTick();
        state = CHECK_PAGE;
        return;
    }
    if ((uint32_t)(HAL_GetTick() - written) < WRITE_MS) return;
    if (at24c02_random_addr_read((uint8_t)addr, check, sizeof(check)) != HAL_OK ||
        memcmp(check, record + page_offset, sizeof(check))) goto error;
    if (page_offset == (deleting ? AT24C02_PAGE_SIZE : 0U)) {
        page_offset ^= AT24C02_PAGE_SIZE;
        state = WRITE_PAGE;
        return;
    }
    load_record(&cards[slot], record);
    finish_manage(LCD_CARD_SAVED);
    return;
error:
    /* 可能已写入部分数据。停止使用旧缓存，下轮从 EEPROM 重新核对。 */
    loaded = 0U;
    load_tick = HAL_GetTick();
    finish_manage(LCD_CARD_ERROR);
}

/*
 * 函数名：App_NFC_Service
 * 函数功能：轮询读卡器、处理卡片验证并推进卡库读写
 * 函数参数：无
 * 函数返回值：无
 * */
void App_NFC_Service(void)
{
    PN532_Card card;
    PN532_Event event;
    uint8_t i, match = CARD_COUNT, empty = CARD_COUNT;
    if (state == WRITE_PAGE || state == CHECK_PAGE) { update_record(); return; }
    if (loaded < CARD_COUNT && keypad_allows_verify() &&
        (uint32_t)(HAL_GetTick() - load_tick) >= 20U) {
        load_tick = HAL_GetTick();
        if (at24c02_random_addr_read((uint8_t)(CARD_BASE + loaded * RECORD_SIZE),
                                     record, RECORD_SIZE) == HAL_OK) {
            load_record(&cards[loaded], record);
            ++loaded;
        }
        return;
    }
    event = pn532_poll(&card);
    if (nfc_managing() && (uint32_t)(HAL_GetTick() - started) >= MANAGE_MS) {
        finish_manage(LCD_CARD_TIMEOUT);
        return;
    }
    if (event == PN532_PENDING) return;
    if (event == PN532_ERROR) {
        clear_needed = CLEAR_SAMPLES;
        if (nfc_managing()) finish_manage(LCD_CARD_OFFLINE);
        return;
    }
    if (event == PN532_EMPTY) {
        if (clear_needed && --clear_needed) return;
        if (state == WAIT_CLEAR) {
            state = WAIT_CARD;
            LCD_CardStatus_Update(LCD_CARD_WAIT, deleting);
        }
        return;
    }
    if (clear_needed || state == WAIT_CLEAR || loaded != CARD_COUNT) {
        if (state == WAIT_CLEAR && !clear_needed) LCD_CardStatus_Update(LCD_CARD_REMOVE, deleting);
        clear_needed = CLEAR_SAMPLES;
        return;
    }
    clear_needed = CLEAR_SAMPLES;
    if (state == IDLE && !verification_allowed()) return;
    for (i = 0U; i < CARD_COUNT; ++i) {
        if (!cards[i].length && empty == CARD_COUNT) empty = i;
        if (cards[i].length == card.length && !memcmp(cards[i].uid, card.uid, card.length)) match = i;
    }
    if (state == WAIT_CARD) prepare_change(&card, match, empty);
    else if (match != CARD_COUNT) grant_access(AUTH_CARD);
    else if (!keypad_password_active()) {
        bio_activity();
        LCD_CardStatus_Update(LCD_CARD_UNKNOWN, 0U);
    }
}
