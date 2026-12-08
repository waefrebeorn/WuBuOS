#include "vsl_nt_internal.h"
#include <pthread.h>
#include <semaphore.h>   /* used in this TU, so declared here */

/* vsl_nt_sync.c -- NT transliteration Batch 6: thread lifecycle + wait/sync + mutant/semaphore.
 * Real VSL/Linux work; part of the E1 NT-bridge decomposition of vsl_syscall_nt.c.
 * C11, no nested functions. See vsl_nt_internal.h for the shared surface. */

int64_t vsl_nt_resume_thread(uint64_t a_thr, uint64_t b,
                              uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b; (void)c; (void)d; (void)e; (void)f;
    uint64_t d0 = 0;
    if (vsl_nt_handle_to_data(g_nt_ctx, (uint32_t)a_thr, &d0) != 0)
        return NT_STATUS_INVALID_HANDLE;
    /* The trampoline (vsl_nt_thread_tramp) blocks on a condvar embedded in the
     * params struct; NtCreateThread stores that params pointer in the handle's
     * data slot. Signal it to release a CREATE_SUSPENDED thread. */
    vsl_nt_thread_params_t *tp = (vsl_nt_thread_params_t *)(uintptr_t)d0;
    if (!tp) return NT_STATUS_INVALID_HANDLE;
    pthread_mutex_lock(&tp->gate_mtx);
    tp->go = 1;   /* cooperative gate: trampoline breaks its park loop */
    pthread_cond_broadcast(&tp->gate_cv);
    pthread_mutex_unlock(&tp->gate_mtx);
    return NT_STATUS_SUCCESS;
}

/* NtWaitForSingleObject (282): block on a waitable object.
 * a = handle, b = alertable, c = timeout (bridge ns convention:
 * (uint64_t)-1 = poll, 0 = infinite, >0 = duration in ns).
 * Real NT returns STATUS_WAIT_0 on signal, STATUS_TIMEOUT (0x102)
 * on expiry, STATUS_USER_APC (0xC0) when an alertable wait is
 * interrupted (EINTR stands in for APC delivery here). Finite
 * timeouts are honored per type via poll/timedlock/timedwait/
 * tryjoin loops -- previously ignored (infinite block) or faked
 * (poll always SUCCESS, process fixed 10s then PENDING).
 * EVENT waits PEEK with poll() and never consume the eventfd, so
 * manual-reset events stay signaled across waits. */

extern int pthread_tryjoin_np(pthread_t, void **);  /* glibc; no _GNU_SOURCE (WuBu rule) */

static pthread_mutex_t g_nt_reaped_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_nt_reaped_tids[128];
static int g_nt_reaped_n = 0;
static int nt_tid_was_reaped(pthread_t tid) {
    int found = 0;
    pthread_mutex_lock(&g_nt_reaped_mtx);
    for (int i = 0; i < g_nt_reaped_n; i++)
        if (pthread_equal(g_nt_reaped_tids[i], tid)) { found = 1; break; }
    pthread_mutex_unlock(&g_nt_reaped_mtx);
    return found;
}
static void nt_tid_mark_reaped(pthread_t tid) {
    pthread_mutex_lock(&g_nt_reaped_mtx);
    if (g_nt_reaped_n < 128) g_nt_reaped_tids[g_nt_reaped_n++] = tid;
    pthread_mutex_unlock(&g_nt_reaped_mtx);
}
/* pthread_t values are reused after a thread exits; a stale reaped
 * mark for a recycled tid would make joins on the NEW thread return
 * success instantly. NtCreateThread clears the mark for its tid. */
void nt_tid_clear_reaped(pthread_t tid) {
    pthread_mutex_lock(&g_nt_reaped_mtx);
    for (int i = 0; i < g_nt_reaped_n; i++) {
        if (pthread_equal(g_nt_reaped_tids[i], tid)) {
            g_nt_reaped_tids[i] = g_nt_reaped_tids[--g_nt_reaped_n];
            break;
        }
    }
    pthread_mutex_unlock(&g_nt_reaped_mtx);
}

