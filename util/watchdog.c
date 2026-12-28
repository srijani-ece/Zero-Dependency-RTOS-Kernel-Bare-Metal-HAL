#include "watchdog.h"

__attribute__((weak)) void wdt_init(uint32_t timeout_ms)
{
    (void)timeout_ms;
}

__attribute__((weak)) void wdt_kick(void)
{
}
