#include "zw83080_app.h"
#include "task/task_exec.h"
#include "LCD/lcd_control.h"
#include "Tianwen/tianwen.h"
#include "Tm1650/keypad_app.h"
#include "main.h"
#include <string.h>

typedef enum
{
    ZW83080_FLOW_VERIFY = 0,   /* 验证：获取图像 -> 生成特征 -> 搜索指纹库 */
    ZW83080_FLOW_ENROLL,       /* 注册：注册用获取图像 -> 生成特征（多次）-> 合并特征 -> 储存模板 */
    ZW83080_FLOW_AUTO_ENROLL,  /* 自动注册 31H */
    ZW83080_FLOW_DELETE,       /* 删除一个模板 0CH */
    ZW83080_FLOW_CLEAR,        /* 清空指纹库 0DH */
    ZW83080_FLOW_ENUM          /* 一键查询：读索引表 1FH */
} zw83080_flow_kind_t;


/* ============================================================================
 * ZW83080 流程层（每一步都按《指纹模组产品用户手册 V1.5.1》）
 *
 * 验证     手册 4.2.2 图 4-7：验证用获取图像(01H) -> 生成特征(02H，BufferID = 1)
 *                          -> 搜索指纹(04H，BufferID = 1)
 * 注册     手册 4.2.1 图 4-6：注册用获取图像(29H) -> 生成特征(02H，BufferID = 第几次按压)，
 *                          一共 ZW83080_ENROLL_TIMES 次 -> 合并特征(05H) -> 储存模板(06H)
 * 自动注册 手册 4.3.1 图 4-11：自动注册模板(31H)，采图、生成特征、合并、存储都由模组完成
 * 删除     手册 3.3.1.10：删除模板(0CH)
 * 清空     手册 3.3.1.11：清空指纹库(0DH)
 *
 * 图像信息 手册 3.5.8：生成特征失败后，用获取图像基本信息(3DH) 读取图像面积和图像质量，
 *          随“本次按压无效”一起上报。模组不应答这条指令时，之后不再查询。
 *
 * 规则：
 *   1. 没有收到“搜索到”的应答，不上报匹配成功
 *   2. 改写指纹库的指令超时后结果未知：先发取消(30H)，再读索引表(1FH) 确认实际状态
 *   3. 两次按压之间要求手指离开（做法同手册 3.3.2.2 自动注册参数 bit5 = 0）：
 *      连续两次收到“无手指”应答才认为手指已经离开，然后才提示下一次按压
 *
 * 灯光效果、低功耗在后续阶段加入，这里不涉及。
 * ========================================================================== */

#define ZW83080_FINGER_POLL_MS         100U      /* 没有手指时，两次获取图像之间的间隔 */
#define ZW83080_FLOW_TIMEOUT_DEFAULT   10000U    /* 调用方的超时参数为 0 时使用的流程超时 */
#define ZW83080_ENROLL_TIMEOUT_DEFAULT  60000U    /* 注册流程超时参数为 0 时使用的超时 */
#define ZW83080_SEARCH_TIMEOUT_MS      1500U     /* 搜索指纹的应答超时（规格书：比对速度 < 0.8s） */
#define ZW83080_INFO_TIMEOUT_MS        300U      /* 读取图像信息(3DH)的应答超时 */
#define ZW83080_LIBRARY_SIZE_DEFAULT   50U       /* 读不到模组参数时，按规格书容量搜索 */
#define ZW83080_ENROLL_FLAG_NO_DUP     0x0010U   /* 自动注册参数 bit4 = 1：不允许同一指纹重复注册，其余位保持默认 */
#define ZW83080_INDEX_BYTES            32U       /* 索引表一页 32 字节，对应指纹号 0~255 */
#define ZW83080_LEAVE_POLLS            2U        /* 连续这么多次“无手指”才算手指已经离开 */

enum
{
    FLOW_ST_IDLE = 0,
    FLOW_ST_VERIFY_PARA,    /* 读指纹库容量（只需要一次） */
    FLOW_ST_VERIFY_IMAGE,   /* 验证用获取图像 01H：等待手指 */
    FLOW_ST_VERIFY_CHAR,    /* 生成特征 02H，BufferID = 1 */
    FLOW_ST_VERIFY_SEARCH,  /* 搜索指纹 04H */
    FLOW_ST_VERIFY_INFO,    /* 生成特征失败：读取图像信息 3DH */
    FLOW_ST_ENROLL_CHECK,   /* 注册前读索引表：目标指纹号必须是空的 */
    FLOW_ST_ENROLL_IMAGE,   /* 注册用获取图像 29H：等待手指，或等待手指离开 */
    FLOW_ST_ENROLL_CHAR,    /* 生成特征 02H，BufferID = 第几次按压 */
    FLOW_ST_ENROLL_INFO,    /* 生成特征失败：读取图像信息 3DH */
    FLOW_ST_ENROLL_MERGE,   /* 合并特征 05H */
    FLOW_ST_ENROLL_STORE,   /* 储存模板 06H */
    FLOW_ST_AUTO_ENROLL,    /* 自动注册 31H */
    FLOW_ST_DELETE_RUN,
    FLOW_ST_CLEAR_RUN,
    FLOW_ST_ENUM_INDEX,     /* 一键查询：读索引表 1FH，一次取回全部指纹号 */
    FLOW_ST_FIX_CANCEL,     /* 超时核对：取消模组正在进行的操作 */
    FLOW_ST_FIX_INDEX       /* 超时核对：读索引表 */
};

static struct
{
    uint8_t  state;
    uint8_t  kind;          /* zw83080_flow_kind_t */
    bool     await;         /* 正在等待当前步骤的应答 */
    bool     paused;        /* 时间戳回绕时，零也是有效的恢复时刻。 */
    uint8_t  result;        /* 进入核对阶段时的结果码 */
    uint16_t page_id;
    uint32_t deadline_ms;   /* 流程超时时刻 */
    uint32_t resume_ms;     /* 到这个时刻再发下一条指令 */
    uint8_t  last_code;      /* 流程中模组返回的最后一个非 00 确认码，0 = 没有出错 */
    uint16_t img_ok;        /* 验证过程中成功采到指纹图像的次数 */
    uint8_t  bad_code;      /* 自动注册：已经上报过的“按压无效”原因，0 = 还没有上报 */
    uint8_t  press;         /* 注册：已经录入的按压次数 */
    uint8_t  wait_leave;    /* 注册：正在等手指离开，离开后才开始下一次按压 */
    uint8_t  no_finger;    /* 注册：连续收到“无手指”应答的次数 */
    uint8_t  area;          /* 最近一次读到的图像面积（百分比），ZW83080_INFO_NONE = 没有读到 */
    uint8_t  quality;       /* 最近一次读到的图像质量 */
    uint8_t  bitmap[ZW83080_INDEX_BYTES];   /* 一键查询：索引表位图副本 */
} s_flow;

