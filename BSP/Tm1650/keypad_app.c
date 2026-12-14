#include "keypad_app.h"
#include "tm1650.h"
#include "uart/uart.h"
#include "LCD/lcd_control.h"
#include "task/task_exec.h"
#include "servo/servo.h"
#include "FM225/face_app.h"
#include "ZW83080/zw83080_app.h"
#include "at24c02/at24c02.h"
#include "nfc/nfc_app.h"

#define LOCK_PASSWORD_LENGTH 6U /* 门锁密码固定为六位数字。 */
#define DEFAULT_LOCK_PASSWORD "123456"
#define LOCK_PASSWORD_EEPROM_ADDRESS 0U
#define KEYPAD_DOUBLE_A_WINDOW_MS 1000U
#define KEYPAD_DOUBLE_BIO_MS 450U
#define KEYPAD_D_HOLD_MS 2000U
#define KEYPAD_IDLE_TIMEOUT_MS 30000U
#define BIO_MESSAGE_MS 2500U

typedef enum
{
    KEYPAD_FLOW_IDLE = 0, /* 当前没有密码或生物特征操作。 */
    KEYPAD_FLOW_PASSWORD_ENTRY, /* 正在输入用于开锁的六位密码。 */
    KEYPAD_FLOW_CHANGE_OLD_PASSWORD, /* 等待验证当前门锁密码。 */
    KEYPAD_FLOW_CHANGE_NEW_PASSWORD, /* 当前密码验证通过，等待新密码。 */
    KEYPAD_FLOW_FINGER_PASSWORD, /* 等待授权添加指纹的密码。 */
    KEYPAD_FLOW_FACE_PASSWORD,
    KEYPAD_FLOW_CARD_PASSWORD
} KeypadFlow_t;

static KeypadFlow_t g_keypad_flow = KEYPAD_FLOW_IDLE; /* 记录当前键盘功能流程。 */
static uint8_t g_password_storage_ready;
static char g_password_input[LOCK_PASSWORD_LENGTH + 1U]; /* 暂存用户输入的六位密码。 */
static uint8_t g_password_input_length; /* 记录已输入的密码位数。 */
static uint8_t g_hash_pending; /* 标记是否已经收到第一次确认键 #。 */
static uint8_t manage_delete, unlock_display;
static uint8_t g_password_page_ready, g_bio_ui_active;
static uint32_t last_activity_tick;
static char bio_pending_key;
static char stable;

static char pending_password[LOCK_PASSWORD_LENGTH];
static uint32_t write_tick;
static uint8_t write_pending;

/*
 * 函数名：keypad_password_active
 * 函数功能：检查当前是否需要保留密码页
 * 函数参数：无
 * 函数返回值：需要保留返回 1，否则返回 0
 * */
uint8_t keypad_password_active(void)
{
    return g_password_page_ready;
}

/*
 * 函数名：keypad_allows_verify
 * 函数功能：判断键盘是否处于可并行验证的状态
 * 函数参数：无
 * 函数返回值：允许并行验证返回 1，否则返回 0
 * */
uint8_t keypad_allows_verify(void)
{
    return !unlock_display && !write_pending &&
           (g_keypad_flow == KEYPAD_FLOW_IDLE || g_keypad_flow == KEYPAD_FLOW_PASSWORD_ENTRY);
}

/*
 * 函数名：bio_activity
 * 函数功能：记录生物识别或操作结果的显示起始时间
 * 函数参数：无
 * 函数返回值：无
 * */
void bio_activity(void)
{
    last_activity_tick = HAL_GetTick();
    g_bio_ui_active = 1U;
}

/*
 * 函数名：password_storage_read
 * 函数功能：读取六位门锁密码并补上字符串结束符
 * 函数参数：password：至少七字节的输出缓冲区
 * 函数返回值：读取成功返回 HAL_OK，否则返回总线错误状态
 * */
