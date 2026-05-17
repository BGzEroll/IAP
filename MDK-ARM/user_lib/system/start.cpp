#include "system/event.h"
#include "services/iap.h"

/**
 * @brief 事件任务列表
 */
static void event_list(void)
{
    static event handshake_task(200, [](uint32_t period){iap::instance().iap_proc(period);});
    handshake_task.start();
}

/**
 * @brief 系统初始化
 */
extern "C" void start_init_all(void)
{
    event_list();
}

/**
 * @brief 主循环调度
 */
extern "C" void start_loop(void)
{
    event::loop();
}
