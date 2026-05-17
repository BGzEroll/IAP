#include "iap.h"

#include "stm32f4xx_hal_flash_ex.h"
#include "system/delay.h"
#include "drivers/bus/uart.h"
#include <cstdio>
#include <string.h>

#define APP_START_ADDR          0x08008000
#define APP_SECTOR_START        FLASH_SECTOR_2
#define APP_SECTOR_END          FLASH_SECTOR_7
#define HEX_LINE_BUF_SIZE       128

static uart_bus uart(0);

/**
 * @brief 获取 IAP 单例
 *
 * @return iap& 单例引用
 */
iap &iap::instance()
{
    static iap instance;
    return instance;
}

/**
 * @brief IAP 构造函数
 */
iap::iap()
{
    uart.init();
}

/**
 * @brief 处理 IAP 事件
 *
 * @param period 事件周期（毫秒）
 */
void iap::iap_proc(uint32_t period)
{
    if(done){return;}

    elapsed += period;

    // 发送握手信号
    uart.write_bytes((const uint8_t *)".", strlen("."));

    // 检查对端是否回复 "....."
    uint8_t  rx_buf[64];
    uint32_t rx_len = uart.read_bytes(rx_buf, sizeof(rx_buf));

    for(uint32_t i = 0; i < rx_len; i++)
    {
        if(rx_buf[i] == '.')
        {
            dot_cnt++;
            if(dot_cnt >= 5)
            {
                // 握手成功，进入升级模式
                done = true;
                if(!upgrade())
                {
                    // 升级失败 — 停在 bootloader，等待 MCU 复位
                    uart.write_bytes((const uint8_t *)"Upgrade FAIL, reset MCU\n",
                                       strlen("Upgrade FAIL, reset MCU\n"));
                    delay::ms(100);     // 等消息发完
                    NVIC_SystemReset();     // 触发系统复位 → 重新回到 bootloader
                }
                return;
            }
        }
        else
        {
            dot_cnt = 0;        // 非 "." 字符 → 重置计数
        }
    }

    // 超时处理
    if(elapsed >= 3000)
    {
        if(app_exists())
        {
            // APP 存在 → 跳转运行
            done = true;
            jump_to_app();
        }
        else
        {
            // APP 不存在（被擦除 / 从未烧录）→ 继续打点等升级
            elapsed = 0;
        }
    }
}

/**
 * @brief 检查 APP 分区是否存在有效固件
 *
 * @note 验证 3 点：非擦除态、栈顶在 RAM、入口地址有 Thumb 位
 *
 * @return true  存在
 * @return false 不存在
 */
bool iap::app_exists()
{
    // 读取 APP 分区向量表的前两个 32 位字
    uint32_t sp = *(__IO uint32_t *)APP_START_ADDR;     // 初始 MSP
    uint32_t pc = *(__IO uint32_t *)(APP_START_ADDR + 4);       // Reset_Handler

    // 擦除态检查：全 0xFF 说明 APP 分区空白
    if(sp == 0xFFFFFFFF){return false;}

    // 栈顶必须在 RAM 范围内 (128KB: 0x20000000 ~ 0x20020000)
    if(sp < 0x20000000 || sp >= 0x20020000){return false;}

    // Thumb 模式要求入口地址 bit 0 = 1
    if((pc & 1) == 0){return false;}

    return true;
}

/**
 * @brief 进入升级模式
 *
 * @note 流程：擦除 → 接收 hex → 逐行解析写入 → 完成后跳转
 *
 * @return true  升级成功并跳转（实际不会返回）
 * @return false 升级失败
 */
