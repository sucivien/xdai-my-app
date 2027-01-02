#ifndef GGNEXT_PLUGIN_SDK_H
#define GGNEXT_PLUGIN_SDK_H

/*
 * ============================================================================
 *  GGNext Unified Native Plugin SDK (Single-Header Pure C99, ABI v4)
 * ============================================================================
 *  Self-contained single header consolidating:
 *    Section 1: Memory & Hardware Breakpoint Driver ABI (v1/v2)
 *    Section 2: Native Overlay Graphics Surface & Touch ABI (v1)
 *    Section 3: Unified Host API (v1-v4), Service Bus & `ggnext_plugin_main`
 *
 *  Drop this single file into any C / C++ / Rust (bindgen) / Zig plugin project.
 *  100% binary compatible with GGNext ABI v1, v2, v3, and v4.
 * ============================================================================
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Section 1: Pluggable Memory & Hardware Breakpoint Driver ABI
 * ============================================================================ */

#define GGNEXT_DRIVER_ABI_VERSION      1u
#define GGNEXT_DRIVER_ABI_VERSION_V2   2u
#define GGNEXT_HWBP_DRIVER_ABI_VERSION 1u

/** Capability bitmask advertised by a pluggable kernel/custom memory driver. */
typedef enum GGNextDriverCaps {
    GGNEXT_DRV_CAP_READ           = (1u << 0),
    GGNEXT_DRV_CAP_WRITE          = (1u << 1),
    GGNEXT_DRV_CAP_BATCH_IO       = (1u << 2),
    GGNEXT_DRV_CAP_FORCE_RO_WRITE = (1u << 3),
    GGNEXT_DRV_CAP_LIST_REGIONS   = (1u << 4),
    GGNEXT_DRV_CAP_MODULE_BASE    = (1u << 5),
    GGNEXT_DRV_CAP_HW_BP          = (1u << 6),
    GGNEXT_DRV_CAP_BYPASS_PROCFS  = (1u << 7),
    GGNEXT_DRV_CAP_CHECK_PHYS     = (1u << 8),
    GGNEXT_DRV_CAP_ENUM_PIDS      = (1u << 9),
    GGNEXT_DRV_CAP_CONFIG         = (1u << 10),
    GGNEXT_DRV_CAP_HIDE_MODULE    = (1u << 11),
} GGNextDriverCaps;

/** Capability bitmask advertised by a pluggable kernel hardware breakpoint driver. */
typedef enum GGNextHwbpDriverCaps {
    GGNEXT_HWBP_CAP_READ        = (1u << 0),
    GGNEXT_HWBP_CAP_WRITE       = (1u << 1),
    GGNEXT_HWBP_CAP_RW          = (1u << 2),
    GGNEXT_HWBP_CAP_EXEC        = (1u << 3),
    GGNEXT_HWBP_CAP_SUSPEND     = (1u << 4),
    GGNEXT_HWBP_CAP_HOOK_PC     = (1u << 5),
    GGNEXT_HWBP_CAP_HIDE_MODULE = (1u << 6),
    GGNEXT_HWBP_CAP_CONFIG      = (1u << 7),
} GGNextHwbpDriverCaps;

/** Scattered batch I/O item passed between ProcIO and an external driver. */
typedef struct GGNextDriverBatchItem {
    uint64_t remote_addr;
    void*    local_buf;
    size_t   size;
    int32_t  status; /* 0 = OK, negative errno on failure */
} GGNextDriverBatchItem;

/**
 * Pluggable Memory Driver C ABI v1.
 *
 * A Root-daemon `.so` plugin (running as uid=0 inside libmem_engine_root.so) can
 * implement this vtable to adapt an existing third-party kernel driver into
 * GGNext's native memory engine (ProcIO / SearchEngine / MapsParser / ValueLocker):
 *   - Hidden procfs node protocol (e.g. `/proc/<auth_key>/<auth_key>`)
 *   - Character device `/dev/<name>` ioctl driver (LKM)
 *   - Custom syscall / KernelPatch (KPM) / eBPF / vendor debug bridge
 *
 * Return code convention for all I/O functions:
 *   0       : success
 *   -EPERM  : permission denied
 *   -ESRCH  : target process does not exist
 *   -EFAULT : unmapped / unreadable page
 *   -EINVAL : invalid arguments
 *   -ENOSYS : operation not supported by this driver
 */
