#ifndef IAP_H
#define IAP_H

#include "stm32f4xx_hal.h"

class iap
{
    public:
        static iap &instance();

    public:
        bool jump_to_app();

    private:
        iap() = default;
        iap(const iap &) = delete;
        iap& operator=(const iap &) = delete;
};

#endif
