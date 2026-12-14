#include "door_lock.h"  /* 引入门锁应用层的接口和类型。 */
#include "fm225_uart.h"  /* 调用底层串口驱动完成收发。 */
#include <string.h>  /* 提供 memcpy，用于复制用户名和应答数据。 */

#define FM225_CMD_RESET           0x10U  /* 复位模组的命令码。 */
#define FM225_CMD_GET_STATUS      0x11U  /* 查询模组工作状态的命令码。 */
#define FM225_CMD_VERIFY          0x12U  /* 执行一次人脸识别的命令码。 */
#define FM225_CMD_ENROLL_SINGLE   0x1DU  /* 执行单次正脸录入的命令码。 */
#define FM225_CMD_DELETE_USER     0x20U  /* 按 ID 删除用户的命令码。 */
#define FM225_CMD_DELETE_ALL      0x21U  /* 清空用户库的命令码。 */
#define FM225_CMD_GET_USER_INFO   0x22U  /* 查询指定用户信息的命令码。 */
#define FM225_CMD_GET_USERS       0x24U  /* 读取已注册用户列表的命令码。 */
#define FM225_CMD_GET_VERSION     0x30U  /* 查询模组版本字符串的命令码。 */
#define FM225_FACE_FRONT          0x01U  /* 单次录入应答中的正脸方向标志。 */

#define DOOR_LOCK_STARTUP_MS      1000U  /* 模组启动等待时间，单位为毫秒。 */
#define DOOR_LOCK_COMMAND_MS      1000U  /* 普通命令的应答等待时间，单位为毫秒。 */
#define DOOR_LOCK_DEFAULT_S       10U  /* 采集超时字段为 0 时采用的默认秒数。 */
#define FM225_USER_INFO_LENGTH    (2U + DOOR_LOCK_USER_NAME_SIZE + 1U)  /* 用户信息的固定长度，包含 2 字节 ID、用户名和 1 字节管理员标志。 */

static FM225_UART_Response reply;
static uint32_t boot_tick;
static uint8_t boot_wait;
static uint8_t pending_cmd;

/*
 * 函数名：door_lock_comm_result
 * 函数功能：将 HAL 通信状态转换为门锁接口结果
 * 函数参数：status：串口驱动返回的 HAL 状态
 * 函数返回值：转换后的 DoorLock_Result
 * */
static DoorLock_Result door_lock_comm_result(HAL_StatusTypeDef status)
{
    if (status == HAL_OK) {  /* 判断底层操作是否成功。 */
        return DOOR_LOCK_OK;  /* 底层成功映射为门锁接口成功。 */
    }
    return status == HAL_TIMEOUT ? DOOR_LOCK_REPLY_TIMEOUT : DOOR_LOCK_COMM_ERROR;  /* 分别映射等待超时和其他通信错误。 */
}

/*
 * 函数名：door_lock_command
 * 函数功能：发送业务命令，接收应答并保留模组原始结果码
 * 函数参数：command：FM225 命令码；data：请求数据地址，length 为 0 时可传 NULL；length：请求数据的字节数；timeout_ms：等待应答的时限，单位为毫秒
 * 函数返回值：模组结果码，或主控通信错误码
 * */
static DoorLock_Result door_lock_command(uint8_t command, const uint8_t *data,
                                          uint16_t length, uint32_t timeout_ms)
{
    HAL_StatusTypeDef status = FM225_UART_Transact(command, data, length,  /* 调用串口驱动发送命令并等待对应应答。 */
                                                   &reply, timeout_ms);  /* 将业务数据写入共享缓存，并限制应答等待时间。 */

    return status == HAL_OK ? (DoorLock_Result)reply.result : door_lock_comm_result(status);  /* 收到有效应答时保留模组原始结果码，否则返回主控错误码。 */
}

/*
 * 函数名：door_lock_decode_id
 * 函数功能：按高字节在前的顺序解析用户 ID
 * 函数参数：data：至少两个连续字节的起始地址
 * 函数返回值：解析得到的 16 位用户 ID
 * */
