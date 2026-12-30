#include "vsl_nt_internal.h"
#include <pthread.h>
#include <semaphore.h>

/* vsl_nt_sync_object.c -- NT synchronization object objects: named-object
 * registry, mutant (recursive mutex) and semaphore create/release/open, and
 * object state queries. Part of the vsl_nt_sync_* split. */

/* Named sync-object registry (bridge-local): name -> underlying
 * mutex/semaphore/eventfd data + type. Names are plain NUL-terminated
 * ASCII strings passed in the handler's name slot (mutant create
 * c_name, mutant open c_obj_attr) -- a bridge convention, NOT a real
 * OBJECT_ATTRIBUTES parse. Opening an existing name allocates a NEW
 * handle sharing the same underlying object, as NT does. Registry
 * entries live for the process lifetime (NT forgets a name at last
 * close; the generic NtClose does not hook this table -- documented
 * divergence, bounded at 256 names). */
typedef struct { char name[128]; nt_object_type_t type; uint64_t data; int used; } nt_named_sync_t;
static nt_named_sync_t g_nt_named_sync[256];

static nt_named_sync_t *nt_named_sync_find(const char *name, nt_object_type_t type) {
    if (!name || !name[0]) return NULL;
    for (int i = 0; i < 256; i++)
        if (g_nt_named_sync[i].used && g_nt_named_sync[i].type == type &&
            strcmp(g_nt_named_sync[i].name, name) == 0)
            return &g_nt_named_sync[i];
    return NULL;
}
static void nt_named_sync_register(const char *name, nt_object_type_t type, uint64_t data) {
    if (!name || !name[0]) return;
    if (nt_named_sync_find(name, type)) return;
    for (int i = 0; i < 256; i++) {
        if (!g_nt_named_sync[i].used) {
            size_t nl = strlen(name);
            if (nl >= sizeof(g_nt_named_sync[i].name)) nl = sizeof(g_nt_named_sync[i].name) - 1;
            memcpy(g_nt_named_sync[i].name, name, nl);
            g_nt_named_sync[i].name[nl] = 0;
            g_nt_named_sync[i].type = type;
            g_nt_named_sync[i].data = data;
            g_nt_named_sync[i].used = 1;
            return;
        }
    }
}
/* Allocate a handle of `type` sharing an existing object's data. */
static uint32_t nt_named_sync_open_handle(nt_object_type_t type, uint64_t data) {
    uint32_t h = vsl_nt_allocate_handle(g_nt_ctx, -1, 0, type);
    if (h == 0) return 0;
    for (int i = 0; i < 4096; i++) {
        if (g_nt_ctx->handle_table[i].valid && g_nt_ctx->handle_table[i].nt_handle == h) {
            g_nt_ctx->handle_table[i].data = data;
            break;
        }
    }
    return h;
}

/* NtCreateMutant (46): a recursive PTHREAD_MUTEX (NT mutant = recursive lock).
 * a = mutant handle* (OUT), b = initial owner (ignored here), c = name.
 * Stores the mutex pointer in the handle data. */
int64_t vsl_nt_create_mutant(uint64_t a_mut_out, uint64_t b_owner,
                              uint64_t c_name, uint64_t d, uint64_t e, uint64_t f) {
    (void)b_owner; (void)d; (void)e; (void)f;
    if (!a_mut_out) return NT_STATUS_INVALID_PARAMETER;
    /* Named create over an existing name opens the existing object
     * and answers STATUS_OBJECT_NAME_EXISTS (NT semantics). */
    const char *name = (const char *)(uintptr_t)c_name;
    if (name && name[0]) {
        nt_named_sync_t *ex = nt_named_sync_find(name, NT_OBJECT_TYPE_MUTANT);
        if (ex) {
            uint32_t h = nt_named_sync_open_handle(NT_OBJECT_TYPE_MUTANT, ex->data);
            if (h == 0) return NT_STATUS_UNSUCCESSFUL;
            *(uint32_t *)a_mut_out = h;
            return NT_STATUS_OBJECT_NAME_EXISTS;
        }
    }
    pthread_mutex_t *m = malloc(sizeof(*m));
    if (!m) return NT_STATUS_NO_MEMORY;
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    if (pthread_mutex_init(m, &attr) != 0) { free(m); return NT_STATUS_UNSUCCESSFUL; }
    pthread_mutexattr_destroy(&attr);
    uint32_t h = vsl_nt_allocate_handle(g_nt_ctx, -1, 0, NT_OBJECT_TYPE_MUTANT);
    if (h == 0) { pthread_mutex_destroy(m); free(m); return NT_STATUS_UNSUCCESSFUL; }
    for (int i = 0; i < 4096; i++) {
        if (g_nt_ctx->handle_table[i].valid && g_nt_ctx->handle_table[i].nt_handle == h) {
            g_nt_ctx->handle_table[i].data = (uint64_t)(uintptr_t)m;
            break;
        }
    }
    if (name && name[0])
        nt_named_sync_register(name, NT_OBJECT_TYPE_MUTANT, (uint64_t)(uintptr_t)m);
    *(uint32_t *)a_mut_out = h;
    return NT_STATUS_SUCCESS;
}

