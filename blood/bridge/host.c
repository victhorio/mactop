#include "../../macos/Sources/CMactop/include/mactop.h"
#include "blood-exports.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

struct MactopHandle {
    uint64_t state;
    uint8_t demo;
    pthread_t worker;
    pthread_mutex_t startup;
    pthread_cond_t changed;
    bool ready;
    bool initial_taken;
    atomic_bool finished;

    // The borrowed ABI arrays and strings all point into this reusable buffer.
    MactopSnapshot snapshot;
    uint8_t *storage;
    size_t capacity;
    double *next_core;
    uint8_t *next_name;
    char error[1024];
};

static void copy_error(char *out, size_t capacity, const uint8_t *text, size_t length) {
    if (out == NULL || capacity == 0) {
        return;
    }
    if (length >= capacity) {
        size_t end = capacity - 1;
        while (end > 0 && (text[end] & 0xc0) == 0x80) {
            --end;
        }
        length = end;
    }
    for (size_t i = 0; i < length; ++i) {
        out[i] = text[i] == 0 ? '?' : (char)text[i];
    }
    out[length] = 0;
}

void mt_bridge_error(uint64_t opaque, const uint8_t *text, size_t length) {
    MactopHandle *handle = (MactopHandle *)(uintptr_t)opaque;
    copy_error(handle->error, sizeof(handle->error), text, length);
}

static void set_error(MactopHandle *handle, const char *text) {
    copy_error(handle->error, sizeof(handle->error), (const uint8_t *)text, strlen(text));
}

static int32_t check_call(MactopHandle *handle, int32_t result, const char *fallback) {
    if (blood_last_trap_code() != 0) {
        const char *message = blood_last_trap_msg();
        set_error(handle, message && *message ? message : fallback);
        return -1;
    }
    if (result < 0 && !handle->error[0]) {
        set_error(handle, fallback);
    }
    return result;
}

void mt_bridge_ready(uint64_t opaque) {
    MactopHandle *handle = (MactopHandle *)(uintptr_t)opaque;
    pthread_mutex_lock(&handle->startup);
    if (!handle->ready) {
        handle->ready = true;
        pthread_cond_signal(&handle->changed);
        // Let start retain the first result before the latest-only slot can replace it.
        while (!handle->initial_taken) {
            pthread_cond_wait(&handle->changed, &handle->startup);
        }
    }
    pthread_mutex_unlock(&handle->startup);
}

static void *collect(void *arg) {
    MactopHandle *handle = arg;
    if (blood_thread_enter() == 0) {
        mt_blood_run(handle->state, (uintptr_t)handle, handle->demo);
        blood_thread_leave();
    }
    pthread_mutex_lock(&handle->startup);
    atomic_store(&handle->finished, true);
    pthread_cond_signal(&handle->changed);
    pthread_mutex_unlock(&handle->startup);
    return NULL;
}

static void free_handle(MactopHandle *handle) {
    pthread_cond_destroy(&handle->changed);
    pthread_mutex_destroy(&handle->startup);
    free(handle->storage);
    free(handle);
}

static MactopHandle *new_handle(uint8_t demo) {
    MactopHandle *handle = calloc(1, sizeof(*handle));
    if (!handle) {
        return NULL;
    }
    if (pthread_mutex_init(&handle->startup, NULL) != 0) {
        free(handle);
        return NULL;
    }
    if (pthread_cond_init(&handle->changed, NULL) != 0) {
        pthread_mutex_destroy(&handle->startup);
        free(handle);
        return NULL;
    }
    atomic_init(&handle->finished, false);
    handle->demo = demo;
    return handle;
}

MactopHandle *mactop_start(uint8_t demo, char *error, size_t error_capacity) {
    const char *startup_error = "cannot start the Blood sampler";
    copy_error(error, error_capacity, NULL, 0);
    MactopHandle *handle = new_handle(demo);
    if (!handle || blood_thread_enter() != 0) {
        if (handle) {
            free_handle(handle);
        }
        copy_error(error, error_capacity, (const uint8_t *)startup_error, strlen(startup_error));
        return NULL;
    }

    handle->state = mt_blood_create();
    if (blood_last_trap_code() != 0 || !handle->state ||
        pthread_create(&handle->worker, NULL, collect, handle) != 0) {
        if (handle->state) {
            mt_blood_destroy(handle->state);
        }
        blood_thread_leave();
        free_handle(handle);
        copy_error(error, error_capacity, (const uint8_t *)startup_error, strlen(startup_error));
        return NULL;
    }

    pthread_mutex_lock(&handle->startup);
    while (!handle->ready && !atomic_load(&handle->finished)) {
        pthread_cond_wait(&handle->changed, &handle->startup);
    }
    int32_t status = -1;
    if (handle->ready) {
        status = mt_blood_prime(handle->state, (uintptr_t)handle);
        status = check_call(handle, status, startup_error);
    } else {
        set_error(handle, startup_error);
    }
    handle->initial_taken = true;
    pthread_cond_signal(&handle->changed);
    pthread_mutex_unlock(&handle->startup);
    blood_thread_leave();
    if (status != 1) {
        copy_error(error, error_capacity, (const uint8_t *)handle->error, strlen(handle->error));
        mactop_destroy(handle);
        return NULL;
    }
    return handle;
}