static HAL_StatusTypeDef password_storage_read(char *password)
{
    HAL_StatusTypeDef status;

    status = at24c02_random_addr_read(LOCK_PASSWORD_EEPROM_ADDRESS,
                                     (uint8_t *)password,
                                     LOCK_PASSWORD_LENGTH);
    if (status != HAL_OK)
    {
        return status;
    }
    password[LOCK_PASSWORD_LENGTH] = '\0';
    return HAL_OK;
}

/*
 * 函数名：password_is_valid
 * 函数功能：检查六位密码是否全部为数字
 * 函数参数：password：待检查的六位密码
 * 函数返回值：有效返回 1，否则返回 0
 * */
static uint8_t password_is_valid(const char *password)
{
    uint8_t i;

    for (i = 0U; i < LOCK_PASSWORD_LENGTH; i++)
    {
        if (password[i] < '0' || password[i] > '9')
        {
            return 0U;
        }
    }
    return 1U;
}

/*
 * 函数名：password_storage_write
 * 函数功能：启动密码页写入并保留待校验的数据
 * 函数参数：password：待写入的六位密码
 * 函数返回值：成功提交返回 1，否则返回 0
 * */
static uint8_t password_storage_write(const char *password)
{
    if (at24c02_write_page_start(LOCK_PASSWORD_EEPROM_ADDRESS,
          (const uint8_t *)password, LOCK_PASSWORD_LENGTH) != HAL_OK) return 0U;
    memcpy(pending_password, password, sizeof(pending_password));
    write_tick = HAL_GetTick();
    write_pending = 1U;
    return 1U;
}

/*
 * 函数名：password_storage_init
 * 函数功能：检查存储内容，仅在密码区全擦除时启动默认密码写入
 * 函数参数：无
 * 函数返回值：密码有效或已提交初始化写入返回 1，否则返回 0
 * */
static uint8_t password_storage_init(void)
{
    char stored_password[LOCK_PASSWORD_LENGTH + 1U];

    g_password_storage_ready = 0U;
    if (at24c02_init() != HAL_OK)
    {
        return 0U;
    }
    if (password_storage_read(stored_password) != HAL_OK)
    {
        return 0U;
    }
    if (password_is_valid(stored_password) == 0U)
    {
        uint8_t i;
        /* 只初始化全擦除的密码区；异常数据保留现场，禁用密码验证。 */
        for (i = 0U; i < LOCK_PASSWORD_LENGTH; ++i)
            if ((uint8_t)stored_password[i] != 0xFFU) return 0U;
        return password_storage_write(DEFAULT_LOCK_PASSWORD);
    }

    g_password_storage_ready = 1U;
    return 1U;
}

/*
 * 函数名：keypad_uart_send
 * 函数功能：通过中断方式发送键盘调试消息
 * 函数参数：message：发送完成前持续有效的字符串
 * 函数返回值：无
 * */
static void keypad_uart_send(const char *message)
{
    (void)HAL_UART_Transmit_IT(&debugUart, (uint8_t *)message, (uint16_t)strlen(message));
}

/*
 * 函数名：keypad_init
 * 函数功能：初始化门锁密码存储并报告总线异常
 * 函数参数：无
 * 函数返回值：无
 * */
void keypad_init(void)
{
    if (!password_storage_init()) keypad_uart_send("LOCK:ERROR:EEPROM_INIT\r\n");
}

/*
 * 函数名：password_write_poll
 * 函数功能：写周期结束后回读密码并更新验证状态
 * 函数参数：无
 * 函数返回值：无
 * */
static void password_write_poll(void)
{
    char stored[LOCK_PASSWORD_LENGTH + 1U];
    uint8_t changing = g_password_storage_ready;
    if ((uint32_t)(HAL_GetTick() - write_tick) < 5U) return;
    write_pending = 0U;
    g_password_storage_ready = password_storage_read(stored) == HAL_OK &&
        !memcmp(stored, pending_password, sizeof(pending_password));
    memset(pending_password, 0, sizeof(pending_password));
    if (!g_password_storage_ready) {
        bio_activity();
        LCD_PassResult_Update(LCD_PASS_STORAGE);
        keypad_uart_send("LOCK:ERROR:EEPROM_WRITE\r\n");
    } else if (changing) {
        bio_activity();
        LCD_PassPrompt_Update(LCD_PASS_PROMPT_CHANGED);
        keypad_uart_send("LOCK:CHANGE:SUCCESS\r\n");
    }
}