typedef struct GGNextMemoryDriverV1 {
    uint32_t    abi_version;   /* GGNEXT_DRIVER_ABI_VERSION (1) or GGNEXT_DRIVER_ABI_VERSION_V2 (2) */
    uint32_t    struct_size;   /* sizeof(GGNextMemoryDriverV1) or sizeof(GGNextMemoryDriverV2) */
    const char* driver_id;     /* Unique stable ID, e.g. "rwprocmem33" */
    const char* display_name;  /* Human-readable title shown in UI */
    const char* description;   /* Short capability description */
    uint32_t    capabilities;  /* Bitmask of GGNextDriverCaps */
    void*       user_data;     /* Opaque driver context pointer */

    /**
     * Probe whether the backing kernel device/service is present and usable.
     * Writes an optional diagnostic string into diag_buf (may be NULL).
     * Returns 1 if available, 0 if unavailable.
     */
    int32_t (*probe)(void* user_data, char* diag_buf, size_t diag_cap);

    /** Attach driver to target PID. Returns 0 on success or negative errno. */
    int32_t (*attach)(void* user_data, int32_t pid);

    /** Detach driver from target PID (may be NULL). */
    void (*detach)(void* user_data, int32_t pid);

    /**
     * Read `size` bytes from target `pid` virtual address `remote_addr` into `local_buf`.
     * If `out_bytes_read` is non-NULL, driver should store actual bytes transferred.
     * Returns 0 on full read or negative errno.
     */
    int32_t (*read)(
        void*    user_data,
        int32_t  pid,
        uint64_t remote_addr,
        void*    local_buf,
        size_t   size,
        size_t*  out_bytes_read
    );

    /**
     * Write `size` bytes from `local_buf` into target `pid` virtual address `remote_addr`.
     * Returns 0 on success or negative errno.
     */
    int32_t (*write)(
        void*       user_data,
        int32_t     pid,
        uint64_t    remote_addr,
        const void* local_buf,
        size_t      size
    );

    /** Optional scattered batch read. Returns number of succeeded items or negative errno. */
    int32_t (*read_batch)(
        void*                  user_data,
        int32_t                pid,
        GGNextDriverBatchItem* items,
        size_t                 count
    );

    /** Optional scattered batch write. Returns number of succeeded items or negative errno. */
    int32_t (*write_batch)(
        void*                        user_data,
        int32_t                      pid,
        const GGNextDriverBatchItem* items,
        size_t                       count
    );

    /** Optional module base lookup via kernel VMA/task_struct walk. Returns 0 if not found. */
    uint64_t (*get_module_base)(void* user_data, int32_t pid, const char* module_name);

    /**
     * Optional kernel region listing as JSON array string written into out_json.
     * Each element: {"start":u64,"end":u64,"r":bool,"w":bool,"x":bool,"shared":bool,"path":"..."}
     * Returns bytes written (>=0) or negative errno.
     */
    int32_t (*list_regions_json)(void* user_data, int32_t pid, char* out_json, size_t cap);

    /** Optional cleanup hook invoked before the plugin `.so` is unloaded. */
    void (*destroy)(void* user_data);
} GGNextMemoryDriverV1;

/**
 * Pluggable Memory Driver C ABI v2 (binary-compatible superset of V1).
 *
 * Register by passing `&driver_v2.v1` with:
 *   driver_v2.v1.abi_version = GGNEXT_DRIVER_ABI_VERSION_V2;
 *   driver_v2.v1.struct_size = sizeof(GGNextMemoryDriverV2);
 */