static uint16_t s_library_size;    /* 指纹库容量，0 = 还没有读到 */
static bool     s_info_ok;         /* 模组是否应答读取图像信息(3DH) */

/*
 * 函数名：step
 * 函数功能：根据指纹流程当前状态构造并提交对应的指令
 * 函数参数：无
 * 函数返回值：无
 * */
static void step(void);

/*
 * 函数名：get_be16
 * 函数功能：大端 16 位读取，用于解析模组多字节字段（模板个数、索引表项等）
 * 函数参数：p：两字节缓冲区首地址（高字节在前）
 * 函数返回值：解析出的数值
 * */
static uint16_t get_be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}


/*
 * 函数名：finish
 * 函数功能：结束当前流程并投递最终事件：按流程种类映射事件类型（验证→EVT_VERIFY、注册/自动注册→EVT_ENROLL、删除→EVT_DELETE、清空→EVT_CLEAR、查询→EVT_LIST），验证事件附带 5 字节诊断数据、查询事件附带索引位图；流程状态回到 IDLE
 * 函数参数：result：结果码：0x00 成功；22H 指纹号已占用；8xH 系列固件错误码；page_id：指纹号（注册/删除为目标号，验证为匹配号，查询为已注册个数）；score：验证匹配得分（验证流程用，其余填 0）
 * 函数返回值：无
 * */
static void finish(uint8_t result, uint16_t page_id, uint16_t score)
{
    static const uint8_t kind_event[] =
    {
        ZW83080_EVT_VERIFY, ZW83080_EVT_ENROLL, ZW83080_EVT_ENROLL, ZW83080_EVT_DELETE,
        ZW83080_EVT_CLEAR, ZW83080_EVT_LIST
    };
    zw83080_event_t ev;

    memset(&ev, 0, sizeof(ev));
    ev.type    = kind_event[s_flow.kind];
    ev.result  = result;
    ev.page_id = page_id;
    ev.score   = score;
    if (s_flow.kind == ZW83080_FLOW_ENUM)
    {
        ev.data_len = ZW83080_INDEX_BYTES;     /* 位图整段放进事件：第 n 位为 1 = 指纹号 n 已注册 */
        memcpy(ev.data, s_flow.bitmap, ZW83080_INDEX_BYTES);
        ev.page_id = page_id;                  /* page_id 携带已注册个数（本地统计） */
    }
    else if (s_flow.kind == ZW83080_FLOW_VERIFY)
    {
        ev.data_len = 5U;                      /* 验证事件附带诊断信息，见 zw83080.h */
        ev.data[0]  = s_flow.last_code;
        ev.data[1]  = (uint8_t)(s_flow.img_ok >> 8);
        ev.data[2]  = (uint8_t)(s_flow.img_ok);
        ev.data[3]  = s_flow.area;
        ev.data[4]  = s_flow.quality;
    }
    s_flow.state = FLOW_ST_IDLE;
    zw83080_event_push(&ev);
}


/*
 * 函数名：send_step
 * 函数功能：向事务层提交当前步骤的指纹指令
 * 函数参数：req：步骤请求（cmd/params/param_len 已填好）
 * 函数返回值：提交成功返回 true，队列已满返回 false 并结束流程
 * */
static bool send_step(zw83080_request_t *req)
{
    bool ok;
    /* 端口忙时，提交调用内部就可能同步投递发送失败事件。 */
    s_flow.await = true;
    ok = zw83080_request_submit(req);
    if (!ok)
    {
        s_flow.await = false;
        finish(ZW83080_RESULT_BUSY, s_flow.page_id, 0U);
    }
    return ok;
}


/*
 * 函数名：step
 * 函数功能：根据指纹流程当前状态构造并提交对应的指令
 * 函数参数：无
 * 函数返回值：无
 * */