static uint16_t door_lock_decode_id(const uint8_t *data)
{
    return ((uint16_t)data[0] << 8) | data[1];  /* 把高字节左移 8 位，再与低字节拼成用户 ID。 */
}

/*
 * 函数名：door_lock_decode_user
 * 函数功能：从共享应答缓存提取用户信息。调用前需校验长度
 * 函数参数：user：用户信息的输出地址
 * 函数返回值：无
 * */
static void door_lock_decode_user(DoorLock_UserInfo *user)
{
    user->id = door_lock_decode_id(reply.data);  /* 从应答开头的两个字节读取用户 ID。 */
    memcpy(user->name, reply.data + 2U, DOOR_LOCK_USER_NAME_SIZE);  /* 跳过 ID，复制固定宽度的用户名字段。 */
    user->name[DOOR_LOCK_USER_NAME_SIZE] = '\0';  /* 在本地字符串末尾补上结束符。 */
    user->is_admin = reply.data[2U + DOOR_LOCK_USER_NAME_SIZE];  /* 读取用户名之后的管理员标志。 */
}

/*
 * 函数名：door_lock_capture_wait
 * 函数功能：根据模组采集时限和传输余量计算主控等待时间
 * 函数参数：timeout_s：模组采集超时秒数，0 使用默认的 10 秒；margin_ms：预留给应答传输的毫秒数
 * 函数返回值：主控等待时间，单位为毫秒
 * */
static uint32_t door_lock_capture_wait(uint8_t timeout_s, uint32_t margin_ms)
{
    uint32_t seconds = timeout_s == 0U ? DOOR_LOCK_DEFAULT_S : timeout_s;  /* 模组参数为 0 时，主控按默认采集时长计算。 */

    return seconds * 1000U + margin_ms;  /* 将秒换算为毫秒，再加上应答传输余量。 */
}

/*
 * 函数名：DoorLock_Init
 * 函数功能：初始化 UART4 并记录模组启动时间，不阻塞等待
 * 函数参数：无
 * 函数返回值：成功返回 DOOR_LOCK_OK，否则返回通信错误码
 * */
DoorLock_Result DoorLock_Init(void)
{
    HAL_StatusTypeDef status = FM225_UART_Init();  /* 初始化模组串口和接收中断。 */

    boot_tick = HAL_GetTick();
    boot_wait = 1U;
    pending_cmd = 0U;
    return door_lock_comm_result(status);  /* 向调用方返回初始化结果。 */
}

/*
 * 函数名：face_send
 * 函数功能：启动人脸命令并保存待处理的命令码
 * 函数参数：cmd：命令码；data：请求数据，长度为零时可为空；len：数据字节数；wait_ms：应答时限（毫秒）
 * 函数返回值：发送已启动返回 DOOR_LOCK_PENDING，否则返回通信错误码
 * */
static DoorLock_Result face_send(uint8_t cmd, const uint8_t *data, uint16_t len, uint32_t wait_ms)
{
    HAL_StatusTypeDef status = FM225_UART_Start(cmd, data, len, wait_ms);
    if (status != HAL_OK) return door_lock_comm_result(status);
    pending_cmd = cmd;
    return DOOR_LOCK_PENDING;
}

/*
 * 函数名：DoorLock_Start
 * 函数功能：异步启动状态查询、人脸验证、录入或删除首个用户的操作
 * 函数参数：action：人脸操作类型
 * 函数返回值：启动成功返回 DOOR_LOCK_PENDING，启动等待期返回 DOOR_LOCK_NOT_READY，失败返回错误码
 * */
