/*
 * Watchdog hook interface. No watchdog registers are programmed: the weak
 * defaults do nothing. A board overrides both with strong definitions.
 */
#ifndef WATCHDOG_H
#define WATCHDOG_H

#include <stdint.h>

void wdt_init(uint32_t timeout_ms);
void wdt_kick(void);             /* called from the idle task */

#endif