/*
 * 函数名：keypad_render_password_input
 * 函数功能：根据已输入位数刷新密码遮罩
 * 函数参数：无
 * 函数返回值：无
 * */
static void keypad_render_password_input(void)
{
    if (g_password_page_ready) LCD_PassInput_Update(g_password_input_length);
}

/*
 * 函数名：keypad_show_max_password_digits
 * 函数功能：提示密码最多允许输入六位
 * 函数参数：无
 * 函数返回值：无
 * */
static void keypad_show_max_password_digits(void)
{
    keypad_uart_send("LOCK:ERROR:MAX_6_DIGITS\r\n"); /* 通过 UART1 提示密码最多输入六位。 */
    LCD_PassResult_Update(LCD_PASS_LENGTH);
}

/*
 * 函数名：keypad_begin_password_entry
 * 函数功能：从待机状态进入普通密码开锁页面
 * 函数参数：无
 * 函数返回值：无
 * */
static void keypad_begin_password_entry(void)
{
    if (g_keypad_flow != KEYPAD_FLOW_IDLE) return;
    g_bio_ui_active = 0U;
    pass_in(); /* 绘制密码输入标题和密码框。 */
    g_password_page_ready = 1U; /* 允许后续刷新密码框内容。 */
    g_keypad_flow = KEYPAD_FLOW_PASSWORD_ENTRY; /* 将后续数字输入设为开锁密码。 */
    keypad_render_password_input(); /* 清空并刷新密码框内部。 */
}

/*
 * 函数名：keypad_clear_password_input
 * 函数功能：清除已输入密码和连续确认标记
 * 函数参数：无
 * 函数返回值：无
 * */
static void keypad_clear_password_input(void)
{
    memset(g_password_input, 0, sizeof(g_password_input)); /* 清除旧输入，避免不同操作之间残留密码。 */
    g_password_input_length = 0U; /* 将输入位数归零。 */
    g_hash_pending = 0U; /* 清除等待第二次 # 确认的状态。 */
    keypad_render_password_input(); /* 同步清除 LCD 上显示的密码。 */
}

/*
 * 函数名：keypad_finish_flow
 * 函数功能：清除密码并结束当前输入流程
 * 函数参数：无
 * 函数返回值：无
 * */
static void keypad_finish_flow(void)
{
    keypad_clear_password_input(); /* 清除本次操作中输入的密码。 */
    g_keypad_flow = KEYPAD_FLOW_IDLE; /* 结束当前操作并回到待机状态。 */
}

/*
 * 函数名：keypad_reset_after_unlock
 * 函数功能：开锁时清除按键和密码，等待自动关锁完成
 * 函数参数：无
 * 函数返回值：无
 * */
void keypad_reset_after_unlock(void)
{
    unlock_display = 1U;
    bio_pending_key = 0;
    g_password_page_ready = 0U;
    keypad_finish_flow();
}

/*
 * 函数名：keypad_return_to_default
 * 函数功能：清除输入和提示状态并恢复待机页
 * 函数参数：无
 * 函数返回值：无
 * */
static void keypad_return_to_default(void)
{
    bio_pending_key = 0;
    g_password_page_ready = 0U;
    keypad_finish_flow();
    g_bio_ui_active = 0U;
    moren();
}

/*
 * 函数名：keypad_start_password_change
 * 函数功能：双击 A 后进入旧密码验证流程
 * 函数参数：无
 * 函数返回值：无
 * */