DoorLock_Result DoorLock_Start(FaceAction action)
{
    const uint8_t verify[] = {0U, DOOR_LOCK_DEFAULT_S};
    uint8_t enroll[1U + DOOR_LOCK_USER_NAME_SIZE + 2U] = {0};
    if (pending_cmd) return DOOR_LOCK_COMM_ERROR;
    if (boot_wait && (uint32_t)(HAL_GetTick() - boot_tick) < DOOR_LOCK_STARTUP_MS)
        return DOOR_LOCK_NOT_READY;
    boot_wait = 0U;
    switch (action) {
    case FACE_STATUS:
        return face_send(FM225_CMD_GET_STATUS, NULL, 0U, DOOR_LOCK_COMMAND_MS);
    case FACE_VERIFY:
        return face_send(FM225_CMD_VERIFY, verify, sizeof(verify),
                         door_lock_capture_wait(verify[1], 1000U));
    case FACE_ENROLL:
        memcpy(enroll + 1U, "face_user", sizeof("face_user"));
        enroll[sizeof(enroll) - 1U] = 30U;
        return face_send(FM225_CMD_ENROLL_SINGLE, enroll, sizeof(enroll),
                         door_lock_capture_wait(30U, 2000U));
    case FACE_DELETE_FIRST:
        return face_send(FM225_CMD_GET_USERS, NULL, 0U, DOOR_LOCK_COMMAND_MS);
    default:
        return DOOR_LOCK_INVALID_ARGUMENT;
    }
}

/*
 * 函数名：DoorLock_Poll
 * 函数功能：处理人脸应答，删除操作在查询用户列表后继续下发删除命令
 * 函数参数：无
 * 函数返回值：未完成返回 DOOR_LOCK_PENDING，成功返回 DOOR_LOCK_OK，否则返回错误码
 * */
DoorLock_Result DoorLock_Poll(void)
{
    uint8_t cmd = pending_cmd;
    HAL_StatusTypeDef status;
    if (!cmd) return DOOR_LOCK_INVALID_ARGUMENT;
    status = FM225_UART_Poll(&reply);
    if (status == HAL_BUSY) return DOOR_LOCK_PENDING;
    pending_cmd = 0U;
    if (status != HAL_OK) return door_lock_comm_result(status);
    if (reply.result != 0U) return reply.result;
    switch (cmd) {
    case FM225_CMD_GET_STATUS:
        if (!reply.length) return DOOR_LOCK_INVALID_REPLY;
        return reply.data[0] == 0U ? DOOR_LOCK_OK : DOOR_LOCK_MODULE_BUSY;
    case FM225_CMD_VERIFY:
        if (reply.length < FM225_USER_INFO_LENGTH + 1U ||
            door_lock_decode_id(reply.data) == DOOR_LOCK_INVALID_ID) return DOOR_LOCK_INVALID_REPLY;
        break;
    case FM225_CMD_ENROLL_SINGLE:
        if (reply.length != 3U || reply.data[2] != FM225_FACE_FRONT ||
            door_lock_decode_id(reply.data) == DOOR_LOCK_INVALID_ID) return DOOR_LOCK_INVALID_REPLY;
        break;
    case FM225_CMD_GET_USERS:
        if (!reply.length || reply.data[0] > DOOR_LOCK_MAX_USERS ||
            reply.length < 1U + 2U * reply.data[0]) return DOOR_LOCK_INVALID_REPLY;
        if (!reply.data[0]) return DOOR_LOCK_NO_USERS;
        if (door_lock_decode_id(reply.data + 1U) == DOOR_LOCK_INVALID_ID) return DOOR_LOCK_INVALID_REPLY;
        return face_send(FM225_CMD_DELETE_USER, reply.data + 1U, 2U, DOOR_LOCK_COMMAND_MS);
    case FM225_CMD_DELETE_USER:
        break;
    default:
        return DOOR_LOCK_INVALID_REPLY;
    }
    return DOOR_LOCK_OK;
}

/*
 * 函数名：DoorLock_Verify
 * 函数功能：执行一次人脸识别
 * 函数参数：timeout_s：模组采集超时秒数，0 使用默认的 10 秒；user：匹配用户信息的输出地址，只需识别结果时可传 NULL
 * 函数返回值：DOOR_LOCK_OK 表示匹配成功，否则返回模组或主控错误码
 * */
