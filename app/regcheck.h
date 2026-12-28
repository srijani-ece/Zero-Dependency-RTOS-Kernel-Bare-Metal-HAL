/* On-target proof that a context switch preserves R4-R12. */
#ifndef REGCHECK_H
#define REGCHECK_H

#include <stdint.h>

/* Fills R4-R12 with seed-derived values, spins, returns 0 if all survived. */
uint32_t reg_check(uint32_t seed, uint32_t loops);

#endif