static void keypad_start_password_change(void)
{
    if ((g_keypad_flow != KEYPAD_FLOW_IDLE && g_keypad_flow != KEYPAD_FLOW_PASSWORD_ENTRY) ||
        g_password_input_length != 0U) return; /* 仅在空密码页上接受新的长按功能键。 */

    keypad_clear_password_input(); /* 新操作开始前清空密码输入缓存。 */
    g_keypad_flow = KEYPAD_FLOW_CHANGE_OLD_PASSWORD;
    LCD_PassPrompt_Update(LCD_PASS_PROMPT_CHANGE_OLD);
    keypad_uart_send("LOCK:CHANGE:ENTER_OLD_PASSWORD\r\n");
}

/*
 * 函数名：keypad_manage
 * 函数功能：根据单击或双击选择管理操作并请求密码授权
 * 函数参数：key：指纹键 B、人脸键 C 或门禁卡键 D；deleting：非零表示删除
 * 函数返回值：无
 * */
static void keypad_manage(char key, uint8_t deleting)
{
    bio_pending_key = 0;
    if (g_keypad_flow != KEYPAD_FLOW_IDLE || !verification_allowed()) return;
    end_verification();
    keypad_begin_password_entry();
    manage_delete = deleting;
    if (key == 'D') {
        g_keypad_flow = KEYPAD_FLOW_CARD_PASSWORD;
        LCD_PassPrompt_Update(deleting ? LCD_PASS_CARD_DELETE : LCD_PASS_CARD_ADD);
    } else if (key == 'B') {
        g_keypad_flow = KEYPAD_FLOW_FINGER_PASSWORD;
        LCD_PassPrompt_Update(deleting ? LCD_PASS_FINGER_DELETE : LCD_PASS_FINGER_ADD);
    } else {
        g_keypad_flow = KEYPAD_FLOW_FACE_PASSWORD;
        LCD_PassPrompt_Update(deleting ? LCD_PASS_FACE_DELETE : LCD_PASS_FACE_ADD);
    }
}

/*
 * 函数名：keypad_confirm_password
 * 函数功能：校验输入密码并执行开锁、管理授权或改密操作
 * 函数参数：无
 * 函数返回值：无
 * */
