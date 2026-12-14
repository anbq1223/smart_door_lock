#include "lcd_control.h"
#include "lcd_text.h"
#include "pic.h"
#include "servo/servo.h"
#include <string.h>

#define INK  0x1126U
#define TEAL 0x036CU
#define WARN 0xB940U
#define PALE 0xEFBFU
#define COLS (LCD_W / 8U)
enum { TITLE, SUBJECT, RESULT, HINT, FOOT, ROWS };
static const uint16_t y_pos[ROWS] = {13, 62, 105, 151, 210};
static const uint16_t background[ROWS] = {TEAL, WHITE, PALE, WHITE, INK};
static uint8_t content[ROWS][COLS];
static uint16_t color[ROWS];
static uint8_t cursor[ROWS];
static uint8_t home;

#define BOOT_SIZE 64U
#define BOOT_HOLD_MS 3000U
static enum { BOOT_OFF, BOOT_CLEAR, BOOT_IMAGE, BOOT_HOLD, BOOT_HOME } boot;
static uint16_t boot_y;
static uint32_t boot_tick;

/*
 * 函数名：line
 * 函数功能：将双字节汉字或等宽数字居中排入待绘制行
 * 函数参数：row：行号；text：文字；fg：前景色
 * 函数返回值：无
 * */
static void line(uint8_t row, const uint8_t *text, uint16_t fg)
{
    uint8_t data[COLS];
    size_t n = text ? strlen((const char *)text) : 0U;
    memset(data, ' ', sizeof(data));
    if (n && n <= COLS) memcpy(data + (COLS - n) / 2U, text, n);
    if (fg == color[row] && !memcmp(content[row], data, COLS)) return;
    memcpy(content[row], data, COLS);
    color[row] = fg;
    cursor[row] = 0U;
}

/*
 * 函数名：page
 * 函数功能：安排标题、主题、结果、提示和底栏的刷新
 * 函数参数：title：标题；subject：主题；result：结果；hint：提示；foot：底栏；fg：结果颜色
 * 函数返回值：无
 * */
static void page(const uint8_t *title, const uint8_t *subject, const uint8_t *result,
                 const uint8_t *hint, const uint8_t *foot, uint16_t fg)
{
    home = title == txt_home && subject == txt_idle;
    line(TITLE, title, WHITE);
    line(SUBJECT, subject, INK);
    line(RESULT, result, fg);
    line(HINT, hint, INK);
    line(FOOT, foot, WHITE);
}

/*
 * 函数名：clear
 * 函数功能：清空显示区域并使各行缓存失效
 * 函数参数：无
 * 函数返回值：无
 * */
void clear(void)
{
    LCD_Fill(0, 0, LCD_W, LCD_H, WHITE);
    memset(content, 0, sizeof(content));
    memset(cursor, COLS, sizeof(cursor));
    home = 0U;
}

/*
 * 函数名：kaiji
 * 函数功能：启动居中开机图显示，完整显示三秒后进入待机页
 * 函数参数：无
 * 函数返回值：无
 * */
void kaiji(void)
{
    boot = BOOT_CLEAR;
    boot_y = 0U;
}

/*
 * 函数名：LCD_BootActive
 * 函数功能：判断开机画面是否尚未切换到待机界面
 * 函数参数：无
 * 函数返回值：开机显示中返回 1，否则返回 0
 * */
uint8_t LCD_BootActive(void)
{
    return boot != BOOT_OFF;
}

/*
 * 函数名：boot_service
 * 函数功能：分批写入白底、原图和待机背景，每次最多刷新 1024 个像素
 * 函数参数：无
 * 函数返回值：无
 * */
static void boot_service(void)
{
    uint16_t end, bg = WHITE;
    if (boot == BOOT_IMAGE) {
        LCD_ShowPicture((LCD_W - BOOT_SIZE) / 2U, (LCD_H - BOOT_SIZE) / 2U + boot_y,
                        BOOT_SIZE, 16U, gImage_1 + boot_y * BOOT_SIZE * 2U);
        boot_y += 16U;
        if (boot_y == BOOT_SIZE) {
            boot_tick = HAL_GetTick();
            boot = BOOT_HOLD;
        }
        return;
    }
    if (boot == BOOT_HOLD) {
        if ((uint32_t)(HAL_GetTick() - boot_tick) < BOOT_HOLD_MS) return;
        boot = BOOT_HOME;
        boot_y = 0U;
    }
    end = LCD_H;
    if (boot == BOOT_HOME) {
        if (boot_y < 42U) { bg = TEAL; end = 42U; }
        else if (boot_y < 92U) end = 92U;
        else if (boot_y < 134U) { bg = PALE; end = 134U; }
        else if (boot_y < 196U) end = 196U;
        else bg = INK;
    }
    if (end > boot_y + 4U) end = boot_y + 4U;
    LCD_Fill(0, boot_y, LCD_W, end, bg);
    boot_y = end;
    if (boot_y != LCD_H) return;
    boot_y = 0U;
    if (boot == BOOT_CLEAR) {
        boot = BOOT_IMAGE;
    } else {
        boot = BOOT_OFF;
        moren();
        memset(cursor, 0, sizeof(cursor));
    }
}

