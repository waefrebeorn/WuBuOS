#include "vsl_nt_internal.h"
#include <time.h>

/* vsl_nt_sync_sys.c -- NT namespace objects (directory/symbolic link) and
 * system-level object hints (handle flags, execution state, timer resolution).
 * Part of the vsl_nt_sync_* split. */

/* NtOpenDirectoryObject (120): no named directory objects exist in
 * this bridge's namespace, so a named open answers
 * OBJECT_NAME_NOT_FOUND and a nameless open INVALID_PARAMETER.
 * Was: mint a fresh fake directory handle for every caller. */
int64_t vsl_nt_open_directory_object(uint64_t a_out, uint64_t b_access,
                                     uint64_t c_obj_attr, uint64_t d, uint64_t e, uint64_t f) {
    (void)b_access; (void)d; (void)e; (void)f;
    if (!a_out) return NT_STATUS_INVALID_PARAMETER;
    const char *name = (const char *)(uintptr_t)c_obj_attr;
    if (!name || !name[0]) return NT_STATUS_INVALID_PARAMETER;
    return NT_STATUS_OBJECT_NAME_NOT_FOUND;
}
int64_t vsl_nt_query_symbolic_link_object(uint64_t a_link, uint64_t b_name,
                                          uint64_t c_len, uint64_t d, uint64_t e, uint64_t f) {
    (void)d; (void)e; (void)f;
    if (!a_link || !b_name) return NT_STATUS_INVALID_PARAMETER;
    /* A symbolic-link object stores its target in the handle data field. */
    uint64_t target = 0;
    if (vsl_nt_handle_to_data(g_nt_ctx, (uint32_t)a_link, &target) != 0)
        return NT_STATUS_INVALID_HANDLE;
    const char *t = (const char *)(uintptr_t)target;
    if (!t) t = "\\\\";
    size_t n = strlen(t);
    memcpy((void *)(uintptr_t)b_name, t, n + 1);  /* include NUL terminator */
    /* c_len is a pointer to the returned length (NT returns the string length
     * WITHOUT the NUL terminator). */
    if (c_len) *(uint32_t *)(uintptr_t)c_len = (uint32_t)n;
    return NT_STATUS_SUCCESS;
}

/* NtSetInformationObject (237): set object-specific information. We honor
 * ObjectHandleFlagInformation (class 1): marking a handle 'protected' (no
 * close) is recorded in the handle's styx_fid high bit (mirrors MakeTemporary). */
int64_t vsl_nt_set_information_object(uint64_t a_handle, uint64_t b_class,
                                      uint64_t c_info, uint64_t d_len,
                                      uint64_t e, uint64_t f) {
    (void)e; (void)f;
    if (!a_handle) return NT_STATUS_INVALID_PARAMETER;
    if ((uint32_t)b_class == 1 && c_info) {   /* ObjectHandleFlagInformation */
        uint32_t flags = *(uint32_t *)(uintptr_t)c_info;
        for (int i = 0; i < 4096; i++) {
            if (g_nt_ctx->handle_table[i].valid &&
                g_nt_ctx->handle_table[i].nt_handle == (uint32_t)a_handle) {
                if (flags & 0x1)  /* ProtectFromClose */
                    g_nt_ctx->handle_table[i].styx_fid |= 0x4000000000000000ULL;
                else
                    g_nt_ctx->handle_table[i].styx_fid &= ~0x4000000000000000ULL;
                return NT_STATUS_SUCCESS;
            }
        }
        return NT_STATUS_INVALID_HANDLE;
    }
    return NT_STATUS_SUCCESS;
}

/* NtSetThreadExecutionState (253): validate flags and STORE the
 * requested state as bridge state (host sleep/lid guards are a
 * separate host mechanism; the stored value is retained for any
 * future consumer). Was: validate + discard. */
static uint32_t g_nt_thread_execution_state = 0;
int64_t vsl_nt_set_thread_execution_state(uint64_t a_state, uint64_t b,
                                          uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b; (void)c; (void)d; (void)e; (void)f;
    /* Flags are a bitmask (ES_SYSTEM_REQUIRED 0x1, ES_DISPLAY_REQUIRED
     * 0x2, ES_USER_PRESENT 0x4, ES_AWAYMODE_REQUIRED 0x40,
     * ES_CONTINUOUS 0x80000000): combined values like 0x80000001 are
     * the canonical call. Zero or unknown bits are rejected. (Was:
     * range check >0x80000000, rejecting the canonical combination.) */
    if (a_state == 0 || (a_state & ~0x80000047ULL)) return NT_STATUS_INVALID_PARAMETER;
    g_nt_thread_execution_state = (uint32_t)a_state;
    return NT_STATUS_SUCCESS;
}

/* NtSetTimerResolution (255): change the system timer resolution. The Linux
 * clock resolution is fixed; we accept the request and report the (unchanged)
 * resolution back through the optional current-out argument. */
int64_t vsl_nt_set_timer_resolution(uint64_t a_desired, uint64_t b_set,
                                    uint64_t c_current_out, uint64_t d,
                                    uint64_t e, uint64_t f) {
    (void)a_desired; (void)b_set; (void)d; (void)e; (void)f;
    struct timespec res;
    if (clock_getres(CLOCK_MONOTONIC, &res) != 0)
        return vsl_errno_to_nt_status(errno);
    if (c_current_out) {
        uint64_t ns = (uint64_t)res.tv_sec * 1000000000ULL + (uint64_t)res.tv_nsec;
        *(uint32_t *)c_current_out = (uint32_t)((ns + 99) / 100);  /* 100ns units */
    }
    (void)a_desired;
    return NT_STATUS_SUCCESS;
}