static void keypad_confirm_password(void)
{
    char stored_password[LOCK_PASSWORD_LENGTH + 1U];

    if (g_password_input_length != LOCK_PASSWORD_LENGTH) /* 确认时必须恰好输入六位数字。 */
    {
        keypad_uart_send("LOCK:ERROR:PASSWORD_LENGTH\r\n"); /* 位数不正确时报告错误。 */
        LCD_PassResult_Update(LCD_PASS_LENGTH);
        keypad_clear_password_input(); /* 清除错误长度的输入，允许重新输入。 */
        return;
    }

    g_password_input[LOCK_PASSWORD_LENGTH] = '\0'; /* 将六位输入转换为以空字符结尾的字符串。 */

    if (g_password_storage_ready == 0U ||
        password_storage_read(stored_password) != HAL_OK ||
        password_is_valid(stored_password) == 0U)
    {
        keypad_uart_send("LOCK:ERROR:EEPROM\r\n");
        LCD_PassResult_Update(LCD_PASS_STORAGE);
        keypad_finish_flow();
        return;
    }

    if (g_keypad_flow == KEYPAD_FLOW_CHANGE_OLD_PASSWORD ||
        g_keypad_flow == KEYPAD_FLOW_CARD_PASSWORD ||
        g_keypad_flow == KEYPAD_FLOW_FINGER_PASSWORD ||
        g_keypad_flow == KEYPAD_FLOW_FACE_PASSWORD) /* 这些流程首先需要验证当前密码。 */
    {
        if (memcmp(g_password_input, stored_password, LOCK_PASSWORD_LENGTH) != 0) /* 逐位比较 EEPROM 中的当前密码。 */
        {
            keypad_uart_send("LOCK:ERROR:OLD_PASSWORD\r\n"); /* 密码不匹配时拒绝本次操作。 */
            LCD_PassResult_Update(LCD_PASS_ERROR); /* 在 LCD 上显示密码错误。 */
            keypad_finish_flow(); /* 清除输入并结束当前授权流程。 */
            return;
        }

        if (g_keypad_flow == KEYPAD_FLOW_CHANGE_OLD_PASSWORD) /* A 键流程在旧密码通过后继续设置新密码。 */
        {
            g_keypad_flow = KEYPAD_FLOW_CHANGE_NEW_PASSWORD; /* 切换到等待新密码的阶段。 */
            keypad_clear_password_input(); /* 开始收集新密码前清空旧密码。 */
            LCD_PassPrompt_Update(LCD_PASS_PROMPT_CHANGE_NEW);
            keypad_uart_send("LOCK:CHANGE:ENTER_NEW_PASSWORD\r\n"); /* 提示输入六位新密码并按两次 # 确认。 */
            return;
        }

        if (g_keypad_flow == KEYPAD_FLOW_CARD_PASSWORD)
        {
            nfc_manage(manage_delete);
        }
        else if (g_keypad_flow == KEYPAD_FLOW_FINGER_PASSWORD)
        {
            fingerprint_manage(manage_delete);
        }
        else
        {
            face_manage(manage_delete);
        }
        g_password_page_ready = 0U;
        bio_activity();
        keypad_finish_flow();
        return;
    }

    if (g_keypad_flow == KEYPAD_FLOW_PASSWORD_ENTRY) /* 处理普通开锁密码的验证结果。 */
    {
        if (memcmp(g_password_input, stored_password, LOCK_PASSWORD_LENGTH) != 0) /* 检查输入是否与 EEPROM 中的门锁密码一致。 */
        {
            keypad_uart_send("LOCK:ERROR:PASSWORD\r\n"); /* 通过 UART1 报告开锁密码验证失败。 */
            LCD_PassResult_Update(LCD_PASS_ERROR); /* 在 LCD 上显示密码错误。 */
            keypad_clear_password_input(); /* 清空密码输入，允许用户重新输入。 */
            return;
        }

        grant_access(AUTH_PASSWORD);
        keypad_uart_send("LOCK:UNLOCK:SUCCESS\r\n");
        return;
    }

    if (g_keypad_flow == KEYPAD_FLOW_CHANGE_NEW_PASSWORD) /* 新密码确认后更新当前运行中的密码。 */
    {
        if (password_storage_write(g_password_input) == 0U)
        {
            keypad_uart_send("LOCK:ERROR:EEPROM_WRITE\r\n");
            LCD_PassResult_Update(LCD_PASS_STORAGE);
            keypad_finish_flow();
            return;
        }
        keypad_finish_flow(); /* 清除输入并结束改密流程。 */
        g_password_page_ready = 0U;
    }
}

/*
 * 函数名：keypad_password_input
 * 函数功能：处理密码输入、退格及确认按键
 * 函数参数：key：已消抖的按键字符
 * 函数返回值：无
 * */