DoorLock_Result DoorLock_Verify(uint8_t timeout_s, DoorLock_UserInfo *user)
{
    const uint8_t data[] = {0U, timeout_s};  /* 第一个字节为 0，识别后允许模组继续接收命令。 */
    DoorLock_Result result = door_lock_command(FM225_CMD_VERIFY, data, sizeof(data),  /* 发送一次识别命令。 */
                                               door_lock_capture_wait(timeout_s, 1000U));  /* 主控在模组采集超时之外多等 1 秒。 */

    if (result != DOOR_LOCK_OK) {  /* 检查通信状态及模组识别结果。 */
        return result;  /* 识别失败时直接返回错误码。 */
    }
    if (reply.length < FM225_USER_INFO_LENGTH + 1U ||  /* 成功应答必须包含用户信息和一个解锁状态字节。 */
        door_lock_decode_id(reply.data) == DOOR_LOCK_INVALID_ID) {  /* 用户 ID 必须是可用的注册 ID。 */
        return DOOR_LOCK_INVALID_REPLY;  /* 应答字段缺失或 ID 无效时返回格式错误。 */
    }
    if (user != NULL) {  /* 仅在调用方提供输出地址时写回信息。 */
        door_lock_decode_user(user);  /* 解析用户 ID、用户名和管理员标志。 */
    }
    return DOOR_LOCK_OK;  /* 返回本次识别成功。 */
}

/*
 * 函数名：DoorLock_Enroll
 * 函数功能：执行一次正脸录入
 * 函数参数：name：以空字符结尾的用户名，最多 32 字节；is_admin：0 表示普通用户，1 表示管理员；timeout_s：模组采集超时秒数，0 使用默认的 10 秒；user_id：新用户 ID 的输出地址，只需录入结果时可传 NULL
 * 函数返回值：DOOR_LOCK_OK 表示录入成功，否则返回模组或主控错误码
 * */
DoorLock_Result DoorLock_Enroll(const char *name, uint8_t is_admin,
                                uint8_t timeout_s, uint16_t *user_id)
{
    uint8_t data[1U + DOOR_LOCK_USER_NAME_SIZE + 2U] = {0};  /* 准备管理员标志、用户名、方向和超时字段，默认填 0。 */
    uint16_t name_length = 0U;  /* 记录实际复制的用户名长度。 */
    uint16_t id;  /* 保存模组新分配的用户 ID。 */
    DoorLock_Result result;  /* 保存录入命令的执行结果。 */

    if (name == NULL || is_admin > 1U) {  /* 用户名须提供地址，管理员标志仅允许 0 或 1。 */
        return DOOR_LOCK_INVALID_ARGUMENT;  /* 参数不符合要求时直接返回。 */
    }
    while (name_length < DOOR_LOCK_USER_NAME_SIZE && name[name_length] != '\0') {  /* 在 32 字节的协议限制内查找用户名末尾。 */
        ++name_length;  /* 将当前字符计入用户名长度。 */
    }
    if (name[name_length] != '\0') {  /* 检查前 32 字节后是否仍有未结束的用户名。 */
        return DOOR_LOCK_INVALID_ARGUMENT;  /* 拒绝超过协议长度限制的用户名。 */
    }

    data[0] = is_admin;  /* 把管理员标志写入请求数据的第一个字节。 */
    memcpy(data + 1U, name, name_length);  /* 把用户名写入固定宽度字段，余下位置仍为 0。 */
    data[sizeof(data) - 1U] = timeout_s;  /* 方向字段保持 0，将采集超时写入最后一个字节。 */
    result = door_lock_command(FM225_CMD_ENROLL_SINGLE, data, sizeof(data),  /* 发送单次正脸录入命令。 */
                               door_lock_capture_wait(timeout_s, 2000U));  /* 主控在模组采集超时之外多等 2 秒。 */
    if (result != DOOR_LOCK_OK) {  /* 检查通信状态及模组录入结果。 */
        return result;  /* 保留底层错误或重复录入等模组结果码。 */
    }
    if (reply.length != 3U || reply.data[2] != FM225_FACE_FRONT) {  /* 录入应答须包含两个 ID 字节和正脸标志。 */
        return DOOR_LOCK_INVALID_REPLY;  /* 拒绝长度或方向标志不符合格式的应答。 */
    }

    id = door_lock_decode_id(reply.data);  /* 按协议字节顺序取出模组分配的 ID。 */
    if (id == DOOR_LOCK_INVALID_ID) {  /* 检查模组是否返回了无效 ID 0xFFFF。 */
        return DOOR_LOCK_INVALID_REPLY;  /* 有无效 ID 时返回应答错误。 */
    }
    if (user_id != NULL) {  /* 调用方提供了 ID 输出地址才写回。 */
        *user_id = id;  /* 将模组新分配的 ID 交给调用方。 */
    }
    return DOOR_LOCK_OK;  /* 返回本次录入成功。 */
}