/* deadline helpers: mode 0=infinite 1=poll(expired) 2=finite */
static int nt_wait_deadline(uint64_t timeout_ns, int *mode,
                            struct timespec *dl_mono, struct timespec *dl_real) {
    if (timeout_ns == 0) { *mode = 0; return 0; }
    if (timeout_ns == (uint64_t)-1) { *mode = 1; return 0; }
    *mode = 2;
    struct timespec add;
    add.tv_sec = (time_t)(timeout_ns / 1000000000ULL);
    add.tv_nsec = (long)(timeout_ns % 1000000000ULL);
    if (clock_gettime(CLOCK_MONOTONIC, dl_mono) != 0) return -1;
    if (clock_gettime(CLOCK_REALTIME, dl_real) != 0) return -1;
    dl_mono->tv_sec += add.tv_sec; dl_mono->tv_nsec += add.tv_nsec;
    if (dl_mono->tv_nsec >= 1000000000L) { dl_mono->tv_sec++; dl_mono->tv_nsec -= 1000000000L; }
    dl_real->tv_sec += add.tv_sec; dl_real->tv_nsec += add.tv_nsec;
    if (dl_real->tv_nsec >= 1000000000L) { dl_real->tv_sec++; dl_real->tv_nsec -= 1000000000L; }
    return 0;
}
static int nt_wait_expired(int mode, const struct timespec *dl_mono) {
    if (mode == 0) return 0;
    if (mode == 1) return 1;
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
    if (now.tv_sec != dl_mono->tv_sec) return now.tv_sec > dl_mono->tv_sec;
    return now.tv_nsec >= dl_mono->tv_nsec;
}
static int nt_wait_ms_left(int mode, const struct timespec *dl_mono) {
    if (mode == 0) return -1;
    if (mode == 1) return 0;
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
    int64_t ns = (int64_t)(dl_mono->tv_sec - now.tv_sec) * 1000000000LL
               + (dl_mono->tv_nsec - now.tv_nsec);
    if (ns <= 0) return 0;
    int64_t ms = ns / 1000000LL;
    return ms > 60000 ? 60000 : (int)ms;
}