bool iap::upgrade()
{
    // 应答握手
    uart.write_bytes((const uint8_t *)"OK\n", strlen("OK\n"));

    // 擦除 APP 扇区
    if(!erase_app_sectors())
    {
        uart.write_bytes((const uint8_t *)"Erase FAIL\n", strlen("Erase FAIL\n"));
        return false;
    }
    uart.write_bytes((const uint8_t *)"Send hex file...\n", strlen("Send hex file...\n"));

    // 逐行接收 .hex 文件
    char line[HEX_LINE_BUF_SIZE];
    uint8_t data[256];
    uint32_t ext_base = 0;      // 扩展线性地址（类型 04 更新）
    uint32_t total = 0;      // 已写入字节总数
    bool eof = false;

    while(!eof && wait_hex_line(line, sizeof(line), 30000))
    {
        uint32_t addr;
        uint8_t len, type;

        if(!parse_hex_line(line, data, addr, len, type, ext_base))
        {
            uart.write_bytes((const uint8_t *)"Hex error\n", strlen("Hex error\n"));
            return false;
        }

        switch(type)
        {
            case 0x00:      // 数据记录
                for(uint8_t i = 0; i < len; i++)
                {
                    if(!flash_write_byte(addr + i, data[i]))
                    {
                        uart.write_bytes((const uint8_t *)"Write FAIL\n", strlen("Write FAIL\n"));
                        return false;
                    }
                }
                total += len;
                break;

            case 0x01:      // 文件结束
                eof = true;
                break;

            case 0x04:      // 扩展线性地址（已在 parse_hex_line 中更新 ext_base）  
                break;
        }
    }

    if(!eof)
    {
        uart.write_bytes((const uint8_t *)"Timeout\n", strlen("Timeout\n"));
        return false;
    }

    // 完成，跳转 APP
    {
        char msg[48];
        int n = snprintf(msg, sizeof(msg), "Done: %lu bytes, jumping...\n", (unsigned long)total);
        uart.write_bytes((const uint8_t *)msg, n);
    }

    delay::ms(500);
    jump_to_app();

    // jump_to_app 成功后不会返回；若至此说明升级写入的数据无效
    return false;
}

/**
 * @brief 跳转到 APP 程序
 *
 * @note 跳转前彻底清理 IAP 的运行环境，让 APP 从干净的初始状态启动
 *
 * @return true  跳转成功（实际不会返回）
 * @return false APP 不存在，未执行跳转
 */
bool iap::jump_to_app()
{
    // 跳转前校验 APP 是否存在，避免跳进擦除态直接 HardFault
    if(!app_exists()){return false;}

    // 1. 读取 APP 的初始栈顶 (MSP) 和入口地址 (Reset_Handler)
    uint32_t app_stack = *(__IO uint32_t *)APP_START_ADDR;
    uint32_t app_reset = *(__IO uint32_t *)(APP_START_ADDR + 4);

    // 2. 关全局中断，防止清理过程中被 ISR 打断
    __disable_irq();

    // 3. 复位时钟树和 HAL 状态，让 APP 从干净环境启动
    HAL_RCC_DeInit();
    HAL_DeInit();

    // 4. 关闭 SysTick，防止跳转后继续触发 SysTick_Handler
    SysTick->CTRL = 0;
    SysTick->LOAD = 0;
    SysTick->VAL  = 0;

    // 5. 禁用并清除所有 NVIC 中断 (ICER 清使能 / ICPR 清挂起)
    for(uint32_t i = 0; i < 8; i++)
    {
        NVIC->ICER[i] = 0xFFFFFFFF;
        NVIC->ICPR[i] = 0xFFFFFFFF;
    }

    // 6. 清除 PendSV 和 SysTick 异常挂起状态
    SCB->ICSR |= SCB_ICSR_PENDSTCLR_Msk;
    SCB->ICSR |= SCB_ICSR_PENDSVCLR_Msk;

    // 7. 恢复 CPU 上下文到复位状态
    __set_CONTROL(0);       // MSP + 特权模式
    __set_BASEPRI(0);       // 解除优先级屏蔽
    __set_FAULTMASK(0);     // 解除故障屏蔽
    SCB->VTOR = APP_START_ADDR;     // 向量表切换到 APP 分区
    __DSB();
    __ISB();

    // 8. 重开中断 — 否则 APP 全部中断失效
    __enable_irq();

    // 9. 设 MSP → 跳转 APP Reset_Handler
    __set_MSP(app_stack);
    __DSB();
    __ISB();
    __asm volatile("bx %0" : : "r"(app_reset));

    // bx 已跳走，不会执行到此处
    while(1){}

    return true;
}

