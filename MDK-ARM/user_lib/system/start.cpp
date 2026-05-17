#include "system/event.h"
#include "system/delay.h"

#define DEBUG_TEST
#ifdef DEBUG_TEST

#include "drivers/bus/uart.h"
#include <string.h>
#include "services/iap.h"

static uart_bus uart_0(0);

static void debug_proc(uint32_t tick)
{
	// static uint32_t printf_count = 0;
	// if((printf_count += tick) >= 1000 && (printf_count = 0, 1))
	// {
	// 	uart_0.write_bytes((const uint8_t *)"Hello, World!\n", strlen("Hello, World!\n"));
	// }

    static uint32_t jump_count = 0;
    if((jump_count += tick) >= 10000 && (jump_count = 0, 1))
    {
        iap::instance().jump_to_app();
    }

	uint8_t rx_buf[64];
	uint32_t rx_len = uart_0.read_bytes(rx_buf, sizeof(rx_buf));
	if(rx_len > 0)
	{
		uart_0.write_bytes(rx_buf, rx_len);
	}
}

#endif

/**
 * @brief 事件列表
 */
static void event_list(void)
{
#ifdef DEBUG_TEST
    static event debug_task(1, debug_proc);
	debug_task.start();
#endif
}

/**
 * @brief 初始化所有模块
 */
extern "C" void start_init_all(void)
{
#ifdef DEBUG_TEST
    uart_0.init();

    // jump_to_app();
#endif

	event_list();
}

/**
 * @brief 调度器循环
 */
extern "C" void start_loop(void)
{
	event::loop();
}