int32_t mactop_poll(MactopHandle *handle, MactopSnapshot *out) {
    if (!handle) {
        return -1;
    }
    handle->error[0] = 0;
    if (!out) {
        set_error(handle, "snapshot output pointer is null");
        return -1;
    }
    if (atomic_load(&handle->finished)) {
        set_error(handle, "sampling worker stopped unexpectedly");
        return -1;
    }
    if (blood_thread_enter() != 0) {
        set_error(handle, "cannot enter the Blood runtime");
        return -1;
    }
    int32_t status = mt_blood_poll(handle->state, (uintptr_t)handle);
    status = check_call(handle, status, "cannot read the latest sample");
    blood_thread_leave();
    if (status == 1) {
        *out = handle->snapshot;
    }
    return status;
}

int32_t mactop_set_interval(MactopHandle *handle, uint32_t interval_milliseconds) {
    if (!handle) {
        return -1;
    }
    handle->error[0] = 0;
    if (atomic_load(&handle->finished)) {
        set_error(handle, "sampling worker stopped unexpectedly");
        return -1;
    }
    if (blood_thread_enter() != 0) {
        set_error(handle, "cannot enter the Blood runtime");
        return -1;
    }
    int32_t status = mt_blood_set_rate(handle->state, interval_milliseconds);
    status = check_call(handle, status, "unsupported sampling interval");
    blood_thread_leave();
    return status;
}

const char *mactop_last_error(const MactopHandle *handle) {
    return handle ? handle->error : "invalid mactop handle";
}

void mactop_destroy(MactopHandle *handle) {
    if (!handle) {
        return;
    }
    // Neither entry allocates; use the runtime's foreign-thread entry wrappers
    // even if installing a thread-exit hook is unavailable.
    bool entered = blood_thread_enter() == 0;
    mt_blood_stop(handle->state);
    pthread_join(handle->worker, NULL);
    mt_blood_destroy(handle->state);
    if (entered) {
        blood_thread_leave();
    }
    free_handle(handle);
}

static MactopString copy_name(MactopHandle *handle, const uint8_t *name, size_t length) {
    if (!length) {
        return (MactopString){0};
    }
    MactopString value = {.data = handle->next_name, .len = length};
    memcpy(handle->next_name, name, length);
    handle->next_name += length;
    return value;
}

bool mt_bridge_prepare(uint64_t opaque, const MactopMemory *memory, const uint8_t *machine,
                       size_t machine_len, size_t tiers, size_t processes, size_t cores,
                       size_t text, double time_seconds, uint64_t sequence,
                       uint8_t reset, uint8_t delayed) {
    MactopHandle *handle = (MactopHandle *)(uintptr_t)opaque;
    size_t tier_bytes, process_bytes, core_bytes, size;
    if (__builtin_mul_overflow(tiers, sizeof(MactopCpuTier), &tier_bytes) ||
        __builtin_mul_overflow(processes, sizeof(MactopProcess), &process_bytes) ||
        __builtin_mul_overflow(cores, sizeof(double), &core_bytes) ||
        __builtin_add_overflow(tier_bytes, process_bytes, &size) ||
        __builtin_add_overflow(size, core_bytes, &size) ||
        __builtin_add_overflow(size, text, &size)) {
        set_error(handle, "snapshot is too large");
        return false;
    }
    if (size > handle->capacity || !handle->storage) {
        uint8_t *storage = realloc(handle->storage, size ? size : 1);
        if (!storage) {
            set_error(handle, "cannot allocate snapshot storage");
            return false;
        }
        handle->storage = storage;
        handle->capacity = size;
    }
    _Static_assert(sizeof(MactopCpuTier) % _Alignof(MactopProcess) == 0 &&
                   sizeof(MactopProcess) % _Alignof(double) == 0 &&
                   sizeof(MactopCpuTier) % _Alignof(double) == 0, "snapshot storage alignment");
    handle->next_core = (double *)(handle->storage + tier_bytes + process_bytes);
    handle->next_name = handle->storage + tier_bytes + process_bytes + core_bytes;
    handle->snapshot = (MactopSnapshot){
        .machine = copy_name(handle, machine, machine_len),
        .tiers = tiers ? (MactopCpuTier *)handle->storage : NULL,
        .tier_count = tiers,
        .memory = *memory,
        .processes = processes ? (MactopProcess *)(handle->storage + tier_bytes) : NULL,
        .process_count = processes,
        .time_seconds = time_seconds,
        .sequence = sequence,
        .reset = reset,
        .delayed = delayed,
    };
    return true;
}

void mt_bridge_tier(uint64_t opaque, size_t index, uint32_t kind, const double *cores,
                    size_t count, double clock, double max_clock) {
    MactopHandle *handle = (MactopHandle *)(uintptr_t)opaque;
    MactopCpuTier *tiers = (MactopCpuTier *)handle->storage;
    tiers[index] = (MactopCpuTier){
        .kind = kind, .cores = count ? handle->next_core : NULL, .core_count = count,
        .frequency_ghz = clock, .max_frequency_ghz = max_clock,
    };
    if (count) {
        memcpy(handle->next_core, cores, count * sizeof(*cores));
        handle->next_core += count;
    }
}

void mt_bridge_process(uint64_t opaque, size_t index, uint32_t pid, const uint8_t *name,
                       size_t name_len, double cpu_percent, uint64_t bytes) {
    MactopHandle *handle = (MactopHandle *)(uintptr_t)opaque;
    MactopProcess *processes = (MactopProcess *)(handle->storage +
        handle->snapshot.tier_count * sizeof(MactopCpuTier));
    processes[index] = (MactopProcess){
        .pid = pid, .name = copy_name(handle, name, name_len),
        .cpu_percent = cpu_percent, .resident_bytes = bytes,
    };
}