typedef struct GGNextMemoryDriverV2 {
    GGNextMemoryDriverV1 v1;

    /**
     * Optional physical page residency check via kernel page table walk.
     * Returns 1 if `remote_addr` is mapped to physical RAM, 0 if unmapped/non-resident,
     * or negative errno if unsupported/error.
     */
    int32_t (*check_phys_addr)(void* user_data, int32_t pid, uint64_t remote_addr);

    /**
     * Optional procfs-bypass process liveness check.
     * Returns 1 if alive, 0 if dead, negative errno if unsupported.
     */
    int32_t (*is_process_alive)(void* user_data, int32_t pid);

    /**
     * Optional runtime JSON configuration update (e.g. auth key, node path, force R/W flags).
     * Returns 0 on success or negative errno.
     */
    int32_t (*configure_json)(void* user_data, const char* config_json, char* out_diag, size_t diag_cap);

    /**
     * Optional live driver diagnostic status JSON object written into out_json.
     * Returns bytes written (>=0) or negative errno.
     */
    int32_t (*get_status_json)(void* user_data, char* out_json, size_t cap);

    /**
     * Optional procfs-bypass PID enumeration.
     * Returns number of PIDs written (<= max_count), or negative errno.
     */
    int32_t (*enum_pids)(void* user_data, int32_t* out_pids, size_t max_count);
} GGNextMemoryDriverV2;

/**
 * Single hardware breakpoint hit snapshot returned by a kernel HWBP driver.
 * Layout covers ARM64 (x0..x30, sp, pc, pstate) and ARM32 (r0..r15 in regs[0..15]).
 */
typedef struct GGNextHwbpHitC {
    uint64_t tid;
    uint64_t hit_addr;
    uint64_t hit_time;
    uint64_t pc;
    uint64_t sp;
    uint64_t pstate;
    uint64_t regs[31]; /* ARM64: x0..x30 (x29=fp, x30=lr) */
    uint32_t is_32bit;
    uint32_t reserved;
} GGNextHwbpHitC;

/**
 * Pluggable Kernel Hardware Breakpoint Driver C ABI v1.
 *
 * Adapts an existing kernel HWBP driver (e.g. hwBreakpointProc / perf-bypass LKM)
 * directly into GGNext's native BreakpointManager (`BpMode::DRIVER`).
 *
 * bp_type matches mem_engine::BpType: 1=READ, 2=WRITE, 3=RW, 4=EXEC.
 * bp_size is watchpoint byte length: 1, 2, 4, or 8.
 */
typedef struct GGNextHwbpDriverV1 {
    uint32_t    abi_version;   /* Must be GGNEXT_HWBP_DRIVER_ABI_VERSION (1) */
    uint32_t    struct_size;   /* sizeof(GGNextHwbpDriverV1) */
    const char* driver_id;     /* Unique stable ID, e.g. "hwbreakpointproc" */
    const char* display_name;  /* Human-readable title shown in UI */
    const char* description;   /* Short capability description */
    uint32_t    capabilities;  /* Bitmask of GGNextHwbpDriverCaps */
    void*       user_data;     /* Opaque driver context pointer */

    /** Probe backing kernel HWBP driver availability. Returns 1 if ready, 0 otherwise. */
    int32_t (*probe)(void* user_data, char* diag_buf, size_t diag_cap);

    /** Optional CPU hardware breakpoint / watchpoint slot count queries. */
    int32_t (*get_num_brps)(void* user_data);
    int32_t (*get_num_wrps)(void* user_data);

    /**
     * Install a kernel hardware breakpoint on `pid` at `address`.
     * Returns an opaque non-zero handle on success, or 0 on failure (writing reason to err_buf).
     */
    uint64_t (*add_hwbp)(
        void*       user_data,
        int32_t     pid,
        uint64_t    address,
        int32_t     bp_type,
        int32_t     bp_size,
        char*       err_buf,
        size_t      err_cap
    );

    /** Uninstall a previously installed hardware breakpoint handle. Returns 0 on success. */
    int32_t (*remove_hwbp)(void* user_data, uint64_t hwbp_handle);

    /** Optional pause / resume hooks for an active hardware breakpoint handle. */
    int32_t (*suspend_hwbp)(void* user_data, uint64_t hwbp_handle);
    int32_t (*resume_hwbp)(void* user_data, uint64_t hwbp_handle);

    /**
     * Poll recorded hits for `hwbp_handle`.
     * Copies up to `max_hits` entries into `out_hits`, optionally stores driver's
     * cumulative total hit counter into `*out_total_count`.
     * Returns number of copied entries (>= 0) or negative errno.
     */
    int32_t (*poll_hits)(
        void*           user_data,
        uint64_t        hwbp_handle,
        GGNextHwbpHitC* out_hits,
        size_t          max_hits,
        uint64_t*       out_total_count
    );

    /** Optional runtime JSON configuration update (e.g. auth key, node path, hook PC). */
    int32_t (*configure_json)(void* user_data, const char* config_json, char* out_diag, size_t diag_cap);

    /** Optional live status JSON string written into out_json. */
    int32_t (*get_status_json)(void* user_data, char* out_json, size_t cap);

    /** Optional cleanup hook invoked before plugin `.so` unload. */
    void (*destroy)(void* user_data);
} GGNextHwbpDriverV1;