static void step(void)
{
    zw83080_request_t req;
    uint16_t size = (s_library_size != 0U) ? s_library_size : (uint16_t)ZW83080_LIBRARY_SIZE_DEFAULT;
    uint32_t remaining;

    memset(&req, 0, sizeof(req));
    req.sink   = ZW83080_SINK_FLOW;
    req.retries = (uint8_t)ZW83080_RETRY_MAX;      /* 只读指令超时后可以重发 */

    switch (s_flow.state)
    {
    case FLOW_ST_VERIFY_PARA:
        if (s_library_size != 0U)
        {
            s_flow.state = FLOW_ST_VERIFY_IMAGE;
            step();
            return;
        }
        req.cmd = ZW83080_CMD_READ_SYS_PARA;
        break;

    case FLOW_ST_VERIFY_IMAGE:
        req.cmd = ZW83080_CMD_GET_IMAGE;           /* 手册表 3-5 */
        break;

    case FLOW_ST_VERIFY_CHAR:
    case FLOW_ST_ENROLL_CHAR:
        /* 手册表 3-7。验证：BufferID = 1（手册 4.2.2）；
         * 注册：BufferID = 第几次按压（手册 3.3.1.2、图 4-6） */
        req.cmd = ZW83080_CMD_GEN_CHAR;
        req.params[0] = (s_flow.state == FLOW_ST_VERIFY_CHAR) ? 1U : (uint8_t)(s_flow.press + 1U);
        req.param_len = 1U;
        break;

    case FLOW_ST_VERIFY_SEARCH:
        req.cmd = ZW83080_CMD_SEARCH;              /* 手册表 3-11 */
        req.params[0] = 1U;                       /* BufferID */
        req.params[1] = 0U;                       /* 起始页 0 */
        req.params[2] = 0U;
        req.params[3] = (uint8_t)(size >> 8);     /* 搜索页数 = 指纹库容量 */
        req.params[4] = (uint8_t)(size);
        req.param_len = 5U;
        req.timeout_ms = (uint16_t)ZW83080_SEARCH_TIMEOUT_MS;
        break;

    case FLOW_ST_VERIFY_INFO:
    case FLOW_ST_ENROLL_INFO:
        req.cmd = ZW83080_CMD_GET_IMAGE_INFO;      /* 手册 3.5.8：图像面积、图像质量 */
        req.timeout_ms = (uint16_t)ZW83080_INFO_TIMEOUT_MS;
        break;

    case FLOW_ST_ENROLL_CHECK:
        /* 手册 3.3.1.16 读索引表：某一位为 1 表示该指纹号已有模板。
         * 自动注册的合法性检测遇到这种情况时回答 22H（指纹模板非空），这里先查一次，
         * 免得按满次数后储存模板时才失败 */
        req.cmd = ZW83080_CMD_READ_INDEX;
        req.params[0] = 0U;                       /* 页码 0：指纹号 0~255 */
        req.param_len = 1U;
        break;

    case FLOW_ST_ENROLL_IMAGE:
        req.cmd = ZW83080_CMD_GET_ENROLL_IMAGE;    /* 手册表 3-44：注册用获取图像 */
        break;

    case FLOW_ST_ENROLL_MERGE:
        req.cmd = ZW83080_CMD_REG_MODEL;           /* 手册表 3-13 */
        break;

    case FLOW_ST_ENROLL_STORE:
        req.cmd = ZW83080_CMD_STORE_CHAR;          /* 手册表 3-15 */
        req.params[0] = 1U;                       /* BufferID，手册 3.3.1.6：默认为 1 */
        req.params[1] = (uint8_t)(s_flow.page_id >> 8);
        req.params[2] = (uint8_t)(s_flow.page_id);
        req.param_len = 3U;
        req.retries = 0U;                         /* 改写指纹库的指令不自动重发 */
        break;

    case FLOW_ST_AUTO_ENROLL:
        req.cmd = ZW83080_CMD_AUTO_ENROLL;         /* 手册表 3-50 */
        req.params[0] = (uint8_t)(s_flow.page_id >> 8);
        req.params[1] = (uint8_t)(s_flow.page_id);
        req.params[2] = (uint8_t)ZW83080_ENROLL_TIMES;   /* 一共按压这么多次 */
        req.params[3] = (uint8_t)(ZW83080_ENROLL_FLAG_NO_DUP >> 8);
        req.params[4] = (uint8_t)(ZW83080_ENROLL_FLAG_NO_DUP);
        req.param_len = 5U;
        req.retries = 0U;                         /* 改写指纹库的指令不自动重发 */
        /* 自动注册会长时间等待手指，应答超时取“流程剩余时间 + 余量”，由流程超时先触发 */
        remaining = s_flow.deadline_ms - HAL_GetTick();
        req.timeout_ms = (remaining > 0xFCFFU) ? 0xFFFFU : (uint16_t)(remaining + 300U);
        break;

    case FLOW_ST_DELETE_RUN:
        req.cmd = ZW83080_CMD_DELETE;
        req.params[0] = (uint8_t)(s_flow.page_id >> 8);
        req.params[1] = (uint8_t)(s_flow.page_id);
        req.params[2] = 0U;                       /* 删除个数 1 */
        req.params[3] = 1U;
        req.param_len = 4U;
        req.retries = 0U;                         /* 改写指纹库的指令不自动重发 */
        break;

    case FLOW_ST_CLEAR_RUN:
        req.cmd = ZW83080_CMD_EMPTY;
        req.retries = 0U;                         /* 改写指纹库的指令不自动重发 */
        break;

    case FLOW_ST_ENUM_INDEX:
        req.cmd = ZW83080_CMD_READ_INDEX;          /* 手册 3.3.1.16：一页位图含指纹号 0~255 */
        req.params[0] = 0U;
        req.param_len = 1U;
        break;

    case FLOW_ST_FIX_CANCEL:
        req.cmd = ZW83080_CMD_CANCEL;
        break;

    case FLOW_ST_FIX_INDEX:
        req.cmd = ZW83080_CMD_READ_INDEX;
        req.params[0] = 0U;                       /* 页码 0：指纹号 0~255 */
        req.param_len = 1U;
        break;

    default:
        return;
    }

    (void)send_step(&req);
}

/*
 * 函数名：pause
 * 函数功能：流程内定时暂停：记录恢复时刻并让出事务层，到期由 zw83080_flow_poll 自动恢复当前步骤（用于验证采图 100ms 节奏、注册按压间隔等）
 * 函数参数：ms：暂停时长（毫秒），必须大于 0
 * 函数返回值：无
 * */
static void pause(uint32_t ms)
{
    s_flow.await = false;
    s_flow.paused = true;
    s_flow.resume_ms = HAL_GetTick() + ms;
}


/*
 * 函数名：rearm
 * 函数功能：立即重发当前步骤指令，用于采图轮询等需要连续探测的场景
 * 函数参数：无
 * 函数返回值：无
 * */
static void rearm(void)
{
    pause(1U);
}

/*
 * 函数名：cache_para
 * 函数功能：从有效的系统参数应答中缓存指纹库容量
 * 函数参数：ev：读参数应答事件（data 含 16 字节参数）
 * 函数返回值：无
 * */
static void cache_para(const zw83080_event_t *ev)
{
    uint16_t library_size;

    if ((ev->type != ZW83080_EVT_ACK) || (ev->result != 0x00U) || (ev->data_len < 6U))
    {
        return;
    }
    library_size = get_be16(&ev->data[4]);        /* 偏移 4：指纹库大小 */
    if (library_size != 0U)
    {
        s_library_size = library_size;
    }
}

/*
 * 函数名：cache_info
 * 函数功能：缓存图像信息（3DH）应答：接触面积与图像质量百分比（随质量拒绝事件上报，辅助定位采图问题）
 * 函数参数：ev：图像信息应答事件
 * 函数返回值：无
 * */
static void cache_info(const zw83080_event_t *ev)
{
    if ((ev->type != ZW83080_EVT_ACK) || (ev->data_len < 2U))
    {
        return;
    }
    s_flow.area    = ev->data[0];
    s_flow.quality = ev->data[1];
}


/*
 * 函数名：start_reconcile
 * 函数功能：写操作超时核对流程：中止在途指令→发 30H 取消→读索引表核实写入是否实际生效→按核实结果重新收尾，避免指纹库状态与主机认知不一致
 * 函数参数：result：原始失败结果码（核对后若写入实际生效则以 00H 收尾）
 * 函数返回值：无
 * */
static void start_reconcile(uint8_t result)
{
    s_flow.result = result;
    s_flow.state  = FLOW_ST_FIX_CANCEL;
    step();
}


/*
 * 函数名：index_is_set
 * 函数功能：判断索引表位图事件中指定指纹号对应位是否为 1（已注册）
 * 函数参数：ev：携带 32 字节位图的事件；page_id：指纹号，取值范围 0~255
 * 函数返回值：true=该号已注册；false=空位
 * */
static bool index_is_set(const zw83080_event_t *ev, uint16_t page_id)
{
    return ((ev->data[page_id >> 3] >> (page_id & 7U)) & 1U) != 0U;
}


/*
 * 函数名：on_index
 * 函数功能：核对流程的索引表应答处理：删除/清空前已占用且超时后仍占用→以原始结果码收尾；目标位已释放→以 00H（实际删除成功）收尾
 * 函数参数：ev：索引表应答事件
 * 函数返回值：无
 * */
