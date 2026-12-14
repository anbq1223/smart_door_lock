# FM225 人脸门锁模块

> 当前 STM32F103VET6 工程使用 UART4（PC10 TX、PC11 RX，115200 8N1）。`face_app.c` 通过轮询任务处理 D 键单次验证、C 键录入和双击 C 删除首条记录。管理操作需要密码授权。下文为原版独立测试说明，USART3 接线和同步调用示例不适用于当前工程。

## 文件与依赖

| 文件 | 职责 |
| --- | --- |
| `fm225_uart.c/.h` | 初始化 USART3，通过接收中断缓存字节，完成协议组帧、异或校验、应答匹配和超时处理。底层接口为 `FM225_UART_Init` 和 `FM225_UART_Transact`。 |
| `door_lock.c/.h` | 组织业务命令并解析应答，提供人脸识别、录入、删除和查询接口。应用代码只需包含 `FM225/door_lock.h`。 |
| `User/Source/main.c` | 初始化按键和蜂鸣器 GPIO，轮询和消抖，调用门锁接口并按返回值控制蜂鸣器。 |

移植时将两个模块的 `.c` 文件加入工程，并使能 STM32F1 HAL 的 GPIO、UART、RCC 和 Cortex 模块。先执行 `HAL_Init()` 并配置系统时钟。本工程使用自己的延时实现，需用 HCLK 的 MHz 数调用 `delay_init()`。随后调用 `DoorLock_Init()`，为模组预留 1 秒上电时间。如需确认模组在线，可调用 `DoorLock_GetStatus()`。

接口在主循环中串行调用。识别和录入会同步等待模组完成采集，运行期间保持 USART3 接收中断和 HAL 时基可用。

## USART3 接线

模组串口格式为 **115200 8N1**。

| STM32 | FM225 |
| --- | --- |
| PB10，USART3 TX | RX |
| PB11，USART3 RX | TX |
| GND | GND |

调试器可通过 SWD 查看接口返回值和输出变量。当前测试固件通过 PC7 蜂鸣器提示操作结果。

## 应用接口

| 接口 | 用法 |
| --- | --- |
| `DoorLock_Init()` | 初始化 USART3，等待 FM225 启动。 |
| `DoorLock_Verify(timeout_s, &user)` | 识别一次，返回匹配用户的 ID、用户名和管理员标志。 |
| `DoorLock_Enroll(name, is_admin, timeout_s, &id)` | 单次正脸录入，输出模组分配的用户 ID。用户名最多 32 字节，`is_admin` 取 0 或 1。 |
| `DoorLock_DeleteUser(id)` | 按 ID 删除一个已注册用户。 |
| `DoorLock_DeleteFirstUser(&id)` | 查询列表，删除模组返回的第一位用户，并输出已删除的 ID。 |
| `DoorLock_GetUserInfo(id, &user)` | 按 ID 查询用户信息。 |
| `DoorLock_GetUsers(&users)` | 查询用户总数和 ID 列表。通过 `users.count` 确定有效长度。 |
| `DoorLock_GetStatus(&state)` | 查询模组状态。状态 0 表示空闲。 |
| `DoorLock_GetVersion(version, capacity)` | 读取以空字符结尾的版本字符串。缓冲区容量以字节计。 |
| `DoorLock_Reset()` | 发送模组复位命令。 |
| `DoorLock_DeleteAll()` | 清除全部已注册人脸。 |

识别和录入的 `timeout_s` 以秒为单位，传 0 使用模组默认的 10 秒。识别、录入及删除首位用户的输出指针可传 `NULL`。查询接口需传入有效输出指针。仅在接口返回成功后读取输出数据。

### 返回值

| 返回值 | 含义 |
| --- | --- |
| `DOOR_LOCK_OK`（0） | 成功。 |
| `DOOR_LOCK_INVALID_ARGUMENT`（-1） | 参数无效。 |
| `DOOR_LOCK_COMM_ERROR`（-2） | 串口或协议帧错误。 |
| `DOOR_LOCK_REPLY_TIMEOUT`（-3） | 主控等待模组应答超时。 |
| `DOOR_LOCK_INVALID_REPLY`（-4） | 应答里的业务数据缺失或无效。 |
| `DOOR_LOCK_NO_USERS`（-5） | 删除首位用户时发现列表为空。 |
| 正数 | FM225 原始结果码。常见值为 8（未匹配或用户不存在）、10（人脸已录入）、13（模组采集超时）。 |