/** Host-provided driver registration table passed to `ggnext_register_memory_driver` / `ggnext_register_hwbp_driver`. */
typedef struct GGNextDriverRegistryV1 {
    uint32_t abi_version;
    uint32_t struct_size;
    void*    host_ctx;

    /** Register a memory driver (V1 or V2 via `&v2.v1`) owned by the currently loading plugin. Returns 0 on success. */
    int32_t (*register_driver)(void* host_ctx, const GGNextMemoryDriverV1* driver);

    /** Write a diagnostic log message to GGNext's plugin log stream. */
    void (*log_message)(void* host_ctx, int32_t level, const char* msg);

    /* ---- ABI v2 extensions (present when abi_version >= 2 && struct_size >= sizeof(GGNextDriverRegistryV1)) ---- */

    /** Register a kernel hardware breakpoint driver owned by the currently loading plugin. Returns 0 on success. */
    int32_t (*register_hwbp_driver)(void* host_ctx, const GGNextHwbpDriverV1* driver);
} GGNextDriverRegistryV1;

/**
 * Optional exported symbol in a Root-daemon `.so` plugin that registers one or more
 * custom kernel memory drivers (and/or HWBP drivers via registry->register_hwbp_driver):
 *   extern "C" int32_t ggnext_register_memory_driver(const GGNextDriverRegistryV1* registry);
 * Returns 0 on success.
 */
typedef int32_t (*GGNextRegisterDriverFn)(const GGNextDriverRegistryV1* registry);

/**
 * Optional dedicated exported symbol for registering kernel HWBP drivers:
 *   extern "C" int32_t ggnext_register_hwbp_driver(const GGNextDriverRegistryV1* registry);
 * Returns 0 on success.
 */
typedef int32_t (*GGNextRegisterHwbpDriverFn)(const GGNextDriverRegistryV1* registry);


/* ============================================================================
 * Section 2: Native Overlay Graphics Surface & Touch ABI
 * ============================================================================ */

#define GGNEXT_SURFACE_ABI_VERSION 1u

/** Touch action constants aligned with Android MotionEvent masked actions. */
typedef enum GGNextTouchAction {
    GGNEXT_TOUCH_DOWN         = 0,
    GGNEXT_TOUCH_UP           = 1,
    GGNEXT_TOUCH_MOVE         = 2,
    GGNEXT_TOUCH_CANCEL       = 3,
    GGNEXT_TOUCH_POINTER_DOWN = 5,
    GGNEXT_TOUCH_POINTER_UP   = 6,
    GGNEXT_TOUCH_HOVER_MOVE   = 7,
    GGNEXT_TOUCH_SCROLL       = 8,
} GGNextTouchAction;