/*
 * 函数名：moren
 * 函数功能：显示待机界面
 * 函数参数：无
 * 函数返回值：无
 * */
void moren(void)
{
    if (!home) page(txt_home, txt_idle, txt_manual, txt_methods, txt_card_hint, TEAL);
}

/*
 * 函数名：pass_in
 * 函数功能：显示密码输入界面
 * 函数参数：无
 * 函数返回值：无
 * */
void pass_in(void)
{
    page(txt_pass, txt_input, NULL, NULL, txt_confirm, INK);
}

/*
 * 函数名：LCD_PassPrompt_Update
 * 函数功能：显示密码修改或管理授权提示
 * 函数参数：prompt：操作阶段
 * 函数返回值：无
 * */
void LCD_PassPrompt_Update(LCD_PassPrompt_t prompt)
{
    static const uint8_t *const titles[] = {txt_change, txt_change, txt_change,
        txt_face_add, txt_face_del, txt_finger_add, txt_finger_del, txt_card_add, txt_card_del};
    const uint8_t *subject = txt_auth;
    if ((unsigned)prompt >= sizeof(titles) / sizeof(titles[0])) return;
    if (prompt == LCD_PASS_PROMPT_CHANGE_OLD) subject = txt_old;
    if (prompt == LCD_PASS_PROMPT_CHANGE_NEW) subject = txt_new;
    if (prompt == LCD_PASS_PROMPT_CHANGED) page(txt_change, txt_ok, txt_changed, NULL, txt_idle, TEAL);
    else {
        page(titles[prompt], subject, NULL, NULL,
             prompt == LCD_PASS_PROMPT_CHANGE_NEW ? txt_twice : txt_confirm, INK);
        LCD_PassInput_Update(0U);
    }
}

/*
 * 函数名：LCD_PassInput_Update
 * 函数功能：用星号和下划线显示六位输入进度
 * 函数参数：input_length：已输入的位数
 * 函数返回值：无
 * */
void LCD_PassInput_Update(uint8_t input_length)
{
    uint8_t mask[] = "_  _  _  _  _  _";
    uint8_t i;
    for (i = 0; i < input_length && i < 6U; ++i) mask[3U * i] = '*';
    line(RESULT, mask, INK);
}

/*
 * 函数名：verified
 * 函数功能：显示验证来源及开锁动作
 * 函数参数：source：验证来源提示
 * 函数返回值：无
 * */
static void verified(const uint8_t *source)
{
    page(txt_lock, source, txt_opening, txt_relock, NULL, TEAL);
}

/*
 * 函数名：LCD_CardStatus_Update
 * 函数功能：显示门禁卡验证及管理提示
 * 函数参数：status：刷卡状态；deleting：非零表示删卡
 * 函数返回值：无
 * */
void LCD_CardStatus_Update(LCD_CardState_t status, uint8_t deleting)
{
    static const uint8_t *const messages[] = {
        txt_waiting, txt_card_wait, txt_card_remove, txt_card_ok, txt_ok, txt_card_unknown,
        txt_card_dup, txt_card_full, txt_card_error, txt_card_timeout, txt_card_offline
    };
    const uint8_t *subject = deleting ? txt_card_del : txt_card_add;
    if ((unsigned)status >= sizeof(messages) / sizeof(messages[0])) return;
    if (status == LCD_CARD_OK) { verified(txt_card_ok); return; }
    if (status == LCD_CARD_UNKNOWN && !deleting) subject = txt_lock;
    page(txt_card, subject, messages[status], NULL,
         status == LCD_CARD_CHECK ? NULL : (status <= LCD_CARD_REMOVE ? txt_waiting : txt_idle),
         status <= LCD_CARD_SAVED ? TEAL : WARN);
}

/*
 * 函数名：LCD_PassResult_Update
 * 函数功能：更新密码验证结果提示
 * 函数参数：state：密码状态
 * 函数返回值：无
 * */
void LCD_PassResult_Update(LCD_PassState_t state)
{
    const uint8_t *msg = NULL;
    switch (state) {
    case LCD_PASS_SUCCESS: verified(txt_pass_ok); return;
    case LCD_PASS_ERROR: msg = txt_error; break;
    case LCD_PASS_LOCKED: msg = txt_locked; break;
    case LCD_PASS_INVALID: msg = txt_expired; break;
    case LCD_PASS_LENGTH: msg = txt_max; break;
    case LCD_PASS_STORAGE: msg = txt_storage; break;
    default: break;
    }
    line(HINT, msg, WARN);
}

/*
 * 函数名：LCD_PassCountdown_Update
 * 函数功能：以分和秒显示剩余锁定时间
 * 函数参数：seconds_left：剩余秒数
 * 函数返回值：无
 * */