/**
 * @brief 擦除一个 Flash 扇区
 *
 * @note 擦除期间关中断，防止 CPU 取指访问正在擦除的 Flash 导致总线 stall
 *
 * @param sector 扇区编号
 * 
 * @return true  成功
 * @return false 失败
 */
bool iap::flash_erase_sector(uint32_t sector)
{
    FLASH_EraseInitTypeDef erase_init =
    {
        .TypeErase = FLASH_TYPEERASE_SECTORS,
        .Banks = FLASH_BANK_1,
        .Sector = sector,
        .NbSectors = 1,
        .VoltageRange = FLASH_VOLTAGE_RANGE_3
    };

    uint32_t sector_err;

    __disable_irq();
    HAL_FLASH_Unlock();
    HAL_StatusTypeDef status = HAL_FLASHEx_Erase(&erase_init, &sector_err);
    HAL_FLASH_Lock();
    __enable_irq();

    // HAL_OK 且无故障扇区才算擦除成功
    return (status == HAL_OK && sector_err == 0xFFFFFFFF);
}

/**
 * @brief 向 Flash 写入一个字节
 *
 * @note 写前校验地址是否在 APP 分区，写后回读比对
 *
 * @param addr 目标地址
 * @param byte 数据
 * 
 * @return true  成功
 * @return false 失败
 */
bool iap::flash_write_byte(uint32_t addr, uint8_t byte)
{
    // 地址必须在 APP 分区范围内
    if(addr < APP_START_ADDR){return false;}
    if(addr > 0x0807FFFF){return false;}

    // Flash 编程期间关中断，避免取指冲突
    __disable_irq();
    HAL_FLASH_Unlock();
    HAL_StatusTypeDef status = HAL_FLASH_Program(FLASH_TYPEPROGRAM_BYTE, addr, byte);
    HAL_FLASH_Lock();
    __enable_irq();

    // 编程失败
    if(status != HAL_OK){return false;}

    // 写后回读校验
    if(*(__IO uint8_t *)addr != byte){return false;}

    return true;
}

/**
 * @brief 擦除全部 APP 扇区
 *
 * @note 从 APP_SECTOR_START 到 APP_SECTOR_END 逐一擦除，串口汇报进度
 *
 * @return true  全部擦除成功
 * @return false 中途失败
 */
bool iap::erase_app_sectors()
{
    // 遍历擦除 APP 占用的全部扇区
    for(uint32_t s = APP_SECTOR_START; s <= APP_SECTOR_END; s++)
    {
        char msg[32];
        int n = snprintf(msg, sizeof(msg), "Erase sector %lu...", (unsigned long)s);
        uart.write_bytes((const uint8_t *)msg, n);

        if(!flash_erase_sector(s))
        {
            uart.write_bytes((const uint8_t *)"FAIL\n", strlen("FAIL\n"));
            return false;
        }
        uart.write_bytes((const uint8_t *)"OK\n", strlen("OK\n"));
    }
    return true;
}

/**
 * @brief 将两位 hex 字符转换为字节
 *
 * @param hex 指向 2 字符 hex 字符串 (例: "A3")
 * 
 * @return uint8_t 转换结果 (0~255)
 */
uint8_t iap::hex2byte(const char *hex)
{
    // 字符 → 4-bit 数值
    auto c2n = [](char c) -> uint8_t
    {
        if(c >= '0' && c <= '9'){return c - '0';}
        if(c >= 'A' && c <= 'F'){return c - 'A' + 10;}
        if(c >= 'a' && c <= 'f'){return c - 'a' + 10;}
        return 0;
    };
    return (c2n(hex[0]) << 4) | c2n(hex[1]);
}

