# 天问语音驱动

## 接线

| STM32F103 | 天问模块 |
| --- | --- |
| PA2（USART2 TX） | RX |
| PA3（USART2 RX） | TX（仅播报时可不接） |
| GND | GND |

STM32F103VET6 使用 USART2 默认引脚，**115200、8N1**。接线前确认模块供电和串口逻辑电平兼容。若模块波特率不同，修改 [tianwen.h](tianwen.h) 的 `TIANWEN_BAUD_RATE`。当前仅向天问发送播报指令，不使用天问回传进行开锁。

## 在代码中播放

Keil 和 EIDE 已加入 `tianwen.c`。[task_exec.c](../task/task_exec.c) 的 `app_init()` 初始化串口，`app_register_tasks()` 每 5 ms 调度一次 `Tianwen_Service()`。密码开锁播报 `kaisuo`，人脸和指纹分别播报对应的识别、录入、删除结果。一次操作只提交一条提示。

```c
#include "Tianwen/tianwen.h"

void PlayUnlockPrompt(void)
{
    HAL_StatusTypeDef status = Tianwen_Play(TIANWEN_UNLOCK);
    if (status != HAL_OK)
    {
        /* 检查串口初始化状态和枚举值。 */
    }
}
```

上例提交 `kaisuo\r\n`，对应“已开锁，欢迎回家”。返回 `HAL_OK` 仅表示已接受请求，不代表播放完成。驱动自动添加回车和换行，使用 USART2 中断发送。串口忙时下次轮询重试；待发送提示只保留最新一条。两条指令默认间隔 1600 ms，可按录音时长调整 `TIANWEN_GAP_MS`。

移植时，将 `tianwen.c` 加入编译，`BSP` 加入头文件搜索路径，启用 STM32F1 HAL UART。初始化系统时钟后调用 `Tianwen_Init(TIANWEN_BAUD_RATE)`，在轮询任务中调用 `Tianwen_Service()`。驱动已定义 `USART2_IRQHandler()`，不要重复定义。

## 用串口助手测试

1. 观察主板发出的指令：USB 转串口 RX 接 PA2，GND 共地，TX 悬空。打开串口助手，选择 **115200、8N1**。
2. 在待机页完成一次密码开锁，应收到 `kaisuo\r\n`；按 D 验证人脸，应收到对应的成功或失败指令。
3. 单独测试天问：先断开 PA2 与模块 RX 的连接，再用电平匹配的 USB 转串口 TX 接模块 RX，并共地。发送下表中的文本指令，末尾加 CRLF。

USART1 仅用于调试，不转发指令。下表拼写与天问端协议一致，包括 `faild` 及结尾的 `successs`。

## 枚举与指令对照表

| 枚举值 | 串口文本 | 播放内容 |
| --- | --- | --- |
| `TIANWEN_UNLOCK` | `kaisuo` | 已开锁，欢迎回家 |
| `TIANWEN_FACE_SUCCESS` | `facesuccess` | 人脸识别成功 |
| `TIANWEN_FACE_FAILED` | `facefaild` | 人脸识别失败 |
| `TIANWEN_FACE_ADD_SUCCESS` | `faceaddsuccesss` | 人脸添加成功 |
| `TIANWEN_FACE_ADD_FAILED` | `faceaddfaild` | 人脸添加失败 |
| `TIANWEN_FACE_DELETE_SUCCESS` | `facedelsuccess` | 人脸删除成功 |
| `TIANWEN_FACE_DELETE_FAILED` | `facedelfaild` | 人脸删除失败 |
| `TIANWEN_TOUCH_SUCCESS` | `touchsuccess` | 指纹识别成功 |
| `TIANWEN_TOUCH_FAILED` | `touchfaild` | 指纹识别失败 |
| `TIANWEN_TOUCH_ADD_SUCCESS` | `touchaddsuccesss` | 指纹添加成功 |
| `TIANWEN_TOUCH_ADD_FAILED` | `touchaddfaild` | 指纹添加失败 |
| `TIANWEN_TOUCH_DELETE_SUCCESS` | `touchdelsuccesss` | 指纹删除成功 |
| `TIANWEN_TOUCH_DELETE_FAILED` | `touchdelfaild` | 指纹删除失败 |