/*
 * 函数名：DoorLock_DeleteUser
 * 函数功能：按用户 ID 删除一条已注册人脸记录
 * 函数参数：user_id：待删除的用户 ID
 * 函数返回值：DOOR_LOCK_OK 表示删除成功，否则返回模组或主控错误码
 * */
DoorLock_Result DoorLock_DeleteUser(uint16_t user_id)
{
    const uint8_t data[] = {(uint8_t)(user_id >> 8), (uint8_t)user_id};  /* 将待删除的 ID 编码为高字节在前的两个字节。 */

    if (user_id == DOOR_LOCK_INVALID_ID) {  /* 检查用户 ID 是否为无效值。 */
        return DOOR_LOCK_INVALID_ARGUMENT;  /* 拒绝使用 0xFFFF 删除用户。 */
    }
    return door_lock_command(FM225_CMD_DELETE_USER, data, sizeof(data), DOOR_LOCK_COMMAND_MS);  /* 发送按 ID 删除命令并返回执行结果。 */
}

/*
 * 函数名：DoorLock_DeleteFirstUser
 * 函数功能：查询用户列表，删除模组返回的第一位用户
 * 函数参数：deleted_id：已删除用户 ID 的输出地址，只需删除结果时可传 NULL
 * 函数返回值：返回删除结果。列表为空时返回 DOOR_LOCK_NO_USERS
 * */
DoorLock_Result DoorLock_DeleteFirstUser(uint16_t *deleted_id)
{
    DoorLock_UserList users;  /* 在本次调用内保存模组返回的用户列表。 */
    DoorLock_Result result = DoorLock_GetUsers(&users);  /* 先查询已注册用户及其顺序。 */

    if (result != DOOR_LOCK_OK) {  /* 检查用户列表是否读取成功。 */
        return result;  /* 读取列表失败时直接返回错误码。 */
    }
    if (users.count == 0U) {  /* 确认列表里至少有一位用户。 */
        return DOOR_LOCK_NO_USERS;  /* 空列表没有可删除的用户。 */
    }

    result = DoorLock_DeleteUser(users.ids[0]);  /* 用模组返回的第一个 ID 执行删除。 */
    if (result == DOOR_LOCK_OK && deleted_id != NULL) {  /* 删除确认成功且调用方提供输出地址时才写回。 */
        *deleted_id = users.ids[0];  /* 将实际删除的 ID 交给调用方。 */
    }
    return result;  /* 返回删除操作的执行结果。 */
}

/*
 * 函数名：DoorLock_DeleteAll
 * 函数功能：删除模组中全部已注册人脸记录
 * 函数参数：无
 * 函数返回值：DOOR_LOCK_OK 表示删除成功，否则返回模组或主控错误码
 * */
