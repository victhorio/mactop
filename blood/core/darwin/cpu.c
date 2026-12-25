#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#if !defined(__arm64__)
#error "mactop's native sampler requires macOS on Apple Silicon"
#endif

/* IOReport signatures and discovery follow the macmon research in THIRD_PARTY_NOTICES.md. */
extern CFDictionaryRef IOReportCopyChannelsInGroup(CFStringRef, CFStringRef, uint64_t,
                                                    uint64_t, uint64_t);
extern CFTypeRef IOReportCreateSubscription(CFAllocatorRef, CFMutableDictionaryRef,
                                             CFMutableDictionaryRef *, uint64_t, CFTypeRef);
extern CFDictionaryRef IOReportCreateSamples(CFTypeRef, CFMutableDictionaryRef, CFTypeRef);
extern CFDictionaryRef IOReportCreateSamplesDelta(CFDictionaryRef, CFDictionaryRef, CFTypeRef);
extern CFStringRef IOReportChannelGetChannelName(CFDictionaryRef);
extern int32_t IOReportStateGetCount(CFDictionaryRef);
extern CFStringRef IOReportStateGetNameForIndex(CFDictionaryRef, int32_t);
extern int64_t IOReportStateGetResidency(CFDictionaryRef, int32_t);

typedef struct {
    CFTypeRef subscription;
    CFMutableDictionaryRef subscribed;
    CFDictionaryRef previous;
    CFDictionaryRef delta;
    CFArrayRef channels; /* Borrowed from delta. */
} MtCpu;

static void release(CFTypeRef value) {
    if (value) {
        CFRelease(value);
    }
}

static CFArrayRef channel_array(CFDictionaryRef dictionary) {
    if (!dictionary || CFGetTypeID(dictionary) != CFDictionaryGetTypeID()) {
        return NULL;
    }
    CFTypeRef channels = CFDictionaryGetValue(dictionary, CFSTR("IOReportChannels"));
    return channels && CFGetTypeID(channels) == CFArrayGetTypeID() ? channels : NULL;
}

static CFDictionaryRef channel_at(MtCpu *cpu, uint32_t index) {
    if (!cpu->channels || index >= (uint64_t)CFArrayGetCount(cpu->channels)) {
        return NULL;
    }
    CFTypeRef channel = CFArrayGetValueAtIndex(cpu->channels, index);
    return channel && CFGetTypeID(channel) == CFDictionaryGetTypeID() ? channel : NULL;
}

static int32_t text_bytes(CFStringRef text, uint8_t *out, size_t capacity) {
    if (!text || CFGetTypeID(text) != CFStringGetTypeID() || capacity == 0 ||
        !CFStringGetCString(text, (char *)out, (CFIndex)capacity, kCFStringEncodingUTF8)) {
        return -EIO;
    }
    return (int32_t)strlen((const char *)out);
}

void mt_cpu_release_delta(MtCpu *cpu) {
    release(cpu->delta);
    cpu->delta = NULL;
    cpu->channels = NULL;
}

void mt_cpu_close(MtCpu *cpu) {
    mt_cpu_release_delta(cpu);
    release(cpu->previous);
    release(cpu->subscribed);
    release(cpu->subscription);
    free(cpu);
}

MtCpu *mt_cpu_open(void) {
    CFDictionaryRef available = IOReportCopyChannelsInGroup(
        CFSTR("CPU Stats"), CFSTR("CPU Core Performance States"), 0, 0, 0);
    CFArrayRef channels = channel_array(available);
    if (!channels || CFArrayGetCount(channels) == 0) {
        release(available);
        return NULL;
    }
    CFMutableDictionaryRef requested = CFDictionaryCreateMutableCopy(NULL, 0, available);
    CFRelease(available);
    if (!requested) {
        return NULL;
    }
    MtCpu *cpu = calloc(1, sizeof(*cpu));
    if (cpu) {
        cpu->subscription = IOReportCreateSubscription(NULL, requested, &cpu->subscribed, 0, NULL);
    }
    CFRelease(requested);
    if (cpu && (!cpu->subscription || !cpu->subscribed)) {
        mt_cpu_close(cpu);
        return NULL;
    }
    return cpu;
}