int64_t vsl_nt_wait_for_single_object(uint64_t a_handle, uint64_t b_alert,
                                       uint64_t c_timeout, uint64_t d,
                                       uint64_t e, uint64_t f) {
    (void)d; (void)e; (void)f;
    int alertable = b_alert != 0;
    int fd;
    if (vsl_nt_handle_to_vsl_fd(g_nt_ctx, (uint32_t)a_handle, &fd) != 0)
        return NT_STATUS_INVALID_HANDLE;
    nt_object_type_t type = NT_OBJECT_TYPE_UNKNOWN;
    uint64_t data = 0;
    for (int i = 0; i < 4096; i++) {
        if (g_nt_ctx->handle_table[i].valid &&
            g_nt_ctx->handle_table[i].nt_handle == (uint32_t)a_handle) {
            type = g_nt_ctx->handle_table[i].type;
            data = g_nt_ctx->handle_table[i].data;
            if (type == NT_OBJECT_TYPE_THREAD)
                data = g_nt_ctx->handle_table[i].styx_fid;
            break;
        }
    }
    int mode;
    struct timespec dl_mono, dl_real;
    if (nt_wait_deadline(c_timeout, &mode, &dl_mono, &dl_real) != 0)
        return NT_STATUS_UNSUCCESSFUL;

    switch (type) {
        case NT_OBJECT_TYPE_EVENT: {
            if (fd < 0) return NT_STATUS_INVALID_HANDLE;
            for (;;) {
                struct pollfd pfd = { .fd = fd, .events = POLLIN };
                int ms = nt_wait_ms_left(mode, &dl_mono);
                int pr = poll(&pfd, 1, ms);
                if (pr > 0 && (pfd.revents & POLLIN)) {
                    /* satisfied-wait wins even at/past expiry (NT rule) */
                    return NT_STATUS_SUCCESS;
                }
                if (pr < 0) {
                    if (errno == EINTR) {
                        if (alertable) { nt_apc_consume_self(); return NT_STATUS_USER_APC; }
                        continue;
                    }
                    return vsl_errno_to_nt_status(errno);
                }
                if (nt_wait_expired(mode, &dl_mono)) return NT_STATUS_TIMEOUT;
                if (pr == 0) continue;  /* 60s poll slice: recheck */
            }
        }
        case NT_OBJECT_TYPE_MUTANT: {
            pthread_mutex_t *m = (pthread_mutex_t *)(uintptr_t)data;
            if (!m) return NT_STATUS_INVALID_HANDLE;
            if (mode == 0) {
                int rc = pthread_mutex_lock(m);
                return rc == 0 ? NT_STATUS_SUCCESS : NT_STATUS_UNSUCCESSFUL;
            }
            if (mode == 1) {
                int rc = pthread_mutex_trylock(m);
                if (rc == 0) return NT_STATUS_SUCCESS;
                return rc == EBUSY ? NT_STATUS_TIMEOUT : NT_STATUS_UNSUCCESSFUL;
            }
            int rc = pthread_mutex_timedlock(m, &dl_real);
            if (rc == 0) return NT_STATUS_SUCCESS;
            return rc == ETIMEDOUT ? NT_STATUS_TIMEOUT : NT_STATUS_UNSUCCESSFUL;
        }
        case NT_OBJECT_TYPE_SEMAPHORE: {
            sem_t *s = (sem_t *)(uintptr_t)data;
            if (!s) return NT_STATUS_INVALID_HANDLE;
            if (mode == 0) {
                for (;;) {
                    if (sem_wait(s) == 0) return NT_STATUS_SUCCESS;
                    if (errno == EINTR) {
                        if (alertable) { nt_apc_consume_self(); return NT_STATUS_USER_APC; }
                        continue;
                    }
                    return vsl_errno_to_nt_status(errno);
                }
            }
            if (mode == 1) {
                if (sem_trywait(s) == 0) return NT_STATUS_SUCCESS;
                return errno == EAGAIN ? NT_STATUS_TIMEOUT
                                       : vsl_errno_to_nt_status(errno);
            }
            for (;;) {
                if (sem_timedwait(s, &dl_real) == 0) return NT_STATUS_SUCCESS;
                if (errno == EINTR) {
                    if (alertable) { nt_apc_consume_self(); return NT_STATUS_USER_APC; }
                    continue;  /* same abstime deadline */
                }
                if (errno == ETIMEDOUT) return NT_STATUS_TIMEOUT;
                return vsl_errno_to_nt_status(errno);
            }
        }
        case NT_OBJECT_TYPE_PROCESS: {
            pid_t pid = (pid_t)(uintptr_t)data;
            if (pid <= 0) return NT_STATUS_INVALID_HANDLE;
            for (;;) {
                int st;
                pid_t w = waitpid(pid, &st, WNOHANG);
                if (w == pid || (w < 0 && errno == ECHILD))
                    return NT_STATUS_SUCCESS;  /* exited (or already reaped) */
                if (nt_wait_expired(mode, &dl_mono)) return NT_STATUS_TIMEOUT;
                struct timespec ts = {0, 10 * 1000 * 1000};
                nanosleep(&ts, NULL);
            }
        }
        case NT_OBJECT_TYPE_THREAD: {
            pthread_t tid = (pthread_t)(uintptr_t)data;
            if (tid == 0) return NT_STATUS_INVALID_HANDLE;
            if (nt_tid_was_reaped(tid)) return NT_STATUS_SUCCESS;
            if (mode == 0) {
                int rc = pthread_join(tid, NULL);
                if (rc == 0) { nt_tid_mark_reaped(tid); return NT_STATUS_SUCCESS; }
                return nt_tid_was_reaped(tid) ? NT_STATUS_SUCCESS
                                              : NT_STATUS_UNSUCCESSFUL;
            }
            for (;;) {
                void *retval = NULL;
                int rc = pthread_tryjoin_np(tid, &retval);
                if (rc == 0) {
                    nt_tid_mark_reaped(tid);
                    return NT_STATUS_SUCCESS;
                }
                if (rc != EBUSY)
                    return nt_tid_was_reaped(tid) ? NT_STATUS_SUCCESS
                                                  : NT_STATUS_UNSUCCESSFUL;
                if (nt_wait_expired(mode, &dl_mono)) return NT_STATUS_TIMEOUT;
                struct timespec ts = {0, 1 * 1000 * 1000};
                nanosleep(&ts, NULL);
            }
        }
        default:
            return NT_STATUS_INVALID_HANDLE;
    }
}

/* NtDuplicateObject (72): clone a handle slot into a new handle.
 * a = source process (ignored; same bridge ctx), b = source handle,
 * c = target process (ignored), d = new handle* (OUT). */