DoorLock_Result DoorLock_DeleteAll(void)
{
    return door_lock_command(FM225_CMD_DELETE_ALL, NULL, 0U, DOOR_LOCK_COMMAND_MS);  /* 发送无数据区的清空用户库命令。 */
}

/*
 * 函数名：DoorLock_GetUserInfo
 * 函数功能：按用户 ID 查询注册信息
 * 函数参数：user_id：待查询的用户 ID；user：查询结果的输出地址，须提供有效指针
 * 函数返回值：DOOR_LOCK_OK 表示查询成功，否则返回模组或主控错误码
 * */
DoorLock_Result DoorLock_GetUserInfo(uint16_t user_id, DoorLock_UserInfo *user)
{
    const uint8_t data[] = {(uint8_t)(user_id >> 8), (uint8_t)user_id};  /* 将待查用户 ID 编码为高字节在前的两个字节。 */
    DoorLock_Result result;  /* 保存查询命令的执行结果。 */

    if (user == NULL || user_id == DOOR_LOCK_INVALID_ID) {  /* 要求输出地址有效且用户 ID 可用。 */
        return DOOR_LOCK_INVALID_ARGUMENT;  /* 发现无效参数时结束查询。 */
    }

    result = door_lock_command(FM225_CMD_GET_USER_INFO, data, sizeof(data), DOOR_LOCK_COMMAND_MS);  /* 发送按 ID 查询命令。 */
    if (result != DOOR_LOCK_OK) {  /* 检查通信状态及模组查询结果。 */
        return result;  /* 查询失败时返回对应的错误码。 */
    }
    if (reply.length < FM225_USER_INFO_LENGTH || door_lock_decode_id(reply.data) != user_id) {  /* 校验应答长度，并确认应答内的用户 ID 与请求一致。 */
        return DOOR_LOCK_INVALID_REPLY;  /* 拒绝截断或 ID 不匹配的应答。 */
    }

    door_lock_decode_user(user);  /* 将用户信息写入调用方的输出结构。 */
    return DOOR_LOCK_OK;  /* 返回查询成功。 */
}

/*
 * 函数名：DoorLock_GetUsers
 * 函数功能：查询已注册用户列表，保留模组返回的 ID 顺序
 * 函数参数：users：用户列表的输出地址，须提供有效指针。空列表的 count 为 0
 * 函数返回值：DOOR_LOCK_OK 表示查询成功，否则返回模组或主控错误码
 * */
DoorLock_Result DoorLock_GetUsers(DoorLock_UserList *users)
{
    DoorLock_Result result;  /* 保存列表查询命令的执行结果。 */
    uint8_t index;  /* 记录当前要解析的用户在列表中的索引。 */
    uint8_t count;  /* 保存应答里报告的用户数量。 */

    if (users == NULL) {  /* 检查调用方是否提供了列表输出地址。 */
        return DOOR_LOCK_INVALID_ARGUMENT;  /* 缺少输出地址时返回参数错误。 */
    }

    result = door_lock_command(FM225_CMD_GET_USERS, NULL, 0U, DOOR_LOCK_COMMAND_MS);  /* 发送用户列表查询命令，请求数据区为空。 */
    if (result != DOOR_LOCK_OK) {  /* 检查通信状态和模组查询结果。 */
        return result;  /* 查询失败时立即返回错误码。 */
    }
    if (reply.length < 1U) {  /* 列表数据至少要包含一个表示用户数量的字节。 */
        return DOOR_LOCK_INVALID_REPLY;  /* 拒绝缺少数量字段的应答。 */
    }

    count = reply.data[0];  /* 从数据区第一个字节取人数，按实际人数跳过尾部填充。 */
    if (count > DOOR_LOCK_MAX_USERS || reply.length < 1U + 2U * count) {  /* 确认人数和全部 ID 所占长度都在允许范围内。 */
        return DOOR_LOCK_INVALID_REPLY;  /* 拒绝超出容量或缺少 ID 字节的应答。 */
    }
    for (index = 0U; index < count; ++index) {  /* 按模组返回的顺序遍历有效用户。 */
        users->ids[index] = door_lock_decode_id(reply.data + 1U + 2U * index);  /* 跳过人数，按每个 ID 两字节的位置解码。 */
    }
    users->count = count;  /* 所有 ID 解析完毕后写入有效人数。 */
    return DOOR_LOCK_OK;  /* 返回列表查询成功。 */
}