static void on_index(const zw83080_event_t *ev)
{
    uint16_t page = s_flow.page_id;
    uint8_t  i;
    bool     any = false;

    if ((ev->type != ZW83080_EVT_ACK) || (ev->result != 0x00U) || (ev->data_len < ZW83080_INDEX_BYTES))
    {
        finish(ZW83080_RESULT_UNKNOWN, page, 0U);
        return;
    }
    if ((s_flow.kind != ZW83080_FLOW_CLEAR) && (page >= (uint16_t)(8U * ZW83080_INDEX_BYTES)))
    {
        finish(ZW83080_RESULT_UNKNOWN, page, 0U);   /* 索引表第 0 页只覆盖指纹号 0~255 */
        return;
    }

    switch (s_flow.kind)
    {
    case ZW83080_FLOW_ENROLL:
    case ZW83080_FLOW_AUTO_ENROLL:
        /* 位已置 1：模板已写入，按成功处理；否则维持原来的结果码 */
        finish(index_is_set(ev, page) ? 0x00U : s_flow.result, page, 0U);
        break;

    case ZW83080_FLOW_DELETE:
        /* 位仍为 1：删除没有生效，结果未知 */
        finish(index_is_set(ev, page) ? ZW83080_RESULT_UNKNOWN : 0x00U, page, 0U);
        break;

    default:
        for (i = 0U; i < ZW83080_INDEX_BYTES; i++)
        {
            if (ev->data[i] != 0U)
            {
                any = true;
            }
        }
        finish(any ? ZW83080_RESULT_UNKNOWN : 0x00U, 0U, 0U);
        break;
    }
}


/*
 * 函数名：deadline_reached
 * 函数功能：流程总截止时间处理：先中止在途指令并清队列；验证流程按是否采到过图区分 无手指(RESULT_NO_FINGER)/超时(RESULT_TIMEOUT) 收尾；手动注册未到最后存储步→RESULT_PRESS_TIMEOUT；自动注册/删除/清空→进入核对流程
 * 函数参数：无
 * 函数返回值：无
 * */
static void deadline_reached(void)
{
    uint8_t result = (s_flow.last_code != 0U) ? s_flow.last_code : ZW83080_RESULT_TIMEOUT;

    /* 先清掉 await，下面中止指令时产生的中止事件就不会再推进流程 */
    s_flow.await = false;
    zw83080_request_abort(ZW83080_RESULT_TIMEOUT);

    if (s_flow.kind == ZW83080_FLOW_VERIFY)
    {
        /* 验证的每一步都是普通指令，模组里没有遗留操作。
         * 模组一直在应答时，按真实原因上报：没有采到图像 = 没有检测到手指，
         * 否则就是采到了图像但生成特征一直失败 */
        if (s_flow.img_ok == 0U)
        {
            finish(ZW83080_RESULT_NO_FINGER, 0U, 0U);
        }
        else
        {
            finish(result, 0U, 0U);
        }
    }
    else if ((s_flow.kind == ZW83080_FLOW_ENROLL) && (s_flow.state != FLOW_ST_ENROLL_STORE))
    {
        /* 通用指令注册在储存模板之前的每一步都是普通指令，模组里没有遗留操作。
         * 有过按压无效时按那个确认码上报，否则就是没能在超时前按满次数 */
        finish((s_flow.last_code != 0U) ? s_flow.last_code : ZW83080_RESULT_PRESS_TIMEOUT,
               s_flow.page_id, 0U);
    }
    else
    {
        /* 自动注册时模组反复回答“生成特征失败(07 02 n)”，这个确认码就是超时原因 */
        start_reconcile(result);
    }
}

/* ---------------------------- 注册进度事件 ---------------------------- */


/*
 * 函数名：enroll_prompt
 * 函数功能：发注册按压提示进度事件（EVT_ENROLL+INTERIM），由调试层转成中文按压提示
 * 函数参数：recorded：已录入按压次数（0=提示第一次按压）
 * 函数返回值：无
 * */
static void enroll_prompt(uint8_t recorded)
{
    zw83080_event_t ev;

    memset(&ev, 0, sizeof(ev));
    ev.type     = ZW83080_EVT_ENROLL;
    ev.flags    = ZW83080_EVT_FLAG_INTERIM;
    ev.page_id  = s_flow.page_id;
    ev.score    = recorded;                      /* 已经录入的按压次数 */
    ev.data_len = 1U;
    ev.data[0]  = (uint8_t)ZW83080_ENROLL_TIMES;
    zw83080_event_push(&ev);
}


/*
 * 函数名：enroll_recorded
 * 函数功能：单次按压录入成功（生成特征 00H）：累计已录次数并发 RECORDED 进度事件（携带总按压次数 ZW83080_ENROLL_TIMES）
 * 函数参数：无
 * 函数返回值：无
 * */
static void enroll_recorded(void)
{
    zw83080_event_t ev;

    memset(&ev, 0, sizeof(ev));
    ev.type     = ZW83080_EVT_ENROLL;
    ev.flags    = ZW83080_EVT_FLAG_INTERIM | ZW83080_EVT_FLAG_RECORDED;
    ev.page_id  = s_flow.page_id;
    ev.score    = s_flow.press;
    ev.data_len = 1U;
    ev.data[0]  = (uint8_t)ZW83080_ENROLL_TIMES;
    zw83080_event_push(&ev);
}


/*
 * 函数名：enroll_rejected
 * 函数功能：采图质量不足处理（生成特征返回 07H 等）：查询 3DH 图像信息（面积/质量百分比）后发 REJECTED 进度事件，随后等手指离开重按
 * 函数参数：code：模组拒绝原因码；recorded：已录入按压次数
 * 函数返回值：无
 * */
static void enroll_rejected(uint8_t code, uint8_t recorded)
{
    zw83080_event_t ev;

    memset(&ev, 0, sizeof(ev));
    ev.type     = ZW83080_EVT_ENROLL;
    ev.flags    = ZW83080_EVT_FLAG_INTERIM;
    ev.result   = code;
    ev.page_id  = s_flow.page_id;
    ev.score    = recorded;                      /* 已经录入的按压次数 */
    ev.data_len = 3U;
    ev.data[0]  = (uint8_t)ZW83080_ENROLL_TIMES;
    ev.data[1]  = s_flow.area;
    ev.data[2]  = s_flow.quality;
    zw83080_event_push(&ev);
}


/*
 * 函数名：enroll_first_press
 * 函数功能：索引表确认目标号空位后：发第一次按压提示并进入采图状态（重复注册在检查阶段已以 22H 拒绝，不会走到这里）
 * 函数参数：无
 * 函数返回值：无
 * */
static void enroll_first_press(void)
{
    s_flow.state      = FLOW_ST_ENROLL_IMAGE;
    s_flow.wait_leave  = 0U;
    s_flow.no_finger   = 0U;
    enroll_prompt(0U);                           /* 第一次按压前的提示 */
    rearm();
}


/*
 * 函数名：enroll_wait_leave
 * 函数功能：等待手指离开（连续多次 02H 无手指判定），离开后提示下一次按压，保证每次按压相互独立
 * 函数参数：无
 * 函数返回值：无
 * */