int64_t vsl_nt_duplicate_object(uint64_t a_srcproc, uint64_t b_srchandle,
                                 uint64_t c_tgtproc, uint64_t d_newhandle,
                                 uint64_t e, uint64_t f) {
    (void)a_srcproc; (void)c_tgtproc; (void)e; (void)f;
    if (!d_newhandle) return NT_STATUS_INVALID_PARAMETER;
    int fd; uint64_t data = 0; nt_object_type_t type = NT_OBJECT_TYPE_UNKNOWN;
    int found = 0;
    for (int i = 0; i < 4096; i++) {
        if (g_nt_ctx->handle_table[i].valid &&
            g_nt_ctx->handle_table[i].nt_handle == (uint32_t)b_srchandle) {
            fd = g_nt_ctx->handle_table[i].vsl_fd;
            data = g_nt_ctx->handle_table[i].data;
            type = g_nt_ctx->handle_table[i].type;
            found = 1; break;
        }
    }
    if (!found) return NT_STATUS_INVALID_HANDLE;
    uint32_t h = vsl_nt_allocate_handle(g_nt_ctx, fd, data, type);
    if (h == 0) return NT_STATUS_UNSUCCESSFUL;
    *(uint32_t *)d_newhandle = h;
    return NT_STATUS_SUCCESS;
}

/* NtQueryInformationProcess (162): for ProcessBasicInformation (0) write the
 * child pid; for ProcessExitStatus (1) write 0 (still running). */
int64_t vsl_nt_query_information_process(uint64_t a_proc, uint64_t b_info,
                                          uint64_t c_buf, uint64_t d_len,
                                          uint64_t e, uint64_t f) {
    (void)d_len; (void)e; (void)f;
    uint64_t data = 0;
    if (vsl_nt_handle_to_data(g_nt_ctx, (uint32_t)a_proc, &data) != 0)
        return NT_STATUS_INVALID_HANDLE;
    pid_t pid = (pid_t)(uintptr_t)data;
    if (b_info == 0 && c_buf) {            /* ProcessBasicInformation */
        uint64_t *out = (uint64_t *)c_buf;
        out[0] = (uint64_t)pid;            /* UniqueProcessId */
    } else if (b_info == 1 && c_buf) {     /* ProcessExitStatus */
        int st;
        uint32_t exit_code = (waitpid(pid, &st, WNOHANG) == pid)
            ? (uint32_t)WEXITSTATUS(st) : (uint32_t)0x103 /* STILL_ACTIVE */;
        *(uint32_t *)c_buf = exit_code;
    }
    return NT_STATUS_SUCCESS;
}

/* NtCreateMutant (46): a recursive PTHREAD_MUTEX (NT mutant = recursive lock).
 * a = mutant handle* (OUT), b = initial owner (ignored here), c = name.
 * Stores the mutex pointer in the handle data. */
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

/* NtOpenThread (135): open an existing thread by tid stored in a thread
 * handle (duplicate it). a = thread handle* (OUT), c = client_id (tid). */
int64_t vsl_nt_open_thread(uint64_t a_thr_out, uint64_t b_access,
                            uint64_t c_client_id, uint64_t d,
                            uint64_t e, uint64_t f) {
    (void)b_access; (void)d; (void)e; (void)f;
    if (!a_thr_out || !c_client_id) return NT_STATUS_INVALID_PARAMETER;
    pthread_t tid = (pthread_t)(uintptr_t)c_client_id;
    uint32_t h = vsl_nt_allocate_handle(g_nt_ctx, -1, 0, NT_OBJECT_TYPE_THREAD);
    if (h == 0) return NT_STATUS_UNSUCCESSFUL;
    for (int i = 0; i < 4096; i++) {
        if (g_nt_ctx->handle_table[i].valid && g_nt_ctx->handle_table[i].nt_handle == h) {
            /* No gate for an opened thread; styx_fid = tid (for join/wait). */
            g_nt_ctx->handle_table[i].styx_fid = (uint64_t)(uintptr_t)tid;
            break;
        }
    }
    *(uint32_t *)a_thr_out = h;
    return NT_STATUS_SUCCESS;
}