void LCD_PassCountdown_Update(uint16_t seconds_left)
{
    uint8_t text[] = "00:00";
    text[0] += seconds_left / 600U % 10U;
    text[1] += seconds_left / 60U % 10U;
    text[3] += seconds_left / 10U % 6U;
    text[4] += seconds_left % 10U;
    line(RESULT, text, WARN);
}

/*
 * 函数名：LCD_BioStatus_Update
 * 函数功能：显示人脸管理进度或待机识别结果
 * 函数参数：status：人脸识别或管理状态
 * 函数返回值：无
 * */
void LCD_BioStatus_Update(LCD_FaceState_t status)
{
    const uint8_t *msg = txt_retry;
    switch (status) {
    case LCD_FACE_OK: verified(txt_face_ok); return;
    case LCD_FACE_ADD: page(txt_face, txt_face_add, txt_ready, NULL, txt_waiting, TEAL); return;
    case LCD_FACE_DELETE: page(txt_face, txt_face_del, txt_waiting, NULL, NULL, TEAL); return;
    case LCD_FACE_ADDED: case LCD_FACE_DELETED:
        page(txt_face, status == LCD_FACE_ADDED ? txt_face_add : txt_face_del, txt_ok, NULL, txt_idle, TEAL); return;
    case LCD_FACE_WAIT: page(txt_face, txt_waiting, txt_checking, NULL, NULL, TEAL); return;
    case LCD_FACE_VERIFY: page(txt_home, txt_face, txt_ready, txt_methods, txt_checking, TEAL); return;
    case LCD_FACE_ONLINE: page(txt_home, txt_online, txt_manual, txt_methods, txt_manage, TEAL); return;
    case LCD_FACE_BUSY: page(txt_home, txt_face, txt_busy, txt_methods, txt_retry, WARN); return;
    case LCD_FACE_TIMEOUT: msg = txt_timeout; break;
    case LCD_FACE_COMM: msg = txt_comm; break;
    case LCD_FACE_INVALID: msg = txt_invalid; break;
    case LCD_FACE_EMPTY: msg = txt_empty; break;
    case LCD_FACE_DUPLICATE: msg = txt_duplicate; break;
    case LCD_FACE_MISS: msg = txt_miss; break;
    case LCD_FACE_HOLD: msg = txt_hold; break;
    case LCD_FACE_FAILED: msg = txt_fail; break;
    default: break;
    }
    page(txt_home, txt_face, msg, txt_methods, txt_retry, WARN);
}

/*
 * 函数名：LCD_FingerprintResult_Update
 * 函数功能：显示指纹验证进度和结果
 * 函数参数：status：0 未匹配，1 成功，2 识别中
 * 函数返回值：无
 * */
void LCD_FingerprintResult_Update(uint8_t status)
{
    if (status == 1U) verified(txt_finger_ok);
    else if (status == 2U) page(txt_lock, txt_finger, txt_checking, NULL, txt_waiting, TEAL);
    else page(txt_lock, txt_finger, txt_finger_miss, txt_lift, txt_retry, WARN);
}

/*
 * 函数名：LCD_FingerprintAdmin_Update
 * 函数功能：显示指纹录入或删除进度及结果
 * 函数参数：deleting：非零表示删除；status：0 失败，1 成功，2 进行中
 * 函数返回值：无
 * */
void LCD_FingerprintAdmin_Update(uint8_t deleting, uint8_t status)
{
    page(txt_finger, deleting ? txt_finger_del : txt_finger_add,
         status == 2U ? txt_waiting : (status ? txt_ok : txt_fail),
         !deleting && status == 2U ? txt_touch : NULL, status == 2U ? NULL : txt_idle, status ? TEAL : WARN);
}

/*
 * 函数名：LCD_PassUI_Service
 * 函数功能：检查舵机故障，每次最多刷新四个汉字的像素量
 * 函数参数：无
 * 函数返回值：无
 * */
void LCD_PassUI_Service(void)
{
    uint8_t row, budget = 8U;
    if (LCD_BootActive()) {
        boot_service();
        return;
    }
    if (servo_fault()) page(txt_lock, txt_fail, txt_fault, txt_check, NULL, WARN);
    else if (servo_is_closing()) page(txt_lock, txt_waiting, txt_closing, NULL, NULL, TEAL);
    for (row = 0U; row < ROWS; ++row) {
        while (cursor[row] < COLS) {
            uint8_t *s = content[row] + cursor[row];
            uint8_t width = *s >= 0x80U ? 2U : 1U;
            uint16_t x = cursor[row] * 8U, y = y_pos[row];
            if (budget < width) return;
            if (width == 2U) LCD_ShowChinese16x16(x, y, s, color[row], background[row], 16, 0);
            else LCD_ShowChar(x, y, *s, color[row], background[row], 16, 0);
            cursor[row] += width;
            budget -= width;
        }
    }
}