static void enroll_wait_leave(void)
{
    s_flow.state     = FLOW_ST_ENROLL_IMAGE;
    s_flow.wait_leave = 1U;
    s_flow.no_finger  = 0U;
    rearm();
}


/*
 * 函数名：enroll_reject_press
 * 函数功能：质量拒绝后的重按等待状态：先等手指离开，再重新进入采图
 * 函数参数：无
 * 函数返回值：无
 * */
static void enroll_reject_press(void)
{
    if (s_info_ok)
    {
        s_flow.state = FLOW_ST_ENROLL_INFO;
        step();
    }
    else
    {
        enroll_rejected(s_flow.last_code, s_flow.press);
        enroll_wait_leave();
    }
}


/*
 * 函数名：auto_enroll_interim
 * 函数功能：自动注册（31H）中间应答转发：把模组分步进度（已录 N 个、请拿开手指等）转为 INTERIM 事件上抛
 * 函数参数：ev：自动注册中间应答事件
 * 函数返回值：无
 * */
static void auto_enroll_interim(const zw83080_event_t *ev)
{
    uint8_t step  = (ev->data_len >= 1U) ? ev->data[0] : 0xFFU;   /* 参数 1：当前步骤 */
    uint8_t press = (ev->data_len >= 2U) ? ev->data[1] : 0U;     /* 参数 2：正在录入第几次按压 */

    if (ev->result != 0U)
    {
        /* 模组手指没离开或图像不合格时会自己重试，同样的失败应答会连续出现很多条：
         * 同一个原因在一次注册里只上报一次。bad_code 随 s_flow 在每次注册开始时清零 */
        s_flow.last_code = ev->result;           /* 记下原因，继续等最后一步 */
        if (ev->result != s_flow.bad_code)
        {
            s_flow.bad_code = ev->result;
            /* 失败发生在第 press 次按压上，之前已经录入的次数要减 1 */
            enroll_rejected(ev->result, (uint8_t)((press != 0U) ? (uint8_t)(press - 1U) : s_flow.press));
        }
        return;
    }
    if (step == 0x00U)
    {
        enroll_prompt(0U);                       /* 00 00 00：合法性检测通过，模组开始等第一根手指 */
    }
    else if (step == 0x03U)
    {
        /* 00 03 n：手指离开，第 n 次按压录入成功 */
        s_flow.bad_code = 0U;                    /* 这一次按压已记录：下一次按压的无效原因要重新提示 */
        s_flow.press   = press;
        enroll_prompt(press);
    }
}


/*
 * 函数名：zw83080_flow_on_event
 * 函数功能：流程层事件总入口（由事务层按 sink=FLOW 投递）：按当前状态处理指令 ACK/超时/中止，驱动状态机跳转与收尾；无流程时直接忽略
 * 函数参数：ev：指令结果/中止/超时事件
 * 函数返回值：无
 * */
