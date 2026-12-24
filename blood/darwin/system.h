#ifndef MACTOP_DARWIN_SYSTEM_H
#define MACTOP_DARWIN_SYSTEM_H

#include <stdint.h>

/* These records cross the Blood FFI; Darwin SDK structs stay in C. */
typedef struct {
    uint64_t memory_bytes;
    uint64_t page_bytes;
    uint32_t timebase_numerator;
    uint32_t timebase_denominator;
} MtHardware;

typedef struct {
    uint64_t at_ns;
    uint64_t internal_pages;
    uint64_t purgeable_pages;
    uint64_t compressor_pages;
    uint64_t external_pages;
    uint64_t free_pages;
    uint64_t speculative_pages;
    uint64_t swap_ins;
    uint64_t swap_outs;
    uint64_t swap_used_bytes;
    uint64_t swap_allocated_bytes;
    uint32_t pressure_level;
    uint32_t available_percent;
} MtVmCounters;

typedef struct {
    uint64_t started_seconds;
    uint64_t started_microseconds;
    uint64_t user_ticks;
    uint64_t system_ticks;
    uint64_t at_ns;
    uint64_t resident_bytes;
} MtProcessCounters;

#endif