/** Overlay surface creation flags. */
typedef enum GGNextSurfaceFlags {
    GGNEXT_SURFACE_FLAG_NONE           = 0u,
    GGNEXT_SURFACE_FLAG_FULLSCREEN     = (1u << 0), /* Match display bounds (width/height ignored if 0) */
    GGNEXT_SURFACE_FLAG_TOUCHABLE      = (1u << 1), /* Start touchable (default: pass-through until enabled) */
    GGNEXT_SURFACE_FLAG_SECURE         = (1u << 2), /* FLAG_SECURE where supported */
    GGNEXT_SURFACE_FLAG_HARDWARE_ACCEL = (1u << 3), /* Prefer hardware-accelerated SurfaceView for GLES/Vulkan */
    GGNEXT_SURFACE_FLAG_TOUCH_ONLY     = (1u << 4), /* No render TextureView; hosts only selective touch catcher regions */
} GGNextSurfaceFlags;

/** Normalized touch/pointer input event forwarded from the host overlay SurfaceView. */
typedef struct GGNextTouchEvent {
    int32_t action;        /* GGNextTouchAction */
    int32_t pointer_id;    /* Active pointer ID */
    float   x;             /* Surface-local X in pixels */
    float   y;             /* Surface-local Y in pixels */
    float   pressure;      /* 0.0 .. 1.0 */
    float   scroll_x;      /* Horizontal wheel delta (for GGNEXT_TOUCH_SCROLL) */
    float   scroll_y;      /* Vertical wheel delta (for GGNEXT_TOUCH_SCROLL) */
    int64_t event_time_ms; /* Monotonic event timestamp (ms) */
} GGNextTouchEvent;

/**
 * Native graphics overlay surface lifecycle & input callbacks (C ABI v1).
 *
 * Designed for Dear ImGui, Skia, OpenGL ES, Vulkan, or custom native renderers:
 * - `native_window` is an `ANativeWindow*` (acquired via `ANativeWindow_fromSurface`)
 *   on Android, or an opaque window handle in host tests.
 * - `on_surface_destroyed` is invoked synchronously before the host releases the
 *   underlying `ANativeWindow*`, giving the renderer a clean barrier to tear down
 *   its EGL/Vulkan surface.
 */
typedef struct GGNextSurfaceCallbacksV1 {
    uint32_t abi_version; /* Must be GGNEXT_SURFACE_ABI_VERSION (1) */
    uint32_t struct_size; /* sizeof(GGNextSurfaceCallbacksV1) */

    void (*on_surface_created)(
        void*   user_data,
        int32_t surface_id,
        void*   native_window,
        int32_t width,
        int32_t height
    );

    void (*on_surface_changed)(
        void*   user_data,
        int32_t surface_id,
        void*   native_window,
        int32_t width,
        int32_t height
    );

    void (*on_surface_destroyed)(
        void*   user_data,
        int32_t surface_id
    );

    /** Return 1 if the event was consumed by the overlay UI, 0 to pass through. */
    int32_t (*on_touch_event)(
        void*                   user_data,
        int32_t                 surface_id,
        const GGNextTouchEvent* ev
    );
} GGNextSurfaceCallbacksV1;


/* ============================================================================
 * Section 3: Unified Plugin Host API, Service Bus & Entrypoints
 * ============================================================================ */

#define GGNEXT_PLUGIN_HOST_ABI_VERSION 1u
#define GGNEXT_HOST_API_VERSION        GGNEXT_PLUGIN_HOST_ABI_VERSION
#define GGNEXT_HOST_API_REGISTRY_KEY   "__ggnext_host_api"

/** Runtime environment capability bitmask returned by `get_runtime_flags`. */
typedef enum GGNextRuntimeFlags {
    GGNEXT_RT_NONE                = 0u,
    GGNEXT_RT_IS_APP_PROCESS      = (1u << 0), /* Running inside GGNext App process (JNI) */
    GGNEXT_RT_IS_ROOT_DAEMON      = (1u << 1), /* Running inside uid=0 Root helper daemon */
    GGNEXT_RT_HAS_OVERLAY_SURFACE = (1u << 2), /* overlay_create_surface() is available */
    GGNEXT_RT_HAS_JVM             = (1u << 3), /* get_jvm() returns non-NULL JavaVM* */
    GGNEXT_RT_IS_64BIT            = (1u << 4), /* Host process is 64-bit */
    GGNEXT_RT_HAS_SERVICE_BUS     = (1u << 5), /* register_service()/query_service() available */
} GGNextRuntimeFlags;