static void zw83080_flow_on_event(const zw83080_event_t *ev)
{
    uint16_t page = 0U;
    uint16_t score = 0U;

    if ((s_flow.state == FLOW_ST_IDLE) || (!s_flow.await))
    {
        return;                                  /* 流程已结束，或这条指令已经被中止 */
    }
    if ((ev->flags & ZW83080_EVT_FLAG_INTERIM) != 0U)
    {
        if (s_flow.state == FLOW_ST_AUTO_ENROLL)
        {
            auto_enroll_interim(ev);             /* 中间步骤：指令继续保持在途 */
        }
        return;
    }

    s_flow.await = false;

    switch (s_flow.state)
    {
    case FLOW_ST_VERIFY_PARA:
        /* 读不到参数时按默认容量搜索，验证照常进行 */
        if (ev->type == ZW83080_EVT_ACK)
        {
            cache_para(ev);
            s_flow.state = FLOW_ST_VERIFY_IMAGE;
            step();
        }
        else
        {
            finish(ev->result, 0U, 0U);          /* 模组无应答 */
        }
        break;

    case FLOW_ST_VERIFY_IMAGE:
        if (ev->type != ZW83080_EVT_ACK)
        {
            finish(ev->result, 0U, 0U);
        }
        else if (ev->result == 0x00U)
        {
            if (s_flow.img_ok < 0xFFFFU)
            {
                s_flow.img_ok++;
            }
            s_flow.state = FLOW_ST_VERIFY_CHAR;
            step();
        }
        else
        {
            s_flow.last_code = ev->result;
            pause(ZW83080_FINGER_POLL_MS);       /* 没有手指(02H)或图像不合格：稍后再试 */
        }
        break;

    case FLOW_ST_VERIFY_CHAR:
        if (ev->type != ZW83080_EVT_ACK)
        {
            finish(ev->result, 0U, 0U);
        }
        else if (ev->result == 0x00U)
        {
            s_flow.state = FLOW_ST_VERIFY_SEARCH;
            step();
        }
        else
        {
            s_flow.last_code = ev->result;
            if (s_info_ok)
            {
                s_flow.state = FLOW_ST_VERIFY_INFO;  /* 读图像信息，说明失败原因 */
                step();
            }
            else
            {
                pause(ZW83080_FINGER_POLL_MS);       /* 重新采集 */
            }
        }
        break;

    case FLOW_ST_VERIFY_INFO:
        if (ev->type != ZW83080_EVT_ACK)
        {
            s_info_ok = false;                   /* 模组不应答这条指令：之后不再查询 */
        }
        else
        {
            cache_info(ev);
        }
        s_flow.state = FLOW_ST_VERIFY_IMAGE;     /* 生成特征失败：重新采集 */
        pause(ZW83080_FINGER_POLL_MS);
        break;

    case FLOW_ST_VERIFY_SEARCH:
        if (ev->type == ZW83080_EVT_ACK)
        {
            /* 只有确认码为 00H（搜索到）才算匹配，页码和得分各 2 字节 */
            if (ev->result == 0x00U && ev->data_len < 4U)
            {
                finish(ZW83080_RESULT_UNKNOWN, 0U, 0U);
                break;
            }
            if (ev->result == 0x00U)
            {
                page  = get_be16(&ev->data[0]);
                score = get_be16(&ev->data[2]);
            }
            finish(ev->result, page, score);
        }
        else
        {
            finish(ev->result, 0U, 0U);
        }
        break;

    case FLOW_ST_ENROLL_CHECK:
        /* 索引表读不到、或指纹号超出索引表第 0 页的范围时不检查，直接开始注册 */
        if ((ev->type == ZW83080_EVT_ACK) && (ev->result == 0x00U) &&
            (ev->data_len >= ZW83080_INDEX_BYTES) &&
            (s_flow.page_id < (uint16_t)(8U * ZW83080_INDEX_BYTES)) &&
            index_is_set(ev, s_flow.page_id))
        {
            finish(0x22U, s_flow.page_id, 0U);    /* 手册确认码 22H：指纹模板非空 */
        }
        else
        {
            enroll_first_press();
        }
        break;

    case FLOW_ST_ENROLL_IMAGE:
        if (ev->type != ZW83080_EVT_ACK)
        {
            finish(ev->result, s_flow.page_id, 0U);   /* 模组无应答 */
        }
        else if (ev->result == 0x02U)
        {
            /* 手册表 3-45：02H 表示传感器上无手指 */
            s_flow.no_finger = (uint8_t)((s_flow.no_finger < 255U) ? (s_flow.no_finger + 1U) : 255U);
            if (s_flow.wait_leave && (s_flow.no_finger >= ZW83080_LEAVE_POLLS))
            {
                /* 手指已经离开：提示下一次按压，然后等待手指按上 */
                s_flow.wait_leave = 0U;
                enroll_prompt(s_flow.press);
            }
            pause(ZW83080_FINGER_POLL_MS);
        }
        else if (ev->result == 0x00U)
        {
            /* 手册表 3-45：00H 表示获取图像成功 */
            s_flow.no_finger = 0U;
            if (s_flow.wait_leave)
            {
                pause(ZW83080_FINGER_POLL_MS);   /* 上一次按压后手指还没有离开 */
            }
            else
            {
                s_flow.state = FLOW_ST_ENROLL_CHAR;
                step();
            }
        }
        else
        {
            s_flow.last_code = ev->result;
            pause(ZW83080_FINGER_POLL_MS);       /* 手册图 4-6：返回失败，重新发送获取图像指令 */
        }
        break;

    case FLOW_ST_ENROLL_CHAR:
        if (ev->type != ZW83080_EVT_ACK)
        {
            finish(ev->result, s_flow.page_id, 0U);
        }
        else if (ev->result == 0x00U)
        {
            /* 这一次按压已经录入，记下后再进行下一次 */
            s_flow.press++;
            s_flow.last_code = 0U;
            s_flow.area     = ZW83080_INFO_NONE;
            s_flow.quality  = ZW83080_INFO_NONE;
            enroll_recorded();
            if (s_flow.press >= ZW83080_ENROLL_TIMES)
            {
                s_flow.state = FLOW_ST_ENROLL_MERGE;   /* 按满次数：合并特征 */
                step();
            }
            else
            {
                enroll_wait_leave();
            }
        }
        else
        {
            s_flow.last_code = ev->result;
            enroll_reject_press();
        }
        break;

    case FLOW_ST_ENROLL_INFO:
        if (ev->type != ZW83080_EVT_ACK)
        {
            s_info_ok = false;
        }
        else
        {
            cache_info(ev);
        }
        enroll_rejected(s_flow.last_code, s_flow.press);
        enroll_wait_leave();
        break;

    case FLOW_ST_ENROLL_MERGE:
        if ((ev->type != ZW83080_EVT_ACK) || (ev->result != 0x00U))
        {
            /* 手册表 3-14：确认码 00H 表示合并成功，0aH 表示合并失败 */
            finish(ev->result, s_flow.page_id, 0U);
        }
        else
        {
            s_flow.state = FLOW_ST_ENROLL_STORE;
            step();
        }
        break;

    case FLOW_ST_ENROLL_STORE:
    case FLOW_ST_AUTO_ENROLL:
    case FLOW_ST_DELETE_RUN:
    case FLOW_ST_CLEAR_RUN:
        if (ev->type == ZW83080_EVT_ACK)
        {
            /* 确认码就是结果：00H 成功，其余为失败原因 */
            finish(ev->result, s_flow.page_id, 0U);
        }
        else
        {
            start_reconcile(ev->result);
        }
        break;

    case FLOW_ST_ENUM_INDEX:
        if ((ev->type == ZW83080_EVT_ACK) && (ev->result == 0x00U) &&
            (ev->data_len >= ZW83080_INDEX_BYTES))
        {
            uint16_t n;
            uint16_t id;

            memcpy(s_flow.bitmap, ev->data, ZW83080_INDEX_BYTES);
            n = 0U;                                /* 已注册个数 = 位图中 1 的个数 */
            for (id = 0U; id < (uint16_t)(8U * ZW83080_INDEX_BYTES); id++)
            {
                if (index_is_set(ev, id))
                {
                    n++;
                }
            }
            finish(0x00U, n, 0U);
        }
        else
        {
            finish(ev->result, 0U, 0U);            /* 重试用尽仍失败：上报原因 */
        }
        break;

    case FLOW_ST_FIX_CANCEL:
        /* 不管模组有没有应答取消，都继续读索引表 */
        s_flow.state = FLOW_ST_FIX_INDEX;
        step();
        break;

    case FLOW_ST_FIX_INDEX:
        on_index(ev);
        break;

    default:
        break;
    }
}


/*
 * 函数名：zw83080_flow_poll
 * 函数功能：流程轮询：恢复暂停中的步骤、检查总截止时间、维持注册流程的离开检测节奏。由指纹任务周期调用
 * 函数参数：无
 * 函数返回值：无
 * */
static void zw83080_flow_poll(void)
{
    uint32_t now;

    if (s_flow.state == FLOW_ST_IDLE)
    {
        return;
    }
    /* 核对阶段不再受流程超时约束，只受单条指令超时约束，保证流程一定能结束 */
    if ((s_flow.state == FLOW_ST_FIX_CANCEL) || (s_flow.state == FLOW_ST_FIX_INDEX))
    {
        return;
    }

    now = HAL_GetTick();
    if ((int32_t)(now - s_flow.deadline_ms) >= 0)
    {
        deadline_reached();
        return;
    }
    if (s_flow.paused && (int32_t)(now - s_flow.resume_ms) >= 0)
    {
        s_flow.paused = false;
        step();
    }
}


/*
 * 函数名：zw83080_flow_init
 * 函数功能：复位流程层全部静态状态（上电或驱动初始化时调用一次）
 * 函数参数：无
 * 函数返回值：无
 * */
static void zw83080_flow_init(void)
{
    memset(&s_flow, 0, sizeof(s_flow));
    s_library_size = 0U;
    s_info_ok      = true;
}


/*
 * 函数名：zw83080_flow_start
 * 函数功能：选择指纹流程初始状态，设置截止时间并启动第一步
 * 函数参数：kind：流程种类（ZW83080_FLOW_VERIFY/ENROLL/AUTO_ENROLL/DELETE/CLEAR/ENUM）；page_id：目标指纹号；验证/清空/查询流程忽略填 0；timeout_ms：总超时（毫秒）；0=按种类默认值
 * 函数返回值：ZW83080_OK=已启动；ZW83080_ERR_PARAM=指纹号越界；ZW83080_ERR_BUSY=已有流程在执行
 * */