/**
 * @brief 解析一行 HEX 记录
 *
 * @note 格式: :LLAAAATT[DD...]CC
 *       LL=数据长度, AAAA=偏移地址, TT=类型, DD=数据, CC=校验和
 *
 * @param[in]     line      hex 行文本 (会被原地修改)
 * @param[out]    data      解码后的数据字节
 * @param[out]    out_addr  绝对 Flash 地址
 * @param[out]    out_len   数据长度
 * @param[out]    out_type  记录类型
 * @param[in,out] io_ext    扩展线性地址 (类型 0x04 时更新)
 *
 * @return true  解析成功
 * @return false 格式/校验错误
 */
bool iap::parse_hex_line(char *line, uint8_t *data,
                         uint32_t &out_addr, uint8_t &out_len,
                         uint8_t &out_type, uint32_t &io_ext)
{
    // 必须以 ':' 开头
    if(line[0] != ':'){return false;}

    // 解析长度 / 地址 / 类型字段
    uint8_t len = hex2byte(line + 1);
    uint16_t addr = ((uint16_t)hex2byte(line + 3) << 8) | hex2byte(line + 5);
    uint8_t type = hex2byte(line + 7);

    // 校验 checksum
    // 所有字节之和（含校验和）低 8 位必须为 0
    uint8_t sum = len + (uint8_t)(addr >> 8) + (uint8_t)(addr & 0xFF) + type;

    char *p = line + 9;     // 数据区起始
    for(uint8_t i = 0; i < len; i++, p += 2)
    {
        uint8_t b = hex2byte(p);
        data[i] = b;
        sum += b;
    }

    uint8_t file_cc = hex2byte(p);      // 文件中的校验和
    p += 2;
    if((uint8_t)(sum + file_cc) != 0){return false;}

    // 根据记录类型计算地址
    out_len = len;
    out_type = type;

    switch(type)
    {
        case 0x00:      // 数据记录：地址 = 扩展基址 | 偏移
            out_addr = io_ext | addr;
            break;

        case 0x01:      // 文件结束标志
            out_addr = 0;
            break;

        case 0x04:      // 扩展线性地址：高 16 位 = data[0:1]
            io_ext = ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16);
            out_addr = 0;
            break;

        default:        // 其他类型（0x02/0x03/0x05）忽略
            out_addr = 0;
            break;
    }

    return true;
}

/**
 * @brief 从串口读取一行 hex 文本
 *
 * @note 以 '\n' 为行尾，自动去除末尾 '\r'
 *
 * @param[out] buf        输出缓冲区
 * @param[in]  size       缓冲区大小
 * @param[in]  timeout_ms 行间超时（ms），收到新字节时重置计时
 *
 * @return true  收到完整行（跳过空行）
 * @return false 超时 / 溢出
 */
bool iap::wait_hex_line(char *buf, uint32_t size, uint32_t timeout_ms)
{
    uint32_t pos = 0;
    uint32_t t0 = delay::get_ms_tick();

    while(pos + 1 < size)
    {
        uint8_t ch;
        if(uart.read_bytes(&ch, 1) == 1)
        {
            // 每收到一个字节就刷新超时起点，30s 是行间的最大间隔
            t0 = delay::get_ms_tick();

            if(ch == '\n')
            {
                // 去除行尾的 '\r'
                if(pos > 0 && buf[pos - 1] == '\r'){pos--;}
                buf[pos] = '\0';

                // 忽略空行，继续等
                if(pos == 0){continue;}
                return true;
            }
            buf[pos++] = ch;
        }

        // 超时检查
        if(delay::get_ms_tick() - t0 > timeout_ms){return false;}
    }

    // 缓冲区溢出
    return false;
}
