#ifndef __TASK_H__
#define __TASK_H__

#include "main.h"

#define MAX_TASK_NUM 10U

typedef enum
{
    TASK_DISABLE = 0,
    TASK_ENABLE
} taskState_t;

typedef enum
{
    TASK_FALSE = 0,
    TASK_TRUE
} taskRunState_t;

typedef taskRunState_t (*taskCheckFunc_t)(void);
typedef void (*taskExecFunc_t)(void);

typedef struct
{
    uint8_t task_id;
    taskState_t state;
    const char *task_name;
    taskCheckFunc_t check_func;
    taskExecFunc_t exec_func;
    uint32_t cycle_ms;
    uint32_t last_exec_tick;
} taskCB_t;

typedef struct
{
    taskCB_t task_list[MAX_TASK_NUM];
    uint8_t task_count;
} TaskSeque_t;

/*
 * 函数名：task_get_sys_tick
 * 函数功能：获取系统运行时间
 * 函数参数：无
 * 函数返回值：上电后经过的毫秒数
 * */
uint32_t task_get_sys_tick(void);
/*
 * 函数名：task_register
 * 函数功能：注册周期任务或条件触发任务
 * 函数参数：task_name：任务名称；check_func：运行条件检查函数；exec_func：任务执行函数；cycle_ms：执行周期（毫秒），零表示按条件触发
 * 函数返回值：成功返回任务编号，失败返回 0xFF
 * */
uint8_t task_register(const char *task_name,
                      taskCheckFunc_t check_func,
                      taskExecFunc_t exec_func,
                      uint32_t cycle_ms);
/*
 * 函数名：task_set_state
 * 函数功能：设置指定任务的启用状态
 * 函数参数：task_id：任务编号；state：目标状态
 * 函数返回值：无
 * */
void task_set_state(uint8_t task_id, taskState_t state);
/*
 * 函数名：poll_scheduler_run
 * 函数功能：遍历任务列表，执行已到期或满足触发条件的任务
 * 函数参数：无
 * 函数返回值：无
 * */
void poll_scheduler_run(void);

#endif