static void keypad_password_input(char key)
{
    if (g_keypad_flow == KEYPAD_FLOW_IDLE) return; /* 待机时普通数字键不进入密码处理。 */

    if (key >= '0' && key <= '9') /* 只将数字键作为密码字符接收。 */
    {
        g_hash_pending = 0U; /* 任何数字键都会中断改密码流程中的双 # 确认。 */
        if (g_password_input_length >= LOCK_PASSWORD_LENGTH) /* 第七位数字表示输入过长。 */
        {
            keypad_show_max_password_digits(); /* 保留已输入的六位，并提示不能继续输入。 */
            return;
        }
        g_password_input[g_password_input_length++] = key; /* 将数字追加到密码输入缓冲区。 */
        LCD_PassResult_Update(LCD_PASS_INPUT); /* 输入新密码字符时清除上一次的结果提示。 */
        keypad_render_password_input(); /* 只显示与已输入位数相同的星号。 */
        keypad_uart_send("LOCK:PASSWORD:DIGIT\r\n"); /* 发送不包含密码明文的输入进度事件。 */
    }
    else if (key == '*') /* 星号键用于删除最后输入的一位。 */
    {
        if (g_password_input_length > 0U) /* 只有缓冲区非空时才执行删除。 */
        {
            g_password_input[--g_password_input_length] = '\0'; /* 删除最后一位并保持字符串结束符。 */
        }
        g_hash_pending = 0U; /* 删除字符后要求重新连续按两次 #。 */
        LCD_PassResult_Update(LCD_PASS_INPUT);
        keypad_render_password_input(); /* 刷新删除一位后的星号。 */
    }
    else if (key == '#') /* 根据当前操作，用一次或连续两次 # 确认六位密码。 */
    {
        if (g_keypad_flow != KEYPAD_FLOW_CHANGE_NEW_PASSWORD) /* 旧密码、开锁和授权密码按一次 # 验证。 */
        {
            keypad_confirm_password(); /* 普通流程在第一次 # 时立即检查密码。 */
        }
        else if (g_hash_pending != 0U) /* 改密码流程已经收到第一次 #，本次作为第二次确认。 */
        {
            keypad_confirm_password(); /* 检查六位密码并执行改密流程。 */
        }
        else
        {
            g_hash_pending = 1U; /* 改密码流程记录第一次 #，等待第二次确认。 */
        }
    }
    else
    {
        g_hash_pending = 0U; /* 其他按键会中断改密码流程中的双 # 确认。 */
    }
}

/*
 * 函数名：keypad_scan_press
 * 函数功能：持续轮询键盘并消抖，屏蔽期间按住的键和断线时的旧按键
 * 函数参数：enabled：当前是否允许接收按键；settled：本轮成功采样且消抖完成的标志
 * 函数返回值：新按下的按键字符，无新按键返回 0
 * */
static char keypad_scan_press(uint8_t enabled, uint8_t *settled)
{
    static const char keypad_layout[4][4] = {
        {'1', '2', '3', 'A'},
        {'4', '5', '6', 'B'},
        {'7', '8', '9', 'C'},
        {'*', '0', '#', 'D'}
    };
    static char candidate;
    static uint8_t offline;
    uint8_t raw;
    char key = 0;

    *settled = 0U;
    if (TM1650_ReadKeyRaw(&raw) != HAL_OK)
    {
        candidate = stable;
        if (!offline && !TM1650_GetBusMode())
        {
            offline = 1U;
            keypad_uart_send("TM1650 offline\r\n");
        }
        return 0;
    }
    if ((raw & 0xE4U) == 0x44U) key = keypad_layout[(raw >> 3) & 3U][raw & 3U];
    if (offline || !enabled)
    {
        if (offline) keypad_uart_send("TM1650 recovered I2C1 PB8/PB9\r\n");
        offline = 0U;
        candidate = stable = key;
        return 0;
    }
    if (key != candidate)
    {
        candidate = key;
        return 0;
    }
    *settled = 1U;
    if (key == stable) return 0;
    stable = key;
    return key;
}

/*
 * 函数名：keypad_d_gesture
 * 函数功能：区分单击识别人脸、双击录卡和长按删卡，屏蔽期间丢弃未完成的手势
 * 函数参数：key：新按下的键；now：当前节拍；enabled：允许处理按键的标志
 * 函数返回值：无
 * */
static void keypad_d_gesture(char key, uint32_t now, uint8_t enabled)
{
    static enum { D_IDLE, D_DOWN, D_RELEASED } phase;
    static uint32_t tick;
    if (!enabled || (key && key != 'D')) {
        phase = D_IDLE;
        return;
    }
    if (phase == D_RELEASED && (uint32_t)(now - tick) > KEYPAD_DOUBLE_BIO_MS) {
        phase = D_IDLE;
        face_verify_once();
    }
    if (key == 'D') {
        if (phase == D_RELEASED) {
            phase = D_IDLE;
            keypad_manage('D', 0U);
        } else {
            phase = D_DOWN;
            tick = now;
        }
    } else if (phase == D_DOWN) {
        if (stable != 'D') {
            phase = D_RELEASED;
            tick = now;
        } else if ((uint32_t)(now - tick) >= KEYPAD_D_HOLD_MS) {
            phase = D_IDLE;
            keypad_manage('D', 1U);
        }
    }
}