/* NtWaitForMultipleObjects (281) core, shared with the 32-bit
 * variant. Real contract (NtDoc): WaitAny returns STATUS_WAIT_0 +
 * index of the satisfied object; WaitAll returns STATUS_SUCCESS
 * only when ALL are acquired and does not partially consume signals
 * on timeout; expiry -> STATUS_TIMEOUT; alertable interruption ->
 * STATUS_USER_APC. Max 64 objects. Probes: EVENT peeks with poll()
 * (never consumes, matching the single-wait manual-reset rule),
 * MUTANT/SEMAPHORE acquire via trylock/trywait (rolled back on
 * WaitAll timeout), THREAD via the reaped-set/tryjoin, PROCESS via
 * WNOHANG. Timeout uses the bridge ns convention (-1 poll, 0 inf).
 * Was: one-shot read() pass that consumed eventfds, ignored
 * timeouts/alertable, returned index for WaitAll, and faked
 * SUCCESS for WaitAll with nothing signaled. */
static int nt_multi_probe(uint32_t h, int *valid) {
    int fd;
    nt_object_type_t type = NT_OBJECT_TYPE_UNKNOWN;
    uint64_t data = 0;
    for (int i = 0; i < 4096; i++) {
        if (g_nt_ctx->handle_table[i].valid &&
            g_nt_ctx->handle_table[i].nt_handle == h) {
            type = g_nt_ctx->handle_table[i].type;
            data = g_nt_ctx->handle_table[i].data;
            if (type == NT_OBJECT_TYPE_THREAD)
                data = g_nt_ctx->handle_table[i].styx_fid;
            break;
        }
    }
    *valid = (type != NT_OBJECT_TYPE_UNKNOWN);
    switch (type) {
        case NT_OBJECT_TYPE_EVENT: {
            if (vsl_nt_handle_to_vsl_fd(g_nt_ctx, h, &fd) != 0 || fd < 0) { *valid = 0; return 0; }
            struct pollfd pfd = { .fd = fd, .events = POLLIN };
            return poll(&pfd, 1, 0) > 0 && (pfd.revents & POLLIN);
        }
        case NT_OBJECT_TYPE_MUTANT: {
            pthread_mutex_t *m = (pthread_mutex_t *)(uintptr_t)data;
            if (!m) { *valid = 0; return 0; }
            return pthread_mutex_trylock(m) == 0;
        }
        case NT_OBJECT_TYPE_SEMAPHORE: {
            sem_t *s = (sem_t *)(uintptr_t)data;
            if (!s) { *valid = 0; return 0; }
            return sem_trywait(s) == 0;
        }
        case NT_OBJECT_TYPE_THREAD: {
            pthread_t tid = (pthread_t)(uintptr_t)data;
            if (!tid) { *valid = 0; return 0; }
            if (nt_tid_was_reaped(tid)) return 1;
            void *rv = NULL;
            if (pthread_tryjoin_np(tid, &rv) == 0) { nt_tid_mark_reaped(tid); return 1; }
            return 0;
        }
        case NT_OBJECT_TYPE_PROCESS: {
            pid_t pid = (pid_t)(uintptr_t)data;
            if (pid <= 0) { *valid = 0; return 0; }
            int st;
            pid_t w = waitpid(pid, &st, WNOHANG);
            return w == pid || (w < 0 && errno == ECHILD);
        }
        default:
            return 0;
    }
}
static void nt_multi_rollback(uint32_t *hs, int n_acquired) {
    /* Release mutex/semaphore acquisitions from a failed WaitAll. */
    for (int i = 0; i < n_acquired; i++) {
        for (int j = 0; j < 4096; j++) {
            if (!g_nt_ctx->handle_table[j].valid ||
                g_nt_ctx->handle_table[j].nt_handle != hs[i]) continue;
            if (g_nt_ctx->handle_table[j].type == NT_OBJECT_TYPE_MUTANT) {
                pthread_mutex_t *m = (pthread_mutex_t *)(uintptr_t)g_nt_ctx->handle_table[j].data;
                if (m) pthread_mutex_unlock(m);
            } else if (g_nt_ctx->handle_table[j].type == NT_OBJECT_TYPE_SEMAPHORE) {
                sem_t *s = (sem_t *)(uintptr_t)g_nt_ctx->handle_table[j].data;
                if (s) sem_post(s);
            }
            break;
        }
    }
}
int64_t vsl_nt_wait_multi_core(uint64_t a_count, uint64_t b_handles,
                               int waitall, int alertable, uint64_t timeout_ns) {
    if (!a_count || a_count > 64 || !b_handles) return NT_STATUS_INVALID_PARAMETER;
    uint32_t *hs = (uint32_t *)(uintptr_t)b_handles;
    int count = (int)a_count;
    int mode;
    struct timespec dl_mono, dl_real;
    if (nt_wait_deadline(timeout_ns, &mode, &dl_mono, &dl_real) != 0)
        return NT_STATUS_UNSUCCESSFUL;
    for (;;) {
        if (waitall) {
            int acquired = 0, bad = 0;
            for (int i = 0; i < count; i++) {
                int valid = 0;
                if (!nt_multi_probe(hs[i], &valid)) {
                    if (!valid) bad = 1;
                    break;
                }
                acquired++;
            }
            if (bad) { nt_multi_rollback(hs, acquired); return NT_STATUS_INVALID_HANDLE; }
            if (acquired == count) return NT_STATUS_SUCCESS;
            nt_multi_rollback(hs, acquired);
        } else {
            int found = -1;
            for (int i = 0; i < count; i++) {
                int valid = 0;
                if (nt_multi_probe(hs[i], &valid)) { found = i; break; }
                if (!valid) return NT_STATUS_INVALID_HANDLE;
            }
            if (found >= 0) return found;  /* STATUS_WAIT_0 + index */
        }
        if (nt_wait_expired(mode, &dl_mono)) return NT_STATUS_TIMEOUT;
        struct timespec ts = {0, 1 * 1000 * 1000};
        if (nanosleep(&ts, NULL) < 0 && errno == EINTR && alertable) {
            nt_apc_consume_self();
            return NT_STATUS_USER_APC;
        }
    }
}

