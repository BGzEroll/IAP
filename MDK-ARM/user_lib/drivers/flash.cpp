#include "flash.h"

#include <string.h>

flash::flash(uint32_t start_addr, uint32_t end_addr, uint32_t size, uint32_t bank, uint32_t sector)
    : start_addr(start_addr), end_addr(end_addr), size(size), bank(bank), sector(sector){}

/**
 * @brief 擦除当前扇区
 * 
 * @return true 成功，false 失败
 */
bool flash::erase()
{
    uint32_t sector_err = 0;

    FLASH_EraseInitTypeDef erase_init = {
        .TypeErase = FLASH_TYPEERASE_SECTORS,
        .Banks = bank,
        .Sector = sector,
        .NbSectors = 1,
        .VoltageRange = FLASH_VOLTAGE_RANGE_3
    };

    bool ret = true;

    __disable_irq();
    HAL_FLASH_Unlock();

    if(HAL_FLASHEx_Erase(&erase_init, &sector_err) != HAL_OK || sector_err != 0xFFFFFFFF)
    {
        ret = false;
    }

    HAL_FLASH_Lock();
    __enable_irq();

    return ret;
}

/**
 * @brief 从 flash 读取数据
 *
 * @param addr 起始地址
 * @param buf  输出缓冲区
 * @param len  读取长度
 */
void flash::read(uint32_t addr, uint8_t *data, uint32_t len)
{
    if(!data){return;}
    if(!check_addr(addr, len)){return;}

    memcpy(data, (const void *)addr, len);
}

/**
 * @brief 向 flash 写入数据
 *
 * @note 地址和长度必须 4 字节对齐
 *
 * @param addr 目标地址
 * @param data 数据指针
 * @param len  数据长度
 * 
 * @return 0 成功，负值表示失败
 */
int8_t flash::write(uint32_t addr, const uint8_t *data, uint32_t len)
{
    if(!data){return -1;}
    if(!len){return -2;}
    if(!check_addr(addr, len)){return -3;}
    if(addr % 4 != 0){return -4;}
    if(len % 4 != 0){return -5;}

    int8_t ret = 0;

    __disable_irq();
    HAL_FLASH_Unlock();

    for(uint32_t i = 0; i < len; i++)
    {
        uint32_t cur_addr = addr + i;

        // 必须是擦除态
        if(*(__IO uint32_t *)cur_addr != 0xFFFFFFFF)
        {
            ret = -7;
            break;
        }

        uint32_t word = *(const uint32_t *)(data + i);
        if(HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, cur_addr, word) != HAL_OK)
        {
            ret = -8;
            break;
        }

        // 写后校验
        if(*(__IO uint32_t *)cur_addr != word)
        {
            ret = -9;
            break;
        }
    }

    HAL_FLASH_Lock();
    __enable_irq();

    return ret;
}

/**
 * @brief 检查地址范围是否合法
 *
 * @param addr 起始地址
 * @param len  数据长度
 * 
 * @return true 合法，false 非法
 */
bool flash::check_addr(uint32_t addr, uint32_t len)
{
    if(addr < start_addr){return false;}
    if(len > end_addr - addr + 1){return false;}
    return true;
}
