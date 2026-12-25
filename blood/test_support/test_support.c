#include "../core/darwin/system.h"

#include <sys/resource.h>

void mt_test_counter_layout(MtHardware *hardware, MtVmCounters *vm, MtProcessCounters *process) {
    *hardware = (MtHardware){
        .memory_bytes = 1001, .page_bytes = 1002,
        .timebase_numerator = 1003, .timebase_denominator = 1004,
    };
    *vm = (MtVmCounters){
        .at_ns = 2001,
        .internal_pages = 2002, .purgeable_pages = 2003, .compressor_pages = 2004,
        .external_pages = 2005, .free_pages = 2006, .speculative_pages = 2007,
        .swap_ins = 2008, .swap_outs = 2009, .swap_used_bytes = 2010, .swap_allocated_bytes = 2011,
        .pressure_level = 2012, .available_percent = 2013,
    };
    *process = (MtProcessCounters){
        .started_seconds = 3001, .started_microseconds = 3002,
        .user_ticks = 3003, .system_ticks = 3004, .at_ns = 3005, .resident_bytes = 3006,
    };
}

/* Only referenced by the native tests. getrusage is independent of proc_pidinfo. */
int64_t mt_test_self_cpu_ns(void) {
    struct rusage usage;
    if (getrusage(RUSAGE_SELF, &usage) != 0) {
        return -1;
    }
    int64_t seconds = (int64_t)usage.ru_utime.tv_sec + usage.ru_stime.tv_sec;
    int64_t microseconds = (int64_t)usage.ru_utime.tv_usec + usage.ru_stime.tv_usec;
    return seconds * INT64_C(1000000000) + microseconds * INT64_C(1000);
}