/* NtReleaseMutant (197): unlock the recursive mutex. */
int64_t vsl_nt_release_mutant(uint64_t a_mut, uint64_t b,
                               uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b; (void)c; (void)d; (void)e; (void)f;
    uint64_t data = 0;
    if (vsl_nt_handle_to_data(g_nt_ctx, (uint32_t)a_mut, &data) != 0)
        return NT_STATUS_INVALID_HANDLE;
    pthread_mutex_t *m = (pthread_mutex_t *)(uintptr_t)data;
    if (!m) return NT_STATUS_INVALID_HANDLE;
    return pthread_mutex_unlock(m) == 0 ? NT_STATUS_SUCCESS : NT_STATUS_UNSUCCESSFUL;
}

/* NtCreateSemaphore (54): a POSIX sem initialized to `initial` (c) with
 * `max` (d, ignored). Stores the sem pointer in handle data. */
int64_t vsl_nt_create_semaphore(uint64_t a_sem_out, uint64_t b_access,
                                 uint64_t c_initial, uint64_t d_max,
                                 uint64_t e, uint64_t f) {
    (void)b_access; (void)d_max; (void)e; (void)f;
    if (!a_sem_out) return NT_STATUS_INVALID_PARAMETER;
    sem_t *s = malloc(sizeof(*s));
    if (!s) return NT_STATUS_NO_MEMORY;
    if (sem_init(s, 0, (unsigned)(c_initial & 0xFFFFFFFF)) != 0) {
        free(s); return vsl_errno_to_nt_status(errno);
    }
    uint32_t h = vsl_nt_allocate_handle(g_nt_ctx, -1, 0, NT_OBJECT_TYPE_SEMAPHORE);
    if (h == 0) { sem_destroy(s); free(s); return NT_STATUS_UNSUCCESSFUL; }
    for (int i = 0; i < 4096; i++) {
        if (g_nt_ctx->handle_table[i].valid && g_nt_ctx->handle_table[i].nt_handle == h) {
            g_nt_ctx->handle_table[i].data = (uint64_t)(uintptr_t)s;
            break;
        }
    }
    *(uint32_t *)a_sem_out = h;
    return NT_STATUS_SUCCESS;
}

/* NtReleaseSemaphore (198): post `c` (count, default 1) to the semaphore. */
int64_t vsl_nt_release_semaphore(uint64_t a_sem, uint64_t b,
                                  uint64_t c_count, uint64_t d,
                                  uint64_t e, uint64_t f) {
    (void)b; (void)d; (void)e; (void)f;
    uint64_t data = 0;
    if (vsl_nt_handle_to_data(g_nt_ctx, (uint32_t)a_sem, &data) != 0)
        return NT_STATUS_INVALID_HANDLE;
    sem_t *s = (sem_t *)(uintptr_t)data;
    if (!s) return NT_STATUS_INVALID_HANDLE;
    int n = (int)(c_count ? c_count : 1);
    for (int i = 0; i < n; i++) if (sem_post(s) != 0) return vsl_errno_to_nt_status(errno);
    return NT_STATUS_SUCCESS;
}

/* NtOpenMutant (127): open by name (bridge: c_obj_attr slot carries
 * the NUL-terminated ASCII name). Found -> new handle sharing the
 * same mutex; unknown name -> OBJECT_NAME_NOT_FOUND; no name ->
 * INVALID_PARAMETER. Was: mint a fresh unrelated mutex. */
int64_t vsl_nt_open_mutant(uint64_t a_out, uint64_t b_access,
                           uint64_t c_obj_attr, uint64_t d, uint64_t e, uint64_t f) {
    (void)b_access; (void)d; (void)e; (void)f;
    if (!a_out) return NT_STATUS_INVALID_PARAMETER;
    const char *name = (const char *)(uintptr_t)c_obj_attr;
    if (!name || !name[0]) return NT_STATUS_INVALID_PARAMETER;
    nt_named_sync_t *ex = nt_named_sync_find(name, NT_OBJECT_TYPE_MUTANT);
    if (!ex) return NT_STATUS_OBJECT_NAME_NOT_FOUND;
    uint32_t h = nt_named_sync_open_handle(NT_OBJECT_TYPE_MUTANT, ex->data);
    if (h == 0) return NT_STATUS_UNSUCCESSFUL;
    *(uint32_t *)a_out = h;
    return NT_STATUS_SUCCESS;
}
/* NtOpenSemaphore (133): bridge NtCreateSemaphore has no name slot
 * (its arg layout skips OBJECT_ATTRIBUTES), so no semaphore is ever
 * registered and every named open honestly answers
 * OBJECT_NAME_NOT_FOUND. Was: mint a fresh unrelated semaphore. */
