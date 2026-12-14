#include "task.h"

static TaskSeque_t taskHandler;

/*
 * 函数名：task_get_sys_tick
 * 函数功能：获取系统运行时间
 * 函数参数：无
 * 函数返回值：上电后经过的毫秒数
 * */
uint32_t task_get_sys_tick(void)
{
    return HAL_GetTick();
}

/*
 * 函数名：task_register
 * 函数功能：注册周期任务或条件触发任务
 * 函数参数：task_name：任务名称；check_func：运行条件检查函数；exec_func：任务执行函数；cycle_ms：执行周期（毫秒），零表示按条件触发
 * 函数返回值：成功返回任务编号，失败返回 0xFF
 * */
uint8_t task_register(const char *task_name,
                      taskCheckFunc_t check_func,
                      taskExecFunc_t exec_func,
                      uint32_t cycle_ms)
{
    taskCB_t *new_task;

    if (taskHandler.task_count >= MAX_TASK_NUM || exec_func == NULL ||
        (cycle_ms == 0U && check_func == NULL))
    {
        return 0xFFU;
    }

    new_task = &taskHandler.task_list[taskHandler.task_count];
    new_task->task_id = taskHandler.task_count;
    new_task->state = TASK_ENABLE;
    new_task->task_name = task_name;
    new_task->check_func = check_func;
    new_task->exec_func = exec_func;
    new_task->cycle_ms = cycle_ms;
    new_task->last_exec_tick = task_get_sys_tick();
    taskHandler.task_count++;

    return new_task->task_id;
}

/*
 * 函数名：task_set_state
 * 函数功能：设置指定任务的启用状态
 * 函数参数：task_id：任务编号；state：目标状态
 * 函数返回值：无
 * */
void task_set_state(uint8_t task_id, taskState_t state)
{
    if (task_id < taskHandler.task_count)
    {
        taskHandler.task_list[task_id].state = state;
    }
}

/*
 * 函数名：poll_scheduler_run
 * 函数功能：遍历任务列表，执行已到期或满足触发条件的任务
 * 函数参数：无
 * 函数返回值：无
 * */
void poll_scheduler_run(void)
{
    uint8_t i;
    uint32_t current_tick;
    taskCB_t *current_task;

    current_tick = task_get_sys_tick();
    for (i = 0U; i < taskHandler.task_count; i++)
    {
        current_task = &taskHandler.task_list[i];
        if (current_task->state != TASK_ENABLE)
        {
            continue;
        }

        if (current_task->cycle_ms != 0U)
        {
            if ((uint32_t)(current_tick - current_task->last_exec_tick) < current_task->cycle_ms)
            {
                continue;
            }
            current_task->last_exec_tick = current_tick;
        }
        else if (current_task->check_func() != TASK_TRUE)
        {
            continue;
        }

        current_task->exec_func();
    }
}
