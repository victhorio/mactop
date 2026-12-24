#include "system.h"

#include <errno.h>
#include <libproc.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/sysctl.h>
#include <time.h>
#include <unistd.h>

/* Zero is success for fixed-size reads. Byte and PID counts use negative errno. */
static int32_t system_error(void) {
    return errno == 0 ? EIO : errno;
}

static int32_t sysctl_exact(const char *name, void *out, size_t size) {
    size_t actual = size;
    if (sysctlbyname(name, out, &actual, NULL, 0) != 0) {
        return system_error();
    }
    return actual == size ? 0 : EIO;
}

int32_t mt_sysctl_u32(const char *name, uint32_t *out) {
    return sysctl_exact(name, out, sizeof(*out));
}

int32_t mt_sysctl_text(const char *name, uint8_t *out, size_t capacity) {
    size_t size = capacity;
    if (sysctlbyname(name, out, &size, NULL, 0) != 0) {
        return -system_error();
    }
    if (size == 0 || size > capacity || out[size - 1] != 0) {
        return -EIO;
    }
    return (int32_t)(size - 1);
}

int32_t mt_hardware(MtHardware *out) {
    int32_t status = sysctl_exact("hw.memsize", &out->memory_bytes, sizeof(out->memory_bytes));
    if (status != 0) {
        return status;
    }
    errno = 0;
    long page_bytes = sysconf(_SC_PAGESIZE);
    if (page_bytes <= 0) {
        return system_error();
    }
    mach_timebase_info_data_t timebase;
    if (mach_timebase_info(&timebase) != KERN_SUCCESS ||
        timebase.numer == 0 || timebase.denom == 0 || out->memory_bytes == 0) {
        return EIO;
    }
    out->page_bytes = (uint64_t)page_bytes;
    out->timebase_numerator = timebase.numer;
    out->timebase_denominator = timebase.denom;
    return 0;
}

uint32_t mt_host_open(void) {
    return mach_host_self();
}

void mt_host_close(uint32_t host) {
    mach_port_deallocate(mach_task_self(), host);
}

uint64_t mt_uptime_ns(void) {
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
}

int32_t mt_vm(uint32_t host, MtVmCounters *out) {
    vm_statistics64_data_t vm = {0};
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    kern_return_t result = host_statistics64(host, HOST_VM_INFO64, (host_info64_t)&vm, &count);
    size_t required = offsetof(vm_statistics64_data_t, internal_page_count)
                    + sizeof(vm.internal_page_count);
    if (result != KERN_SUCCESS || (size_t)count * sizeof(integer_t) < required) {
        return EIO;
    }
    out->at_ns = mt_uptime_ns();
    struct xsw_usage swap;
    int32_t status = sysctl_exact("vm.swapusage", &swap, sizeof(swap));
    if (status != 0) {
        return status;
    }
    status = mt_sysctl_u32("kern.memorystatus_vm_pressure_level", &out->pressure_level);
    if (status != 0) {
        return status;
    }
    status = mt_sysctl_u32("kern.memorystatus_level", &out->available_percent);
    if (status != 0) {
        return status;
    }
    out->internal_pages = vm.internal_page_count;
    out->purgeable_pages = vm.purgeable_count;
    out->compressor_pages = vm.compressor_page_count;
    out->external_pages = vm.external_page_count;
    out->free_pages = vm.free_count;
    out->speculative_pages = vm.speculative_count;
    out->swap_ins = vm.swapins;
    out->swap_outs = vm.swapouts;
    out->swap_used_bytes = swap.xsu_used;
    out->swap_allocated_bytes = swap.xsu_total;
    return 0;
}

int32_t mt_list_pids(int32_t *out, size_t capacity) {
    if (capacity > INT32_MAX / sizeof(*out)) {
        return -EOVERFLOW;
    }
    errno = 0;
    int count = proc_listallpids(capacity == 0 ? NULL : out, (int)(capacity * sizeof(*out)));
    return count > 0 ? count : -system_error();
}

int32_t mt_process(int32_t pid, MtProcessCounters *out, uint8_t *name, size_t capacity) {
    struct proc_taskallinfo info;
    if (proc_pidinfo(pid, PROC_PIDTASKALLINFO, 0, &info, sizeof(info)) != sizeof(info)) {
        return -1; /* An exited or inaccessible process is omitted. */
    }
    out->at_ns = mt_uptime_ns();
    out->started_seconds = info.pbsd.pbi_start_tvsec;
    out->started_microseconds = info.pbsd.pbi_start_tvusec;
    out->user_ticks = info.ptinfo.pti_total_user;
    out->system_ticks = info.ptinfo.pti_total_system;
    out->resident_bytes = info.ptinfo.pti_resident_size;
    if (capacity == 0) {
        return 0; /* Only cumulative counters are needed for the baseline. */
    }

    const char *source = info.pbsd.pbi_name;
    size_t limit = sizeof(info.pbsd.pbi_name);
    if (source[0] == '\0') {
        source = info.pbsd.pbi_comm;
        limit = sizeof(info.pbsd.pbi_comm);
    }
    size_t len = strnlen(source, limit);
    if (len > capacity) {
        return -2;
    }
    memcpy(name, source, len);
    return (int32_t)len;
}

int32_t mt_write_sample(const uint8_t *bytes, size_t size) {
    /* This entry is used only by the CLI, which treats an early pipe close as success. */
    if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        return system_error();
    }
    while (size > 0) {
        ssize_t written = write(STDOUT_FILENO, bytes, size);
        if (written < 0) {
            int32_t status = system_error();
            if (status == EINTR) {
                continue;
            }
            return status == EPIPE ? 0 : status;
        }
        if (written == 0) {
            return EIO;
        }
        bytes += written;
        size -= (size_t)written;
    }
    return 0;
}
