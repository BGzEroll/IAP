#ifndef FLASH_H
#define FLASH_H

#include "stm32f4xx_hal.h"

class flash
{
    public:
        flash(uint32_t start_addr, uint32_t end_addr, uint32_t size, uint32_t bank, uint32_t sector);

    public:
        bool erase();
        void read(uint32_t addr, uint8_t *data, uint32_t len);
        int8_t write(uint32_t addr, const uint8_t *data, uint32_t len);

    private:
        bool check_addr(uint32_t addr, uint32_t len);

    private:
        bool is_init = false;
        uint32_t start_addr;
        uint32_t end_addr;
        uint32_t size;
        uint32_t bank;
        uint32_t sector;
};

#endif