/* The first capture primes the baseline; later captures return the channel count. */
int32_t mt_cpu_capture(MtCpu *cpu) {
    mt_cpu_release_delta(cpu);
    CFDictionaryRef current = IOReportCreateSamples(cpu->subscription, cpu->subscribed, NULL);
    if (!current) {
        return -EIO;
    }
    if (!cpu->previous) {
        cpu->previous = current;
        return 0;
    }
    cpu->delta = IOReportCreateSamplesDelta(cpu->previous, current, NULL);
    CFRelease(cpu->previous);
    cpu->previous = current;
    cpu->channels = channel_array(cpu->delta);
    if (!cpu->channels) {
        return -EIO;
    }
    CFIndex count = CFArrayGetCount(cpu->channels);
    return count > 0 && count <= INT32_MAX ? (int32_t)count : -EIO;
}

int32_t mt_cpu_channel_name(MtCpu *cpu, uint32_t index, uint8_t *out, size_t capacity) {
    CFDictionaryRef channel = channel_at(cpu, index);
    return channel ? text_bytes(IOReportChannelGetChannelName(channel), out, capacity) : -EIO;
}

int32_t mt_cpu_state_count(MtCpu *cpu, uint32_t index) {
    CFDictionaryRef channel = channel_at(cpu, index);
    return channel ? IOReportStateGetCount(channel) : -EIO;
}

int32_t mt_cpu_state_name(MtCpu *cpu, uint32_t index, int32_t state, uint8_t *out,
                          size_t capacity) {
    CFDictionaryRef channel = channel_at(cpu, index);
    return channel ? text_bytes(IOReportStateGetNameForIndex(channel, state), out, capacity) : -EIO;
}

int64_t mt_cpu_residency(MtCpu *cpu, uint32_t index, int32_t state) {
    CFDictionaryRef channel = channel_at(cpu, index);
    return channel ? IOReportStateGetResidency(channel, state) : -1;
}

uint32_t mt_registry_open(void) {
    CFMutableDictionaryRef matching = IOServiceMatching("AppleARMIODevice");
    io_iterator_t iterator = IO_OBJECT_NULL;
    if (!matching || IOServiceGetMatchingServices(kIOMainPortDefault, matching, &iterator) != KERN_SUCCESS) {
        return IO_OBJECT_NULL;
    }
    return iterator;
}

void mt_registry_release(uint32_t object) {
    IOObjectRelease(object);
}

uint32_t mt_registry_next(uint32_t iterator) {
    io_registry_entry_t entry;
    while ((entry = IOIteratorNext(iterator)) != IO_OBJECT_NULL) {
        io_name_t name;
        if (IORegistryEntryGetName(entry, name) == KERN_SUCCESS &&
            (strcmp(name, "pmgr") == 0 || strcmp(name, "pmgr-child") == 0)) {
            return entry;
        }
        IOObjectRelease(entry);
    }
    return IO_OBJECT_NULL;
}

int32_t mt_property_bytes(uint32_t entry, const char *name, uint8_t *out, size_t capacity) {
    CFStringRef key = CFStringCreateWithCString(NULL, name, kCFStringEncodingUTF8);
    if (!key) {
        return -EIO;
    }
    CFTypeRef value = IORegistryEntryCreateCFProperty(entry, key, NULL, 0);
    CFRelease(key);
    if (!value) {
        return 0;
    }
    if (CFGetTypeID(value) != CFDataGetTypeID()) {
        CFRelease(value);
        return -EIO;
    }
    CFIndex length = CFDataGetLength(value);
    if (length < 0 || (uint64_t)length > capacity || length > INT32_MAX) {
        CFRelease(value);
        return -EOVERFLOW;
    }
    if (length > 0) {
        CFDataGetBytes(value, CFRangeMake(0, length), out);
    }
    CFRelease(value);
    return (int32_t)length;
}
