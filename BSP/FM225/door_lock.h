#ifndef DOOR_LOCK_H  /* 头文件保护，避免同一翻译单元重复声明。 */
#define DOOR_LOCK_H

#include <stdint.h>  /* 提供固定宽度的整数类型。 */

#define DOOR_LOCK_USER_NAME_SIZE  32U  /* 协议中用户名字段最多占用 32 字节。 */
#define DOOR_LOCK_MAX_USERS       100U  /* 用户列表可存放的最大 ID 数量。 */
#define DOOR_LOCK_INVALID_ID      0xFFFFU  /* 模组未分配用户时使用的无效 ID。 */

typedef int16_t DoorLock_Result;

typedef enum {
    FACE_IDLE, FACE_VERIFY, FACE_ENROLL, FACE_DELETE_FIRST, FACE_STATUS
} FaceAction;
/*
 * 函数名：DoorLock_Start
 * 函数功能：异步启动状态查询、人脸验证、录入或删除首个用户的操作
 * 函数参数：action：人脸操作类型
 * 函数返回值：启动成功返回 DOOR_LOCK_PENDING，启动等待期返回 DOOR_LOCK_NOT_READY，失败返回错误码
 * */
DoorLock_Result DoorLock_Start(FaceAction action);
/*
 * 函数名：DoorLock_Poll
 * 函数功能：处理人脸应答，删除操作在查询用户列表后继续下发删除命令
 * 函数参数：无
 * 函数返回值：未完成返回 DOOR_LOCK_PENDING，成功返回 DOOR_LOCK_OK，否则返回错误码
 * */
DoorLock_Result DoorLock_Poll(void);

enum {  /* 门锁应用层的结果码。 */
    DOOR_LOCK_OK                    =  0, /* 操作成功。 */
    DOOR_LOCK_INVALID_ARGUMENT      = -1, /* 参数无效。 */
    DOOR_LOCK_COMM_ERROR            = -2, /* 串口或协议帧错误。 */
    DOOR_LOCK_REPLY_TIMEOUT         = -3, /* 主控等待模组应答超时。 */
    DOOR_LOCK_INVALID_REPLY         = -4, /* 应答业务数据缺失或无效。 */
    DOOR_LOCK_NO_USERS              = -5, /* 用户列表为空。 */
    DOOR_LOCK_PENDING               = -6,
    DOOR_LOCK_NOT_READY             = -7,
    DOOR_LOCK_MODULE_BUSY           = -8, /* 状态查询成功，但模组尚未空闲。 */
    DOOR_LOCK_USER_NOT_FOUND        =  8, /* 模组未识别到已注册用户，或查无此用户。 */
    DOOR_LOCK_FACE_ALREADY_ENROLLED = 10, /* 人脸已录入。 */
    DOOR_LOCK_CAPTURE_TIMEOUT       = 13  /* 模组采集超时。 */
};

typedef struct {  /* 识别和查询成功时返回的用户信息。 */
    uint16_t id;                                /* 模组分配的用户 ID。 */
    char name[DOOR_LOCK_USER_NAME_SIZE + 1U];    /* 用户名，以 '\0' 结尾。 */
    uint8_t is_admin;                           /* 0 为普通用户，1 为管理员。 */
} DoorLock_UserInfo;

typedef struct {  /* 保存模组返回的用户数量和 ID 顺序。 */
    uint8_t count;                              /* 已注册用户数。 */
    uint16_t ids[DOOR_LOCK_MAX_USERS];           /* 模组返回的用户 ID 顺序。 */
} DoorLock_UserList;

/*
 * 函数名：DoorLock_Init
 * 函数功能：初始化 UART4 并记录模组启动时间，不阻塞等待
 * 函数参数：无
 * 函数返回值：成功返回 DOOR_LOCK_OK，否则返回通信错误码
 * */
DoorLock_Result DoorLock_Init(void);

/*
 * 函数名：DoorLock_Verify
 * 函数功能：执行一次人脸识别
 * 函数参数：timeout_s：模组采集超时秒数，0 使用默认的 10 秒；user：匹配用户信息的输出地址，只需识别结果时可传 NULL
 * 函数返回值：DOOR_LOCK_OK 表示匹配成功，否则返回模组或主控错误码
 * */
