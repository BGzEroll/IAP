#include "system/event.h"
#include "system/delay.h"

/**
 * @brief 事件列表
 */
static void event_list(void)
{
	;
}

/**
 * @brief 初始化所有模块
 */
extern "C" void start_init_all(void)
{
	event_list();
}

/**
 * @brief 调度器循环
 */
extern "C" void start_loop(void)
{
	event::loop();
}