## 板上按键测试

| 按键 | 引脚 | 按下电平 | 操作 |
| --- | --- | --- | --- |
| KEY0 | PC9 | 低 | 识别一次，采集时间 10 秒。 |
| KEY1 | PC8 | 低 | 添加一张正脸，用户名为 `door_user`，采集时间 30 秒。 |
| KEY2 | PA0 | 高 | 删除当前用户列表中的第一位用户。 |

主循环每 5 ms 采样一次，电平稳定 20 ms 后确认按下或松开。按住只执行一次。每步操作结束并听到提示音后再进行下一步。PC7 蜂鸣器成功短鸣约 50 ms，失败长鸣约 800 ms。

### 用例一　录入、识别、删除

从空白测试用户库开始，用一张未录入的人脸依次执行下面的操作。KEY2 删除列表首位，因此这个用例只录入一位测试用户。

| 步骤 | 操作 | 预期结果 |
| --- | --- | --- |
| 1 | 复位开发板，等待自检音结束后再等约 1 秒。 | 复位时蜂鸣器响约 250 ms，随后模组完成启动等待。 |
| 2 | 正对摄像头，按一次 KEY1。 | 完成录入后短鸣。 |
| 3 | 保持同一张脸，按一次 KEY0。 | 匹配到刚录入的用户后短鸣。 |
| 4 | 保持同一张脸，再按一次 KEY1。 | 重复录入返回 `DOOR_LOCK_FACE_ALREADY_ENROLLED`（10），蜂鸣器长鸣。 |
| 5 | 按一次 KEY2。 | 删除列表首位的测试用户后短鸣。 |
| 6 | 保持同一张脸，再按一次 KEY0。 | 无法匹配已注册人脸，蜂鸣器长鸣。 |

### 用例二　按 API 验证用户 ID

把下面的函数放在 `main.c` 的 `main()` 前面。在 `DoorLock_Init()` 成功后、进入按键循环前执行一次 `result = DoorLock_TestFace();`，在下一行设断点查看 `result`。使用尚未录入的人脸，保持正对摄像头直到识别结束。此用例按本次录入返回的 ID 清理测试记录，可在已有用户的模组上执行。

```c
#include "FM225/door_lock.h"

#define DOOR_LOCK_TEST_ID_MISMATCH (-100)  /* 识别返回的 ID 与本次录入不一致。 */

/*
    功能：录入测试人脸，查询并识别该用户，再按录入 ID 删除测试记录。
    参数：无
    返回值：
        DOOR_LOCK_OK 表示通过。其他值表示接口错误或测试 ID 不匹配。
*/
DoorLock_Result DoorLock_TestFace(void)
{
    uint16_t test_id;               /* 保存本次录入的用户 ID。 */
    DoorLock_UserInfo user;         /* 保存查询或识别返回的用户信息。 */
    DoorLock_Result result;         /* 保存当前步骤的结果。 */
    DoorLock_Result delete_result;  /* 单独记录测试人脸的清理结果。 */

    result = DoorLock_Enroll("test_face", 0U, 30U, &test_id);
    if (result != DOOR_LOCK_OK) {
        return result;             /* 本次录入失败时直接返回。 */
    }

    result = DoorLock_GetUserInfo(test_id, &user);
    if (result == DOOR_LOCK_OK) {
        result = DoorLock_Verify(10U, &user);
        if (result == DOOR_LOCK_OK && user.id != test_id) {
            result = DOOR_LOCK_TEST_ID_MISMATCH;
        }
    }

    /* 录入成功后尝试清理测试 ID，即使后续查询或识别失败。 */
    delete_result = DoorLock_DeleteUser(test_id);
    if (delete_result != DOOR_LOCK_OK) {
        return delete_result;      /* 优先报告清理失败，便于按 test_id 补删。 */
    }
    return result;
}
```

预期返回 `DOOR_LOCK_OK`。识别成功但返回了另一个用户 ID 时，示例返回 `-100`。调试时可在删除调用前查看 `test_id`，删除成功后可通过 `DoorLock_GetUsers()` 检查列表里是否还包含该 ID。