DoorLock_Result DoorLock_Verify(uint8_t timeout_s, DoorLock_UserInfo *user);

/*
 * 函数名：DoorLock_Enroll
 * 函数功能：执行一次正脸录入
 * 函数参数：name：以空字符结尾的用户名，最多 32 字节；is_admin：0 表示普通用户，1 表示管理员；timeout_s：模组采集超时秒数，0 使用默认的 10 秒；user_id：新用户 ID 的输出地址，只需录入结果时可传 NULL
 * 函数返回值：DOOR_LOCK_OK 表示录入成功，否则返回模组或主控错误码
 * */
DoorLock_Result DoorLock_Enroll(const char *name, uint8_t is_admin,
                                uint8_t timeout_s, uint16_t *user_id);

/*
 * 函数名：DoorLock_DeleteUser
 * 函数功能：按用户 ID 删除一条已注册人脸记录
 * 函数参数：user_id：待删除的用户 ID
 * 函数返回值：DOOR_LOCK_OK 表示删除成功，否则返回模组或主控错误码
 * */
DoorLock_Result DoorLock_DeleteUser(uint16_t user_id);

/*
 * 函数名：DoorLock_DeleteFirstUser
 * 函数功能：查询用户列表，删除模组返回的第一位用户
 * 函数参数：deleted_id：已删除用户 ID 的输出地址，只需删除结果时可传 NULL
 * 函数返回值：返回删除结果。列表为空时返回 DOOR_LOCK_NO_USERS
 * */
DoorLock_Result DoorLock_DeleteFirstUser(uint16_t *deleted_id);

/*
 * 函数名：DoorLock_DeleteAll
 * 函数功能：删除模组中全部已注册人脸记录
 * 函数参数：无
 * 函数返回值：DOOR_LOCK_OK 表示删除成功，否则返回模组或主控错误码
 * */
DoorLock_Result DoorLock_DeleteAll(void);

/*
 * 函数名：DoorLock_GetUserInfo
 * 函数功能：按用户 ID 查询注册信息
 * 函数参数：user_id：待查询的用户 ID；user：查询结果的输出地址，须提供有效指针
 * 函数返回值：DOOR_LOCK_OK 表示查询成功，否则返回模组或主控错误码
 * */
DoorLock_Result DoorLock_GetUserInfo(uint16_t user_id, DoorLock_UserInfo *user);

/*
 * 函数名：DoorLock_GetUsers
 * 函数功能：查询已注册用户列表，保留模组返回的 ID 顺序
 * 函数参数：users：用户列表的输出地址，须提供有效指针。空列表的 count 为 0
 * 函数返回值：DOOR_LOCK_OK 表示查询成功，否则返回模组或主控错误码
 * */
DoorLock_Result DoorLock_GetUsers(DoorLock_UserList *users);

/*
 * 函数名：DoorLock_GetStatus
 * 函数功能：查询 FM225 模组的工作状态
 * 函数参数：state：模组状态的输出地址，0 表示空闲
 * 函数返回值：DOOR_LOCK_OK 表示查询成功，否则返回模组或主控错误码
 * */
DoorLock_Result DoorLock_GetStatus(uint8_t *state);

/*
 * 函数名：DoorLock_Reset
 * 函数功能：向 FM225 发送复位命令
 * 函数参数：无
 * 函数返回值：DOOR_LOCK_OK 表示命令执行成功，否则返回模组或主控错误码
 * */
DoorLock_Result DoorLock_Reset(void);

/*
 * 函数名：DoorLock_GetVersion
 * 函数功能：查询模组版本，输出以空字符结尾的字符串
 * 函数参数：version：版本字符串的输出缓冲区，须提供有效指针；capacity：缓冲区容量，以字节计，包含结束符
 * 函数返回值：DOOR_LOCK_OK 表示查询成功，容量不足时返回截断的字符串。失败时返回模组或主控错误码
 * */
DoorLock_Result DoorLock_GetVersion(char *version, uint16_t capacity);

#endif  /* 结束头文件保护。 */
