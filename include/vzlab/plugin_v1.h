#ifndef VZLAB_PLUGIN_V1_H
#define VZLAB_PLUGIN_V1_H
/* Provisional fresh ABI: no byte-compatibility claim with the unavailable
 * historical candidate. Local 64-bit little-endian native ABI, never IPC. */
#include <stddef.h>
#include <stdint.h>
#if UINTPTR_MAX != UINT64_MAX
#error "vzlab v1 requires 64-bit pointers"
#endif
#if !defined(__BYTE_ORDER__) || __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "vzlab v1 requires a little-endian host"
#endif
#ifdef __cplusplus
extern "C" {
#define VZLAB_ASSERT(c, m) static_assert(c, m)
#else
#define VZLAB_ASSERT(c, m) _Static_assert(c, m)
#endif
#if defined(__GNUC__)
#define VZLAB_EXPORT __attribute__((visibility("default")))
#else
#define VZLAB_EXPORT
#endif

typedef int32_t vzlab_status;
enum {
    VZLAB_OK = 0, VZLAB_E_ABI = -1, VZLAB_E_ARGUMENT = -2,
    VZLAB_E_STATE = -3, VZLAB_E_HANDLE = -4, VZLAB_E_STALE = -5,
    VZLAB_E_OWNER = -6, VZLAB_E_RIGHTS = -7, VZLAB_E_WIDTH = -8,
    VZLAB_E_CAPACITY = -9, VZLAB_E_NOT_FOUND = -10, VZLAB_E_PLUGIN = -11
};
enum { VZLAB_READ = 1, VZLAB_SUBSCRIBE = 2, VZLAB_DRIVE = 4 };
enum { VZLAB_PUSH_PULL = 0, VZLAB_OPEN_DRAIN = 1 };
enum { VZLAB_EVENT_PIN = 1, VZLAB_EVENT_TIMER = 2 };
typedef uint64_t vzlab_pin;
typedef uint64_t vzlab_driver;

typedef struct vzlab_header {
    uint32_t abi_major, abi_minor, struct_bytes, flags;
} vzlab_header;
/* Canonical masks: bits/X/Z disjoint, no bits outside width (1..64).
 * reserved must be zero. Z releases a contribution; X is never a wildcard. */
typedef struct vzlab_logic64 {
    uint64_t bits, x_mask, z_mask;
    uint32_t width, reserved;
} vzlab_logic64;
typedef union vzlab_value {
    vzlab_logic64 logic;
    uint64_t u64;
    int64_t i64;
    double f64;
    uint64_t words[4];
    uint8_t bytes[32];
} vzlab_value;
typedef struct vzlab_event {
    uint64_t time_ps, local_delta, sequence, target;
    uint32_t kind, flags;
    uint64_t cookie;
    vzlab_value value;
} vzlab_event;
typedef struct vzlab_message {
    uint32_t type, flags;
    uint64_t cookie;
    vzlab_value value;
} vzlab_message;
typedef struct vzlab_batch_v1 {
    vzlab_header header;
    const void* events; /* Borrowed; 8-byte aligned, stride multiple of 8. */
    uint32_t count, stride;
} vzlab_batch_v1;
typedef struct vzlab_instance_v1 {
    vzlab_header header;
    uint64_t instance_id;
    const char* configuration; /* Borrowed only during create. */
} vzlab_instance_v1;

/* Host table/context is borrowed until destroy returns. All service calls are
 * owner-thread and callback-only. Resolve/bind are connect-only; other services
 * are reset/start/dispatch-only. Handles are opaque, instance/rights/generation
 * checked, never pointers and never persistent across a process restart.
 * Services never throw. On failure, output arguments and staged state are
 * unchanged. Accepted effects have reserved capacity to commit on callback OK.
 * read sees a committed delta-boundary snapshot, never staged future drives.
 * timer_set uses a relative ps delay and replaces that instance's cookie; zero
 * delay is deferred. Timers at clock-edge timestamps have post-edge admission.
 * publish is bounded inline headless telemetry; no UI/IPC or bulk extension. */
typedef struct vzlab_host_v1 {
    vzlab_header header;
    void* context;
    vzlab_status (*resolve)(void*, const char*, uint32_t, uint32_t, vzlab_pin*);
    vzlab_status (*bind)(void*, const char*, uint32_t, uint32_t, vzlab_driver*);
    vzlab_status (*read)(void*, vzlab_pin, vzlab_logic64*);
    vzlab_status (*drive)(void*, vzlab_driver, const vzlab_logic64*);
    vzlab_status (*timer_set)(void*, uint64_t cookie, uint64_t delay_ps);
    vzlab_status (*timer_cancel)(void*, uint64_t cookie);
    vzlab_status (*publish)(void*, const vzlab_message*);
    const void* (*extension)(void*, const char*); /* Optional, absent => NULL. */
} vzlab_host_v1;

/* Tables/strings are library-owned immutable storage, borrowed for process
 * lifetime. Check header before required prefix; append-only minor revisions
 * may be accepted when that prefix exists. Optional extension tail is size
 * checked. create owns *out on OK; on failure *out must remain NULL.
 * connect failure rolls back bindings/rights and leaves state destroyable.
 * reset/start occur with RTL reset asserted, before normal clock progression.
 * Any non-OK lifecycle/dispatch result rejects its complete staged transaction.
 * Dispatch failure faults the session; no retry or private-state rollback.
 * stop is teardown, not sc_stop: no service effects, exactly once after successful
 * connect (including cold-setup failure), then destroy. No exceptions, kernel,
 * rendering or C++ objects cross this interface. Replacement is a cold process
 * restart; no correctness depends on dlclose unmapping a library. */
typedef struct vzlab_plugin_v1 {
    vzlab_header header;
    const char* identity;
    vzlab_status (*create)(const vzlab_host_v1*, const vzlab_instance_v1*, void**);
    vzlab_status (*connect)(void*);
    vzlab_status (*reset)(void*);
    vzlab_status (*start)(void*);
    vzlab_status (*dispatch)(void*, const vzlab_batch_v1*);
    vzlab_status (*stop)(void*);
    void (*destroy)(void*);
    const void* (*extension)(const char*); /* Optional; discover/cache cold. */
} vzlab_plugin_v1;
typedef const vzlab_plugin_v1* (*vzlab_plugin_entry_fn)(void);
VZLAB_EXPORT const vzlab_plugin_v1* vzlab_plugin_entry_v1(void);
#define VZLAB_HEADER(type) {1, 0, (uint32_t)sizeof(type), 0}
#define VZLAB_PLUGIN_REQUIRED_BYTES ((uint32_t)offsetof(vzlab_plugin_v1, extension))
#define VZLAB_HOST_REQUIRED_BYTES ((uint32_t)offsetof(vzlab_host_v1, extension))

VZLAB_ASSERT(sizeof(vzlab_header) == 16, "ABI header layout");
VZLAB_ASSERT(sizeof(vzlab_logic64) == 32, "logic64 layout");
VZLAB_ASSERT(sizeof(vzlab_value) == 32, "inline value layout");
VZLAB_ASSERT(sizeof(vzlab_event) == 80, "inline event layout");
VZLAB_ASSERT(offsetof(vzlab_event, value) == 48, "event payload offset");
VZLAB_ASSERT(sizeof(vzlab_message) == 48, "inline message layout");
VZLAB_ASSERT(offsetof(vzlab_message, value) == 16, "message payload offset");
VZLAB_ASSERT(sizeof(vzlab_batch_v1) == 32, "batch layout");
VZLAB_ASSERT(sizeof(vzlab_instance_v1) == 32, "instance layout");
VZLAB_ASSERT(sizeof(vzlab_host_v1) == 88, "host table layout");
VZLAB_ASSERT(sizeof(vzlab_plugin_v1) == 88, "plugin table layout");
VZLAB_ASSERT(offsetof(vzlab_host_v1, resolve) == 24, "host prefix");
VZLAB_ASSERT(offsetof(vzlab_plugin_v1, create) == 24, "plugin prefix");
#ifdef __cplusplus
}
#endif
#undef VZLAB_ASSERT
#endif