int64_t vsl_nt_open_semaphore(uint64_t a_out, uint64_t b_access,
                              uint64_t c_obj_attr, uint64_t d, uint64_t e, uint64_t f) {
    (void)b_access; (void)d; (void)e; (void)f;
    if (!a_out) return NT_STATUS_INVALID_PARAMETER;
    const char *name = (const char *)(uintptr_t)c_obj_attr;
    if (!name || !name[0]) return NT_STATUS_INVALID_PARAMETER;
    nt_named_sync_t *ex = nt_named_sync_find(name, NT_OBJECT_TYPE_SEMAPHORE);
    if (!ex) return NT_STATUS_OBJECT_NAME_NOT_FOUND;
    uint32_t h = nt_named_sync_open_handle(NT_OBJECT_TYPE_SEMAPHORE, ex->data);
    if (h == 0) return NT_STATUS_UNSUCCESSFUL;
    *(uint32_t *)a_out = h;
    return NT_STATUS_SUCCESS;
}

/* NtQueryEvent (156): report the event's signaled state. An eventfd with
 * counter > 0 is signaled. We peek via a non-consuming read if O_NONBLOCK. */
int64_t vsl_nt_query_event(uint64_t a_event, uint64_t b_info, uint64_t c_len,
                           uint64_t d_result_len, uint64_t e, uint64_t f) {
    (void)b_info; (void)c_len; (void)d_result_len; (void)e; (void)f;
    int fd;
    if (vsl_nt_handle_to_vsl_fd(g_nt_ctx, (uint32_t)a_event, &fd) != 0 || fd < 0)
        return NT_STATUS_INVALID_HANDLE;
    uint64_t v = 0;
    ssize_t n = read(fd, &v, sizeof(v));
    if (n == (ssize_t)sizeof(v)) {
        /* Non-consuming peek: re-arm the counter. A signaled event reads >0;
         * we restore it so the event's semantics are preserved. */
        uint64_t restore = v;
        write(fd, &restore, sizeof(restore));
        *(uint32_t *)b_info = (v > 0) ? 1 : 0;  /* EVENT_BASIC_INFORMATION: State */
    } else {
        *(uint32_t *)b_info = 0;
    }
    return NT_STATUS_SUCCESS;
}

/* NtQueryMutant (170): report whether the recursive mutex is currently owned.
 * Probe with a non-blocking trylock: if it succeeds the mutex was free (not
 * owned), so we immediately unlock to restore state; otherwise it's owned. */
int64_t vsl_nt_query_mutant(uint64_t a_mut, uint64_t b_info, uint64_t c_len,
                             uint64_t d_result_len, uint64_t e, uint64_t f) {
    (void)b_info; (void)c_len; (void)d_result_len; (void)e; (void)f;
    uint64_t data = 0;
    if (vsl_nt_handle_to_data(g_nt_ctx, (uint32_t)a_mut, &data) != 0)
        return NT_STATUS_INVALID_HANDLE;
    pthread_mutex_t *m = (pthread_mutex_t *)(uintptr_t)data;
    if (!m) return NT_STATUS_INVALID_HANDLE;
    int owned = 1;
    if (pthread_mutex_trylock(m) == 0) {
        owned = 0;                       /* was free -> not owned */
        pthread_mutex_unlock(m);
    }
    if (b_info) {
        /* MUTANT_BASIC_INFORMATION: CurrentCount(4) + Owned(4) + OwnerTid(4). */
        uint8_t *out = (uint8_t *)(uintptr_t)b_info;
        uint32_t count = owned ? 1 : 0;
        memcpy(out, &count, 4);
        memcpy(out + 4, &owned, 4);
        uint32_t tid = 0;
        memcpy(out + 8, &tid, 4);
    }
    return NT_STATUS_SUCCESS;
}

/* NtQuerySemaphore (178): report the current semaphore count via sem_getvalue. */
int64_t vsl_nt_query_semaphore(uint64_t a_sem, uint64_t b_info, uint64_t c_len,
                               uint64_t d_result_len, uint64_t e, uint64_t f) {
    (void)c_len; (void)d_result_len; (void)e; (void)f;
    uint64_t data = 0;
    if (vsl_nt_handle_to_data(g_nt_ctx, (uint32_t)a_sem, &data) != 0)
        return NT_STATUS_INVALID_HANDLE;
    sem_t *s = (sem_t *)(uintptr_t)data;
    if (!s) return NT_STATUS_INVALID_HANDLE;
    int val = 0;
    if (sem_getvalue(s, &val) != 0) return vsl_errno_to_nt_status(errno);
    if (b_info) {
        /* SEMAPHORE_BASIC_INFORMATION: CurrentCount(4) + MaximumCount(4). */
        uint8_t *out = (uint8_t *)(uintptr_t)b_info;
        uint32_t cur = (uint32_t)(val < 0 ? 0 : val);
        uint32_t max = 0x7FFFFFFF;
        memcpy(out, &cur, 4);
        memcpy(out + 4, &max, 4);
    }
    return NT_STATUS_SUCCESS;
}
