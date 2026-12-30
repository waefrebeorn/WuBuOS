#include "vsl_nt_internal.h"
#include <poll.h>
#include <pthread.h>
#include <semaphore.h>
#include <sys/wait.h>

/* vsl_nt_sync_wait.c -- NT wait primitives: single/multiple object waits with
 * bridge-ns timeouts, alertable APC delivery, and the reaped-tid ledger used to
 * make pthread waits idempotent. Part of the vsl_nt_sync_* split. */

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