/** Unified ABI v4 plugin descriptor flags. */
typedef enum GGNextPluginFlags {
    GGNEXT_PLUGIN_FLAG_NONE        = 0u,
    GGNEXT_PLUGIN_FLAG_NO_DLCLOSE  = (1u << 0), /* Skip dlclose() on unload (safe for detached threads / C++ TLS) */
    GGNEXT_PLUGIN_FLAG_PREFER_ROOT = (1u << 1), /* Prefer Root daemon execution when available */
    GGNEXT_PLUGIN_FLAG_ALLOW_LOCAL = (1u << 2), /* Allow fallback to local App process */
    GGNEXT_PLUGIN_FLAG_HAS_UI      = (1u << 3), /* Uses overlay graphics surface or Compose UI */
} GGNextPluginFlags;

typedef struct lua_State lua_State;

/*
 * [GGNext-Patch] GGNextMemoryRegionC is already declared (identical layout) by this project's
 * pre-existing mem_engine/plugin_host_api.h (the ABI v1 loader). Both headers are included
 * together by lua_engine.hpp, so skip the duplicate typedef here instead of redefining it.
 */
#ifndef GGNEXT_MEMORY_REGION_C_DEFINED
/** C-ABI memory region descriptor matching existing v1 JNI layout. */
typedef struct GGNextMemoryRegionC {
    uint64_t start;
    uint64_t end;
    uint32_t perms;       /* bit0=R, bit1=W, bit2=X */
    uint32_t region_flag; /* mem_engine::RegionFlag bit */
    char     code[8];     /* e.g. "Ca", "A", "Xa" */
    char     path[256];
} GGNextMemoryRegionC;
#endif

/**
 * GGNext Unified Native C/C++ Plugin Host API.
 *
 * Single flat table of host callbacks (target memory, assembly bridge, breakpoints,
 * UI control, event bus, KV storage, driver registration, service bus, overlay surface).
 * Check `abi_version` and `struct_size` when accessing newly appended fields in future builds.
 */