/*
 * 函数名：App_Keypad_Service
 * 函数功能：推进密码写入、按键消抖、单双击判断及页面超时
 * 函数参数：无
 * 函数返回值：无
 * */
void App_Keypad_Service(void)
{
    static uint32_t first_a_press_tick, bio_press_tick;
    static uint8_t a_press_pending;
    uint32_t now = HAL_GetTick();
    uint8_t enabled, settled;
    char key;

    if (write_pending) {
        password_write_poll();
        return;
    }
    enabled = !LCD_BootActive() && servo_is_locked() && !unlock_display &&
              !face_managing() && !fingerprint_managing() && !nfc_managing();
    key = keypad_scan_press(enabled, &settled);
    if (!enabled || !TM1650_GetBusMode())
    {
        keypad_d_gesture(0, now, 0U);
        a_press_pending = 0U;
        bio_pending_key = 0;
        g_hash_pending = 0U;
    }
    else if (settled) keypad_d_gesture(key, now, 1U);
    if (LCD_BootActive()) return;
    if (!servo_is_locked())
    {
        unlock_display = 1U;
        return;
    }
    if (unlock_display)
    {
        unlock_display = 0U;
        keypad_return_to_default();
        return;
    }
    if (!enabled) return;
    if (g_bio_ui_active && !g_password_page_ready && !zw83080_is_busy() &&
        (uint32_t)(now - last_activity_tick) >= BIO_MESSAGE_MS) {
        g_bio_ui_active = 0U;
        if (face_verifying()) LCD_BioStatus_Update(LCD_FACE_VERIFY);
        else moren();
    }
    if (g_password_page_ready && (uint32_t)(now - last_activity_tick) >= KEYPAD_IDLE_TIMEOUT_MS)
    {
        a_press_pending = 0U;
        end_verification();
        keypad_return_to_default();
        return;
    }
    /* 读失败或松手仍在消抖时，不用旧键值触发手势；页面超时仍正常执行。 */
    if (!settled) return;
    if (a_press_pending && (uint32_t)(now - first_a_press_tick) > KEYPAD_DOUBLE_A_WINDOW_MS)
        a_press_pending = 0U;
    if (bio_pending_key && (uint32_t)(now - bio_press_tick) > KEYPAD_DOUBLE_BIO_MS)
        keypad_manage(bio_pending_key, 0U);

    if (!key) return;
    last_activity_tick = now;
    if (key != 'A') a_press_pending = 0U;
    /* 首位数字也确认前一次单击，不能把管理密码当作开锁密码。 */
    if (bio_pending_key && key >= '0' && key <= '9') keypad_manage(bio_pending_key, 0U);
    if (key != bio_pending_key) bio_pending_key = 0;

    if (key == 'B' || key == 'C')
    {
        if (g_keypad_flow != KEYPAD_FLOW_IDLE) return;
        if (bio_pending_key == key) keypad_manage(key, 1U);
        else
        {
            bio_pending_key = key;
            bio_press_tick = now;
        }
    }
    else if (key == 'D') return; /* 手势已在每轮扫描后处理。 */
    else if (key == 'A')
    {
        keypad_begin_password_entry();
        if (g_keypad_flow != KEYPAD_FLOW_PASSWORD_ENTRY || g_password_input_length) return;
        if (a_press_pending)
        {
            a_press_pending = 0U;
            end_verification();
            keypad_start_password_change();
        }
        else
        {
            a_press_pending = 1U;
            first_a_press_tick = now;
        }
    }
    else
    {
        keypad_begin_password_entry();
        keypad_password_input(key);
    }
}
