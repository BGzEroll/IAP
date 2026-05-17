#ifndef IAP_H
#define IAP_H

#include "stm32f4xx_hal.h"

class iap
{
    public:
        static iap &instance();

    public:
        void iap_proc(uint32_t period);

    private:
        bool app_exists();
        bool upgrade();
        bool jump_to_app();
        bool flash_erase_sector(uint32_t sector);
        bool flash_write_byte(uint32_t addr, uint8_t byte);
        bool erase_app_sectors();
        uint8_t hex2byte(const char *hex);
        bool parse_hex_line(char *line, uint8_t *data,
                                   uint32_t &out_addr, uint8_t &out_len,
                                   uint8_t &out_type, uint32_t &io_ext);
        bool wait_hex_line(char *buf, uint32_t size, uint32_t timeout_ms);

    private:
        iap() = default;
        iap(const iap &) = delete;
        iap &operator=(const iap &) = delete;

    private:
        uint32_t elapsed = 0;       // 累计耗时
        uint32_t dot_cnt = 0;       // 连续 "." 计数
        bool done = false;      // 升级完成标志
};

#endif