typedef struct GGNextHostApi {
    uint32_t abi_version;
    uint32_t struct_size;
    void*    user_data;

    /* Target process & memory access */
    int32_t (*get_target_pid)(void* ctx);
    int32_t (*is_target_64bit)(void* ctx);
    int64_t (*read_memory)(void* ctx, uint64_t address, void* out_buf, size_t size);
    int32_t (*write_memory)(void* ctx, uint64_t address, const void* in_buf, size_t size);

    /* Region & allocation */
    int32_t  (*list_regions)(void* ctx, GGNextMemoryRegionC* out_regions, size_t max_count);
    uint64_t (*allocate_page)(void* ctx, uint64_t hint_addr, size_t size, int32_t prot);

    /* Keystone / Capstone assembly bridge */
    int32_t (*assemble)(
        void*       ctx,
        int32_t     arch,
        uint64_t    address,
        const char* code,
        uint8_t*    out_bytes,
        size_t      max_bytes
    );
    int32_t (*disassemble_one)(
        void*          ctx,
        int32_t        arch,
        uint64_t       address,
        const uint8_t* bytes,
        size_t         len,
        char*          out_buf,
        size_t         out_cap
    );

    /* Hardware breakpoints */
    int32_t (*bp_add)(
        void*    ctx,
        uint64_t address,
        int32_t  bp_type,
        int32_t  bp_size,
        int32_t  bp_mode
    );
    int32_t (*bp_remove)(void* ctx, int32_t bp_id);

    /* Logging, UI event dispatch & generic host RPC */
    void    (*log_message)(void* ctx, int32_t level, const char* tag, const char* msg);
    int32_t (*emit_lua_event)(void* ctx, const char* channel, const char* payload_json);
    int32_t (*invoke_host_json)(
        void*       ctx,
        const char* method,
        const char* args_json,
        char*       out_buf,
        size_t      out_cap
    );
    /* Declarative Lua Compose UI control directly from C/C++ */
    int32_t (*ui_show_json)(void* ctx, const char* panel_spec_json);
    int32_t (*ui_patch_json)(void* ctx, const char* slot_id, const char* node_id, const char* patch_json);
    int32_t (*ui_close)(void* ctx, const char* window_id);

    /* Host Event Bus & Root-Daemon Native Plugin RPC */
    int32_t (*emit_host_event)(void* ctx, const char* event_name, const char* payload_json);
    int32_t (*call_root_plugin)(
        void*       ctx,
        const char* plugin_id,
        const char* method,
        const char* args_json,
        char*       out_json,
        size_t      out_cap
    );

    /* Per-plugin persistent KV storage */
    int32_t (*kv_get)(void* ctx, const char* key, char* out_buf, size_t out_cap);
    int32_t (*kv_set)(void* ctx, const char* key, const char* value);

    /* Memory Driver registration (used inside Root-daemon plugins) */
    int32_t (*register_memory_driver)(void* ctx, const GGNextMemoryDriverV1* driver);

    /* Kernel Hardware Breakpoint Driver registration (used inside Root-daemon plugins) */
    int32_t (*register_hwbp_driver)(void* ctx, const GGNextHwbpDriverV1* driver);

    /* Query currently active Memory / HWBP driver IDs */
    int32_t (*get_active_driver_id)(void* ctx, char* out_buf, size_t out_cap);
    int32_t (*get_active_hwbp_driver_id)(void* ctx, char* out_buf, size_t out_cap);


    /** Bitmask of GGNextRuntimeFlags describing current host environment. */
    uint32_t (*get_runtime_flags)(void* ctx);

    /** Returns `JavaVM*` when running inside the Android App process, or NULL in Root daemon. */
    void* (*get_jvm)(void* ctx);

    /** Copy current plugin install directory (or empty if unavailable) into out_buf. Returns length or <0. */
    int32_t (*get_plugin_dir)(void* ctx, char* out_buf, size_t out_cap);

    /** Copy writable cache directory path into out_buf (for HTTP cache, fonts, temp files). Returns length or <0. */
    int32_t (*get_cache_dir)(void* ctx, char* out_buf, size_t out_cap);

    /**
     * Universal Service Registry (cross-plugin C vtable bus):
     * Allows any plugin to publish a versioned native service (e.g. "gg.ui.imgui", "gg.net.http",
     * "gg.kernel.custom") and allows other plugins to query and invoke it without JSON overhead.
     */
    int32_t (*register_service)(
        void*       ctx,
        const char* service_name,
        uint32_t    service_version,
        void*       service_vtable,
        void      (*destroy_fn)(void* service_vtable)
    );
    void* (*query_service)(
        void*       ctx,
        const char* service_name,
        uint32_t    min_version,
        uint32_t*   out_version
    );
    int32_t (*unregister_service)(void* ctx, const char* service_name);

    /**
     * Native Overlay Graphics Surface Bridge (for ImGui / Skia / OpenGL ES / Vulkan):
     * Creates a translucent overlay SurfaceView backed by `ANativeWindow*` and dispatches
     * lifecycle & touch callbacks. All surfaces created by a plugin are automatically
     * destroyed when the plugin unloads.
     */
    int32_t (*overlay_create_surface)(
        void*                           ctx,
        const char*                     tag,
        int32_t                         x,
        int32_t                         y,
        int32_t                         width,
        int32_t                         height,
        uint32_t                        flags,
        const GGNextSurfaceCallbacksV1* callbacks,
        void*                           cb_user_data
    );
    int32_t (*overlay_destroy_surface)(void* ctx, int32_t surface_id);
    int32_t (*overlay_set_touchable)(void* ctx, int32_t surface_id, int32_t touchable);
    int32_t (*overlay_update_bounds)(
        void*   ctx,
        int32_t surface_id,
        int32_t x,
        int32_t y,
        int32_t width,
        int32_t height
    );
    /**
     * Configure selective touch interception rectangles [x0, y0, w0, h0, ...] in screen pixels.
     * Once called, the main render surface remains permanently pass-through (FLAG_NOT_TOUCHABLE)
     * and only the specified rectangles intercept touches (blocking pass-through to apps underneath).
     * Passing rect_count == 0 makes the entire overlay pass-through.
     */
    int32_t (*overlay_set_touch_regions)(
        void*          ctx,
        int32_t        surface_id,
        const int32_t* rects_xywh,
        int32_t        rect_count
    );
} GGNextHostApi;

