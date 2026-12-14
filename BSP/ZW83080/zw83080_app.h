#ifndef ZW83080_APP_H
#define ZW83080_APP_H
#include "zw83080.h"

/*
 * 函数名：fingerprint_init
 * 函数功能：初始化指纹流程、串口驱动和 PC13 触摸中断
 * 函数参数：无
 * 函数返回值：无
 * */
void fingerprint_init(void);
/*
 * 函数名：fingerprint_manage
 * 函数功能：提交已授权的指纹录入或删除请求并更新提示
 * 函数参数：deleting：非零删除指纹，零录入指纹
 * 函数返回值：无
 * */
void fingerprint_manage(uint8_t deleting);
/*
 * 函数名：fingerprint_cancel_verify
 * 函数功能：清除待处理的触摸并终止未完成的指纹验证
 * 函数参数：无
 * 函数返回值：无
 * */
void fingerprint_cancel_verify(void);
/*
 * 函数名：fingerprint_managing
 * 函数功能：检查是否正在录入或删除指纹
 * 函数参数：无
 * 函数返回值：正在管理返回 1，否则返回 0
 * */
uint8_t fingerprint_managing(void);
/*
 * 函数名：App_Fingerprint_Service
 * 函数功能：检测触摸与松手，推进指纹流程并限量处理结果事件
 * 函数参数：无
 * 函数返回值：无
 * */
void App_Fingerprint_Service(void);

/*
 * 函数名：zw83080_is_busy
 * 函数功能：查询驱动忙闲状态
 * 函数参数：无
 * 函数返回值：true=有流程在执行或存在在途指令/排队请求（此时发起新流程返回 ERR_BUSY）；false=空闲
 * */
bool zw83080_is_busy(void);

/*
 * 函数名：zw83080_verify_start
 * 函数功能：启动 1:N 验证流程：采图 01H→生成特征 02H→搜索 04H，全程只读。等待按压期间周期采图探测
 * 函数参数：timeout_ms：流程总超时（毫秒）；0=使用默认 10000ms
 * 函数返回值：ZW83080_OK=已启动；ZW83080_ERR_BUSY=已有流程在执行
 * */
int zw83080_verify_start(uint32_t timeout_ms);

/*
 * 函数名：zw83080_enroll_start
 * 函数功能：启动手动注册流程（手册图 4-6）：读索引表确认空位（占用即以 22H 结束，防误覆盖）→5 次按压采图生成特征（07H 质量不足自动提示重按）→合并 05H→存储 06H。过程以 EVT_ENROLL+INTERIM/RECORDED/REJECTED 事件报进度，最终 EVT_ENROLL 报结果
 * 函数参数：page_id：目标指纹号，取值范围 0~库容量-1（本模组实测容量 30）；timeout_ms：流程总超时（毫秒）；0=使用默认 60000ms
 * 函数返回值：ZW83080_OK=已启动；ZW83080_ERR_PARAM=page_id 越界；ZW83080_ERR_BUSY=已有流程在执行
 * */
int zw83080_enroll_start(uint16_t page_id, uint32_t timeout_ms);

/*
 * 函数名：zw83080_enroll_start_auto
 * 函数功能：启动模组自动注册流程（31H，手册 4.3.1，NO_DUP 位=禁止重复注册）：模组内部自行控制多次采集与合并，固件只转发分步应答（中间步骤以 EVT_ENROLL+INTERIM 报进度）。注意模组侧存在约 10 秒注册硬超时
 * 函数参数：page_id：目标指纹号，取值范围 0~库容量-1；timeout_ms：流程总超时（毫秒）；0=使用默认 60000ms
 * 函数返回值：ZW83080_OK=已启动；ZW83080_ERR_PARAM=page_id 越界；ZW83080_ERR_BUSY=已有流程在执行
 * */
int zw83080_enroll_start_auto(uint16_t page_id, uint32_t timeout_ms);

/*
 * 函数名：zw83080_delete
 * 函数功能：删除单个指纹模板（0CH，删除个数固定为 1）。若指令超时，自动进入核对流程：先发 30H 取消再读索引表核实实际是否已删，避免指纹库状态不一致
 * 函数参数：page_id：待删除的指纹号，取值范围 0~库容量-1
 * 函数返回值：ZW83080_OK=已启动；ZW83080_ERR_PARAM=page_id 越界；ZW83080_ERR_BUSY=已有流程在执行
 * */
int zw83080_delete(uint16_t page_id);

/*
 * 函数名：zw83080_clear
 * 函数功能：清空整个指纹库（0DH）。超时同样走核对流程（先取消再核实）。结果经 EVT_CLEAR 上报
 * 函数参数：无
 * 函数返回值：ZW83080_OK=已启动；ZW83080_ERR_BUSY=已有流程在执行
 * */
int zw83080_clear(void);

/*
 * 函数名：zw83080_list
 * 函数功能：一键查询所有已注册指纹：读索引表（1FH，只读指令，超时自动重试）。结果 EVT_LIST：data[0..31] 为位图（第 n 位为 1 表示指纹号 n 已注册），page_id=已注册个数（固件本地统计）
 * 函数参数：timeout_ms：流程总超时（毫秒）；0=使用默认 10000ms
 * 函数返回值：ZW83080_OK=已启动；ZW83080_ERR_BUSY=已有流程在执行
 * */
int zw83080_list(uint32_t timeout_ms);

/*
 * 函数名：zw83080_cancel
 * 函数功能：一键取消：中止当前流程（产生 result=CANCELLED 的收尾事件）、清空请求队列，并向模组发送 30H 取消指令（停止模组侧自动注册/验证）。空闲时调用无副作用
 * 函数参数：无
 * 函数返回值：恒为 ZW83080_OK
 * */
int zw83080_cancel(void);


#endif
