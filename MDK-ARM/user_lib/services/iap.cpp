#include "iap.h"

#define APP_START_ADDR      0x08008000

/**
 * @brief 获取 IAP 实例
 * 
 * @return iap& IAP 实例
 */
iap &iap::instance()
{
    static iap instance;
    return instance;
}

/**
 * @brief 跳转到 APP 程序
 * 
 * @return bool 是否成功跳转
 */
bool iap::jump_to_app()
{
    // 1. 从 APP 分区首地址读取初始栈顶指针 (MSP) 和复位入口 (Reset_Handler)
    //    APP_BASE + 0x00: 初始 MSP 值
    //    APP_BASE + 0x04: Reset_Handler 地址 (Cortex-M 向量表保证最低位 = 1)
    uint32_t app_stack = *(__IO uint32_t *)APP_START_ADDR;
    uint32_t app_reset = *(__IO uint32_t *)(APP_START_ADDR + 4);

    // 2. 关闭全局中断 — 防止清理外设过程中被中断打断
    //    置位 PRIMASK，屏蔽所有可屏蔽中断
    __disable_irq();

    // 3. 复位 RCC 时钟树和 HAL 库状态
    //    HAL_RCC_DeInit(): 将 HSI 恢复为系统时钟，关闭 HSE/PLL
    //    HAL_DeInit():     复位所有 HAL 外设句柄、Tick 计数等
    //    目的：让 APP 从一个"干净的时钟环境"启动，避免 IAP 的时钟配置影响 APP
    HAL_RCC_DeInit();
    HAL_DeInit();

    // 4. 关闭 SysTick — 停止定时器、清零重载值和当前值
    //    否则 IAP 的 SysTick 可能在跳转后仍然运行，干扰 APP 的 HAL_Delay 等逻辑
    SysTick->CTRL = 0;
    SysTick->LOAD = 0;
    SysTick->VAL  = 0;

    // 5. 禁用并清除所有 NVIC 中断
    //    STM32F4 有 8 组 32 位 NVIC 寄存器，覆盖 IRQ #0 ~ #239
    //    ICER: 中断清除使能寄存器 — 关闭所有中断线
    //    ICPR: 中断清除挂起寄存器 — 清除所有挂起的中断标志
    for(uint32_t i = 0; i < 8; i++)
    {
        NVIC->ICER[i] = 0xFFFFFFFF;
        NVIC->ICPR[i] = 0xFFFFFFFF;
    }

    // 6. 清除 PendSV 和 SysTick 的挂起状态
    //    ICSR.PENDSTCLR: 写 1 清除 SysTick 异常挂起
    //    ICSR.PENDSVCLR: 写 1 清除 PendSV 异常挂起
    SCB->ICSR |= SCB_ICSR_PENDSTCLR_Msk;
    SCB->ICSR |= SCB_ICSR_PENDSVCLR_Msk;

    // 7. 恢复执行上下文 — 让 APP 的 Reset_Handler 像是在硬复位后运行
    //    CONTROL = 0:   确保使用 MSP + 特权模式 + 非 PSP 线程
    //    BASEPRI = 0:   解除所有优先级屏蔽
    //    FAULTMASK = 0: 解除 HardFault/NMI 以外的故障屏蔽
    //    VTOR:          将中断向量表基址切换到 APP 分区
    //    DSB + ISB:     确保以上寄存器写入在后续指令执行前生效
    __set_CONTROL(0);
    __set_BASEPRI(0);
    __set_FAULTMASK(0);
    SCB->VTOR = APP_START_ADDR;
    __DSB();
    __ISB();

    // 8. 重新开启全局中断 — 这是最容易被忽略但最关键的一步
    //    如果 __disable_irq() 后不恢复，APP 的 SysTick、外设中断将全部失效
    __enable_irq();

    // 9. 设置主栈指针并跳转到 APP 的 Reset_Handler
    //     __set_MSP: 将 MSP 设置为 APP 的初始栈顶
    //     DSB + ISB: 确保 MSP 写入在 bx 跳转前生效
    //     bx:        跳转到 APP 的 Reset_Handler (保持 Thumb 状态)
    __set_MSP(app_stack);
    __DSB();
    __ISB();
    __asm volatile("bx %0" : : "r"(app_reset));

    // 理论上不会执行到这里 (bx 已经跳走了)
    while(1){}

    return true;
}