/** Optional binary zero-copy invoke entrypoint (for raw payloads such as HTTP bodies, textures, dumps). */
typedef int32_t (*GGNextPluginBinaryInvokeFn)(
    void*          plugin_ctx,
    const char*    method,
    const uint8_t* in_data,
    size_t         in_len,
    uint8_t*       out_buf,
    size_t         out_cap,
    size_t*        out_len
);

/**
 * Unified Plugin Descriptor filled by `ggnext_plugin_main`.
 *
 * Replaces the split between `nativeLibs` (App-only) and `rootLibs` (Root-only) with a single
 * cohesive lifecycle while remaining 100% backward compatible with v1/v2/v3 plugins.
 */
typedef struct GGNextPluginDescriptor {
    uint32_t    abi_version; /* Must be set to GGNEXT_PLUGIN_HOST_ABI_VERSION (1) */
    uint32_t    struct_size; /* Must be set to sizeof(GGNextPluginDescriptor) */
    uint32_t    flags;       /* Bitmask of GGNextPluginFlags (e.g. GGNEXT_PLUGIN_FLAG_NO_DLCLOSE) */
    uint32_t    reserved;
    const char* name;        /* Optional human-readable module name */
    const char* version;     /* Optional module version string */
    void*       plugin_ctx;  /* Opaque plugin context passed to all callbacks below */

    /** Called once after registration completes. Return 0 on success. */
    int32_t (*on_start)(void* plugin_ctx);

    /**
     * Graceful stop hook invoked BEFORE driver/service teardown and dlclose.
     * Plugins MUST join all background threads (ImGui render loop, HTTP workers, etc.) here.
     */
    void (*on_stop)(void* plugin_ctx);

    /** Optional JSON RPC entrypoint (called by `plugin.callNative` / `plugin.callRoot`). Returns bytes written or <0. */
    int32_t (*on_invoke_json)(
        void*       plugin_ctx,
        const char* method,
        const char* args_json,
        char*       out_json,
        size_t      out_cap
    );

    /** Optional binary RPC entrypoint. Returns 0 on success or negative errno. */
    GGNextPluginBinaryInvokeFn on_invoke_bin;

    /**
     * Optional Lua module binder invoked when the plugin's Lua VM attaches this module.
     * Should push the Lua module table onto `L` and return 1 (just like `luaopen_*`).
     */
    int (*on_lua_open)(void* plugin_ctx, lua_State* L, const GGNextHostApi* host);
} GGNextPluginDescriptor;

/**
 * Unified ABI v4 plugin entrypoint:
 *   extern "C" int32_t ggnext_plugin_main(const GGNextHostApi* host, GGNextPluginDescriptor* out_desc);
 * Return 0 on success, non-zero error code on failure.
 */
typedef int32_t (*GGNextPluginMainFn)(const GGNextHostApi* host, GGNextPluginDescriptor* out_desc);

/*
 * [GGNext-Patch] The legacy v1/v2/v3 entrypoint typedefs from the original SDK header
 * (GGNextPluginLuaOpenFn / GGNextPluginInitFn / GGNextRootPluginInitFn / ...) are omitted
 * here: this project's mem_engine/plugin_host_api.h already declares them (against
 * GGNextHostApiV1) for its existing ABI v1 `loadNativePlugin` path, and this host's ABI v4
 * loader only ever calls `ggnext_plugin_main` (GGNextPluginMainFn, above).
 */


#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* GGNEXT_PLUGIN_SDK_H */
