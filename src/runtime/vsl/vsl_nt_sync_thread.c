#include "vsl_nt_internal.h"
#include <pthread.h>
#include <sys/wait.h>

/* vsl_nt_sync_thread.c -- NT thread/process handle lifecycle: resume, open,
 * duplicate, and process information queries. Part of the vsl_nt_sync_* split. */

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