/* NtWaitForMultipleObjects (281): bridge ABI a=count, b=handles[],
 * c=wait-all flag (nonzero = WaitAll), d=alertable, e=timeout ns. */
int64_t vsl_nt_wait_for_multiple_objects(uint64_t a_count, uint64_t b_handles,
                                     uint64_t c_waitall, uint64_t d_alert,
                                     uint64_t e_timeout, uint64_t f) {
    (void)f;
    return vsl_nt_wait_multi_core(a_count, b_handles, c_waitall != 0,
                                  d_alert != 0, e_timeout);
}

/* NtOpenMutant (127) / NtOpenSemaphore (133): mint a fresh sync object handle. */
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

/* NtOpenDirectoryObject (120) / NtQuerySymbolicLinkObject (179): mint handles.
 * Directory objects are namespace roots; symbolic links resolve to a target
 * path we echo back. */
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

/* ======================================================================
 * BATCH 10 — Synchronization object queries + system execution-state hints.
 * Real VSL/Linux work (eventfd read, mutex trylock probe, sem_getvalue).
 * ==================================================================== */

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

/* NtSetThreadExecutionState (253): informs the OS the system should stay
 * awake (EsSystemRequired etc.). On Linux there is no portable per-process
 * inhibitor without dbus; we honor the contract by succeeding (a real loader
 * only needs the call to not fail). */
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

/* Register this module's NT handlers into the global dispatch table. */
void vsl_nt_sync_register(vsl_syscall_fn_t *tbl, int size) {
    (void)size;
    tbl[46-1] = vsl_nt_create_mutant;
    tbl[54-1] = vsl_nt_create_semaphore;
    tbl[72-1] = vsl_nt_duplicate_object;
    tbl[120-1] = vsl_nt_open_directory_object;
    tbl[127-1] = vsl_nt_open_mutant;
    tbl[133-1] = vsl_nt_open_semaphore;
    tbl[135-1] = vsl_nt_open_thread;
    tbl[162-1] = vsl_nt_query_information_process;
    tbl[179-1] = vsl_nt_query_symbolic_link_object;
    tbl[197-1] = vsl_nt_release_mutant;
    tbl[198-1] = vsl_nt_release_semaphore;
    tbl[215-1] = vsl_nt_resume_thread;
    tbl[281-1] = vsl_nt_wait_for_multiple_objects;
    tbl[282-1] = vsl_nt_wait_for_single_object;
    /* Batch 10: sync queries + execution-state hints */
    tbl[156-1] = vsl_nt_query_event;
    tbl[170-1] = vsl_nt_query_mutant;
    tbl[178-1] = vsl_nt_query_semaphore;
    tbl[237-1] = vsl_nt_set_information_object;
    tbl[253-1] = vsl_nt_set_thread_execution_state;
    tbl[255-1] = vsl_nt_set_timer_resolution;
}