static int zw83080_flow_start(uint8_t kind, uint16_t page_id, uint32_t timeout_ms)
{
    static const uint8_t kind_state[] =
    {
        FLOW_ST_VERIFY_PARA, FLOW_ST_ENROLL_CHECK, FLOW_ST_AUTO_ENROLL,
        FLOW_ST_DELETE_RUN, FLOW_ST_CLEAR_RUN, FLOW_ST_ENUM_INDEX
    };

    if (kind >= sizeof(kind_state) / sizeof(kind_state[0])) return ZW83080_ERR_PARAM;
    if (s_flow.state != FLOW_ST_IDLE)
    {
        return ZW83080_ERR_BUSY;
    }
    memset(&s_flow, 0, sizeof(s_flow));
    s_flow.kind       = kind;
    s_flow.page_id    = page_id;
    s_flow.area       = ZW83080_INFO_NONE;
    s_flow.quality    = ZW83080_INFO_NONE;
    /* 注册要按下并离开多次，默认超时比其它流程长 */
    if (timeout_ms == 0U)
    {
        timeout_ms = ((kind == ZW83080_FLOW_ENROLL) || (kind == ZW83080_FLOW_AUTO_ENROLL))
                     ? (uint32_t)ZW83080_ENROLL_TIMEOUT_DEFAULT : (uint32_t)ZW83080_FLOW_TIMEOUT_DEFAULT;
    }
    s_flow.deadline_ms = HAL_GetTick() + timeout_ms;
    s_flow.state = kind_state[kind];
    step();
    return ZW83080_OK;
}


/*
 * 函数名：zw83080_flow_is_active
 * 函数功能：查询是否有流程在执行（zw83080_is_busy 的组成部分之一）
 * 函数参数：无
 * 函数返回值：true=有流程；false=空闲
 * */
static bool zw83080_flow_is_active(void)
{
    return (s_flow.state != FLOW_ST_IDLE);
}

/*
 * 函数名：zw83080_flow_abort
 * 函数功能：以指定结果中止当前流程（如取消命令、写操作超时核对入口）；无流程时为空操作
 * 函数参数：result：中止原因码（ZW83080_RESULT_CANCELLED 等）
 * 函数返回值：无
 * */
static void zw83080_flow_abort(uint8_t result)
{
    if (s_flow.state != FLOW_ST_IDLE)
    {
        finish(result, s_flow.page_id, 0U);
    }
}
/*
 * 函数名：zw83080_is_busy
 * 函数功能：查询驱动忙闲状态
 * 函数参数：无
 * 函数返回值：true=有流程在执行或存在在途指令/排队请求（此时发起新流程返回 ERR_BUSY）；false=空闲
 * */
bool zw83080_is_busy(void)
{
    return zw83080_flow_is_active() || zw83080_driver_busy();
}

/*
 * 函数名：zw83080_verify_start
 * 函数功能：启动 1:N 验证流程：采图 01H→生成特征 02H→搜索 04H，全程只读。等待按压期间周期采图探测
 * 函数参数：timeout_ms：流程总超时（毫秒）；0=使用默认 10000ms
 * 函数返回值：ZW83080_OK=已启动；ZW83080_ERR_BUSY=已有流程在执行
 * */
int zw83080_verify_start(uint32_t timeout_ms)
{
    return zw83080_flow_start(ZW83080_FLOW_VERIFY, 0U, timeout_ms);
}

/*
 * 函数名：zw83080_enroll_start
 * 函数功能：启动手动注册流程（手册图 4-6）：读索引表确认空位（占用即以 22H 结束，防误覆盖）→5 次按压采图生成特征（07H 质量不足自动提示重按）→合并 05H→存储 06H。过程以 EVT_ENROLL+INTERIM/RECORDED/REJECTED 事件报进度，最终 EVT_ENROLL 报结果
 * 函数参数：page_id：目标指纹号，取值范围 0~库容量-1（本模组实测容量 30）；timeout_ms：流程总超时（毫秒）；0=使用默认 60000ms
 * 函数返回值：ZW83080_OK=已启动；ZW83080_ERR_PARAM=page_id 越界；ZW83080_ERR_BUSY=已有流程在执行
 * */
int zw83080_enroll_start(uint16_t page_id, uint32_t timeout_ms)
{
    return zw83080_flow_start(ZW83080_FLOW_ENROLL, page_id, timeout_ms);
}


/*
 * 函数名：zw83080_enroll_start_auto
 * 函数功能：启动模组自动注册流程（31H，手册 4.3.1，NO_DUP 位=禁止重复注册）：模组内部自行控制多次采集与合并，固件只转发分步应答（中间步骤以 EVT_ENROLL+INTERIM 报进度）。注意模组侧存在约 10 秒注册硬超时
 * 函数参数：page_id：目标指纹号，取值范围 0~库容量-1；timeout_ms：流程总超时（毫秒）；0=使用默认 60000ms
 * 函数返回值：ZW83080_OK=已启动；ZW83080_ERR_PARAM=page_id 越界；ZW83080_ERR_BUSY=已有流程在执行
 * */
int zw83080_enroll_start_auto(uint16_t page_id, uint32_t timeout_ms)
{
    return zw83080_flow_start(ZW83080_FLOW_AUTO_ENROLL, page_id, timeout_ms);
}


/*
 * 函数名：zw83080_delete
 * 函数功能：删除单个指纹模板（0CH，删除个数固定为 1）。若指令超时，自动进入核对流程：先发 30H 取消再读索引表核实实际是否已删，避免指纹库状态不一致
 * 函数参数：page_id：待删除的指纹号，取值范围 0~库容量-1
 * 函数返回值：ZW83080_OK=已启动；ZW83080_ERR_PARAM=page_id 越界；ZW83080_ERR_BUSY=已有流程在执行
 * */
int zw83080_delete(uint16_t page_id)
{
    return zw83080_flow_start(ZW83080_FLOW_DELETE, page_id, 0U);
}

/*
 * 函数名：zw83080_clear
 * 函数功能：清空整个指纹库（0DH）。超时同样走核对流程（先取消再核实）。结果经 EVT_CLEAR 上报
 * 函数参数：无
 * 函数返回值：ZW83080_OK=已启动；ZW83080_ERR_BUSY=已有流程在执行
 * */
int zw83080_clear(void)
{
    return zw83080_flow_start(ZW83080_FLOW_CLEAR, 0U, 0U);
}


/*
 * 函数名：zw83080_list
 * 函数功能：一键查询所有已注册指纹：读索引表（1FH，只读指令，超时自动重试）。结果 EVT_LIST：data[0..31] 为位图（第 n 位为 1 表示指纹号 n 已注册），page_id=已注册个数（固件本地统计）
 * 函数参数：timeout_ms：流程总超时（毫秒）；0=使用默认 10000ms
 * 函数返回值：ZW83080_OK=已启动；ZW83080_ERR_BUSY=已有流程在执行
 * */