/*
 * 函数名：DoorLock_GetStatus
 * 函数功能：查询 FM225 模组的工作状态
 * 函数参数：state：模组状态的输出地址，0 表示空闲
 * 函数返回值：DOOR_LOCK_OK 表示查询成功，否则返回模组或主控错误码
 * */
DoorLock_Result DoorLock_GetStatus(uint8_t *state)
{
    DoorLock_Result result;  /* 保存状态查询命令的执行结果。 */

    if (state == NULL) {  /* 检查状态输出地址是否有效。 */
        return DOOR_LOCK_INVALID_ARGUMENT;  /* 缺少输出地址时返回参数错误。 */
    }

    result = door_lock_command(FM225_CMD_GET_STATUS, NULL, 0U, DOOR_LOCK_COMMAND_MS);  /* 发送状态查询命令，请求数据区为空。 */
    if (result != DOOR_LOCK_OK) {  /* 检查通信状态和模组查询结果。 */
        return result;  /* 查询失败时直接返回错误码。 */
    }
    if (reply.length < 1U) {  /* 应答数据至少要有一个状态字节。 */
        return DOOR_LOCK_INVALID_REPLY;  /* 缺少状态字节时返回应答错误。 */
    }
    *state = reply.data[0];  /* 写回模组状态，0 表示空闲。 */
    return DOOR_LOCK_OK;  /* 返回状态查询成功。 */
}

/*
 * 函数名：DoorLock_Reset
 * 函数功能：向 FM225 发送复位命令
 * 函数参数：无
 * 函数返回值：DOOR_LOCK_OK 表示命令执行成功，否则返回模组或主控错误码
 * */
DoorLock_Result DoorLock_Reset(void)
{
    return door_lock_command(FM225_CMD_RESET, NULL, 0U, DOOR_LOCK_COMMAND_MS);  /* 发送无数据区的模组复位命令并返回结果。 */
}

/*
 * 函数名：DoorLock_GetVersion
 * 函数功能：查询模组版本，输出以空字符结尾的字符串
 * 函数参数：version：版本字符串的输出缓冲区，须提供有效指针；capacity：缓冲区容量，以字节计，包含结束符
 * 函数返回值：DOOR_LOCK_OK 表示查询成功，容量不足时返回截断的字符串。失败时返回模组或主控错误码
 * */
DoorLock_Result DoorLock_GetVersion(char *version, uint16_t capacity)
{
    DoorLock_Result result;  /* 保存版本查询命令的执行结果。 */
    uint16_t length;  /* 记录要复制的版本字符串长度。 */

    if (version == NULL || capacity == 0U) {  /* 输出地址必须有效，且至少保留一个字节给结束符。 */
        return DOOR_LOCK_INVALID_ARGUMENT;  /* 缓冲区参数无效时结束查询。 */
    }

    result = door_lock_command(FM225_CMD_GET_VERSION, NULL, 0U, DOOR_LOCK_COMMAND_MS);  /* 发送版本查询命令，请求数据区为空。 */
    if (result != DOOR_LOCK_OK) {  /* 检查通信状态和模组查询结果。 */
        return result;  /* 查询失败时返回相应错误码。 */
    }

    length = reply.length < capacity ? reply.length : capacity - 1U;  /* 取原始长度和容量减 1 中较小的值，为结束符保留空间。 */
    memcpy(version, reply.data, length);  /* 将有效长度范围内的版本数据复制给调用方。 */
    version[length] = '\0';  /* 补上字符串结束符。 */
    return DOOR_LOCK_OK;  /* 返回版本查询成功。 */
}