int zw83080_list(uint32_t timeout_ms)
{
    return zw83080_flow_start(ZW83080_FLOW_ENUM, 0U, timeout_ms);
}

/*
 * 函数名：zw83080_cancel
 * 函数功能：一键取消：中止当前流程（产生 result=CANCELLED 的收尾事件）、清空请求队列，并向模组发送 30H 取消指令（停止模组侧自动注册/验证）。空闲时调用无副作用
 * 函数参数：无
 * 函数返回值：恒为 ZW83080_OK
 * */
int zw83080_cancel(void)
{
    zw83080_request_t req;

    if (!zw83080_is_busy())
    {
        return ZW83080_OK;
    }

    zw83080_flow_abort(ZW83080_RESULT_CANCELLED);
    zw83080_request_abort(ZW83080_RESULT_CANCELLED);

    /* 让模组停止正在进行的自动注册 */
    memset(&req, 0, sizeof(req));
    req.cmd   = ZW83080_CMD_CANCEL;
    req.sink  = ZW83080_SINK_NONE;
    (void)zw83080_request_submit(&req);
    return ZW83080_OK;
}



typedef enum { FP_IDLE, FP_VERIFY, FP_ENROLL, FP_DELETE } FingerAction;
static FingerAction finger_action;
static volatile uint8_t touch_pending;
static uint8_t touch_armed = 1U;

/*
 * 函数名：fingerprint_managing
 * 函数功能：检查是否正在录入或删除指纹
 * 函数参数：无
 * 函数返回值：正在管理返回 1，否则返回 0
 * */
uint8_t fingerprint_managing(void)
{
    return finger_action == FP_ENROLL || finger_action == FP_DELETE;
}

/*
 * 函数名：fingerprint_manage
 * 函数功能：提交已授权的指纹录入或删除请求并更新提示
 * 函数参数：deleting：非零删除指纹，零录入指纹
 * 函数返回值：无
 * */
void fingerprint_manage(uint8_t deleting)
{
    int rc = ZW83080_ERR_BUSY;
    if (!zw83080_is_busy())
        rc = deleting ? zw83080_delete(0U) : zw83080_enroll_start_auto(0U, 0U);
    if (rc == ZW83080_OK) finger_action = deleting ? FP_DELETE : FP_ENROLL;
    else (void)Tianwen_Play(deleting ? TIANWEN_TOUCH_DELETE_FAILED : TIANWEN_TOUCH_ADD_FAILED);
    LCD_FingerprintAdmin_Update(deleting, rc == ZW83080_OK ? 2U : 0U);
}

/*
 * 函数名：fingerprint_cancel_verify
 * 函数功能：清除待处理的触摸并终止未完成的指纹验证
 * 函数参数：无
 * 函数返回值：无
 * */
void fingerprint_cancel_verify(void)
{
    touch_pending = 0U;
    if (finger_action != FP_VERIFY) return;
    finger_action = FP_IDLE;
    (void)zw83080_cancel();
}

/*
 * 函数名：HAL_GPIO_EXTI_Callback
 * 函数功能：在 PC13 上升沿记录指纹触摸事件
 * 函数参数：GPIO_Pin：触发外部中断的引脚掩码
 * 函数返回值：无
 * */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    if (GPIO_Pin == GPIO_PIN_13) touch_pending = 1U;
}

/*
 * 函数名：App_Fingerprint_Service
 * 函数功能：检测触摸与松手，推进指纹流程并限量处理结果事件
 * 函数参数：无
 * 函数返回值：无
 * */
void App_Fingerprint_Service(void)
{
    zw83080_event_t event;
    static uint8_t low_samples;
    uint8_t budget = ZW83080_EVENT_QUEUE_DEPTH;
    uint8_t high = HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_13) == GPIO_PIN_SET;
    if (high) low_samples = 0U;
    else if (low_samples < 4U && ++low_samples == 4U) touch_armed = 1U;
    if (!touch_armed || !verification_allowed() || finger_action != FP_IDLE)
    {
        touch_pending = 0U;
        if (high) touch_armed = 0U;
    }
    else if (high) touch_pending = 1U; /* 电平补采，避免只依赖上升沿。 */

    /* 先检查总时限，过期流程不得使用本轮刚到的匹配结果。 */
    zw83080_flow_poll();
    zw83080_poll();
    /* 事件队列只有一个消费者，不再由调试控制台先取走结果。 */
    while (budget-- && zw83080_event_pop(&event))
    {
        if (event.flags & ZW83080_EVT_FLAG_INTERIM) continue;
        if (event.type == ZW83080_EVT_VERIFY && finger_action == FP_VERIFY)
        {
            finger_action = FP_IDLE;
            if (event.result == 0U) grant_access(AUTH_FINGER);
            else if (!keypad_password_active() && verification_allowed())
            {
                bio_activity();
                LCD_FingerprintResult_Update(0U);
                (void)Tianwen_Play(TIANWEN_TOUCH_FAILED);
            }
        }
        else if ((event.type == ZW83080_EVT_ENROLL && finger_action == FP_ENROLL) ||
                 (event.type == ZW83080_EVT_DELETE && finger_action == FP_DELETE))
        {
            finger_action = FP_IDLE;
            bio_activity();
            LCD_FingerprintAdmin_Update(event.type == ZW83080_EVT_DELETE, event.result == 0U);
            if (event.type == ZW83080_EVT_DELETE)
                (void)Tianwen_Play(event.result == 0U ? TIANWEN_TOUCH_DELETE_SUCCESS : TIANWEN_TOUCH_DELETE_FAILED);
            else
                (void)Tianwen_Play(event.result == 0U ? TIANWEN_TOUCH_ADD_SUCCESS : TIANWEN_TOUCH_ADD_FAILED);
        }
    }
    if (touch_pending && verification_allowed() && finger_action == FP_IDLE && !zw83080_is_busy())
    {
        if (zw83080_verify_start(10000U) == ZW83080_OK)
        {
            finger_action = FP_VERIFY;
            touch_pending = touch_armed = low_samples = 0U;
            if (!keypad_password_active()) {
                bio_activity();
                LCD_FingerprintResult_Update(2U);
            }
        }
    }
}

/*
 * 函数名：fingerprint_init
 * 函数功能：初始化指纹流程、串口驱动和 PC13 触摸中断
 * 函数参数：无
 * 函数返回值：无
 * */
void fingerprint_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    zw83080_flow_init();
    zw83080_init(zw83080_flow_on_event);
    __HAL_RCC_GPIOC_CLK_ENABLE();
    gpio.Pin = GPIO_PIN_13;
    gpio.Mode = GPIO_MODE_IT_RISING;
    gpio.Pull = GPIO_PULLDOWN;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOC, &gpio);
    HAL_NVIC_SetPriority(EXTI15_10_IRQn, 2U, 0U);
    HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);
}
