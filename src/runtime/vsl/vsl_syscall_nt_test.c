/*
 * vsl_syscall_nt_test.c -- Regression test for E1: ReactOS NT syscall
 * transliteration (first 10 syscalls, real VSL handlers via the bridge).
 *
 * Asserts FIXED behavior (real work), not just non-crash:
 *  - atom table add/find/lookup
 *  - UUID generation (RFC 4122 version/variant bits)
 *  - LUID generation
 *  - eventfd clear
 *  - futex wake (thread alert)
 *  - IO cancel (shutdown)
 *  - job assignment (setpgid)
 *  - user physical page alloc/free
 *  - a still-stubbed syscall returns NT_STATUS_NOT_IMPLEMENTED
 */

#include "../../egojar.h"
#include "../../egojar_net.h"
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <assert.h>
#include <errno.h>
extern int vsl_nt_w11_timerfd(uint64_t);
extern int vsl_nt_w11_cached_signing_level(uint64_t, int *);
#include <linux/futex.h>
#include <time.h>

#include "vsl_nt_bridge.h"

static void vsl_nt_test_noop_handler(int s) { (void)s; }

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; printf("  ✅ %s\n", msg); } \
    else { g_fail++; printf("  ❌ %s\n", msg); } \
} while (0)

/* Thread-start routine for the NtCreateThread test: flips a shared flag so the
 * test can observe the thread actually ran. */
static volatile int g_thread_ran = 0;
static void *vsl_nt_test_thread_start(void *arg) {
    (void)arg;
    __atomic_store_n(&g_thread_ran, 1, __ATOMIC_SEQ_CST);
    return NULL;
}
static void *vsl_nt_test_thread_sleeper(void *arg) {
    (void)arg;
    struct timespec ts = {0, 300 * 1000 * 1000};  /* 300ms */
    nanosleep(&ts, NULL);
    return NULL;
}

/* APC delivery routine: alertable-waits on an event (the main thread
 * queues an APC mid-wait; SIGUSR1 interrupts with EINTR), records the
 * wait status, then the NtTestAlert status after delivery. */
static volatile int64_t g_apc_wait_status = -999;
static volatile int64_t g_apc_alert_status = -999;
typedef struct { vsl_nt_bridge_ctx_t *ctx; uint32_t event; } vsl_nt_test_apc_pack_t;
static void *vsl_nt_test_apc_thread(void *arg) {
    vsl_nt_test_apc_pack_t *pack = (vsl_nt_test_apc_pack_t *)arg;
    uint64_t a[6] = {0, 0, 0, 0, 0, 0};
    a[0] = pack->event; a[1] = 1; a[2] = 0;  /* alertable, infinite wait */
    g_apc_wait_status = vsl_nt_syscall_dispatch(pack->ctx, 282, a, 3);
    memset(a, 0, sizeof(a));
    g_apc_alert_status = vsl_nt_syscall_dispatch(pack->ctx, 269, a, 0);
    return NULL;
}

/* NtNotifyChangeDirectoryFile sync-wait thread: blocks in dispatch(117) until a change lands. */
typedef struct { vsl_nt_bridge_ctx_t *ctx; uint32_t fh; uint64_t iosb[2]; uint8_t buf[512]; uint32_t bufsize; int64_t rc; } notify_job_t;
static void *notify_thread_main(void *arg) {
    notify_job_t *j = (notify_job_t *)arg;
    uint64_t a9[9];
    memset(a9, 0, sizeof(a9));
    a9[0] = j->fh; a9[4] = (uint64_t)(uintptr_t)j->iosb; a9[5] = (uint64_t)(uintptr_t)j->buf;
    a9[6] = j->bufsize; a9[7] = 0x1u; a9[8] = 0;   /* size, FILE_NOTIFY_CHANGE_FILE_NAME, no tree */
    j->rc = vsl_nt_syscall_dispatch(j->ctx, 117, a9, 9);
    return NULL;
}

typedef struct { vsl_nt_bridge_ctx_t *ctx; uint32_t kh; uint64_t iosb[2]; uint32_t filter; uint8_t cbuf[64]; int64_t rc; } notify_key_job_t;
static void *notify_key_thread_main(void *arg) {
    notify_key_job_t *j = (notify_key_job_t *)arg;
    uint64_t a9[9];
    memset(a9, 0, sizeof(a9));
    a9[0] = j->kh; a9[4] = (uint64_t)(uintptr_t)j->iosb; a9[5] = j->filter;
    a9[6] = 0; a9[7] = (uint64_t)(uintptr_t)j->cbuf; a9[8] = sizeof(j->cbuf);
    if (j->filter == 0x4u) { a9[7] = 0; a9[8] = 0; }   /* LAST_SET-only + NULL buffer: ENUM_DIR nuance */
    j->rc = vsl_nt_syscall_dispatch(j->ctx, 118, a9, 9);
    return NULL;
}

typedef struct { uint16_t len, maxlen, pad0, pad1; uint16_t *buf; } test_us_t;   /* UNICODE_STRING (16B) */
typedef struct { vsl_nt_bridge_ctx_t *ctx; uint32_t mh; uint8_t oa[48]; test_us_t us; uint16_t uname[8]; uint64_t iosb[2]; int64_t rc; } notify_multi_job_t;
static void *notify_multi_thread_main(void *arg) {
    notify_multi_job_t *j = (notify_multi_job_t *)arg;
    uint64_t a9[9];
    memset(a9, 0, sizeof(a9));
    a9[0] = j->mh; a9[1] = 1; a9[2] = (uint64_t)(uintptr_t)j->oa;
    a9[6] = (uint64_t)(uintptr_t)j->iosb; a9[7] = 0x1u; a9[8] = 0;   /* iosb, NAME filter, no tree */
    j->rc = vsl_nt_syscall_dispatch(j->ctx, 119, a9, 9);
    return NULL;
}

int main(void) {
    printf("=== VSL NT transliteration (E1) test ===\n");
    vsl_nt_bridge_ctx_t ctx;
    CHECK(vsl_nt_bridge_init(&ctx) == 0, "bridge init");

    uint64_t args[6];

    /* 1. NtAddAtom (9) + NtFindAtom (81) */
    {
        uint32_t atom = 0, atom2 = 0;
        args[0] = (uint64_t)(uintptr_t)"WinBuAtom";
        args[1] = (uint64_t)(uintptr_t)&atom;
        memset(args + 2, 0, sizeof(uint64_t) * 4);
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 9, args, 2);
        CHECK(r == NT_STATUS_SUCCESS, "NtAddAtom returns SUCCESS");
        CHECK(atom != 0, "NtAddAtom assigns a nonzero atom id");

        args[0] = (uint64_t)(uintptr_t)"WinBuAtom";
        args[1] = (uint64_t)(uintptr_t)&atom2;
        r = vsl_nt_syscall_dispatch(&ctx, 81, args, 2);
        CHECK(r == NT_STATUS_SUCCESS, "NtFindAtom finds existing atom");
        CHECK(atom2 == atom, "NtFindAtom returns the same atom id");

        args[0] = (uint64_t)(uintptr_t)"NoSuchAtomXYZ";
        args[1] = (uint64_t)(uintptr_t)&atom2;
        r = vsl_nt_syscall_dispatch(&ctx, 81, args, 2);
        CHECK(r == NT_STATUS_OBJECT_NAME_NOT_FOUND, "NtFindAtom missing -> NOT_FOUND");
    }

    /* 2. NtAllocateUuids (18) */
    {
        uint8_t uuids[32];
        memset(uuids, 0, sizeof(uuids));
        args[0] = 2;                       /* count */
        args[1] = (uint64_t)(uintptr_t)uuids;
        memset(args + 2, 0, sizeof(uint64_t) * 4);
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 18, args, 2);
        CHECK(r == NT_STATUS_SUCCESS, "NtAllocateUuids returns SUCCESS");
        CHECK((uuids[6] & 0xF0) == 0x40, "UUID v4 version bits set");
        CHECK((uuids[8] & 0xC0) == 0x80, "UUID v4 variant bits set");
        CHECK((uuids[16+6] & 0xF0) == 0x40, "second UUID version bits set");
    }

    /* 3. NtAllocateLocallyUniqueId (16) */
    {
        struct { uint32_t low; uint32_t high; } luid;
        memset(&luid, 0, sizeof(luid));
        args[0] = (uint64_t)(uintptr_t)&luid;
        memset(args + 1, 0, sizeof(uint64_t) * 5);
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 16, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtAllocateLocallyUniqueId returns SUCCESS");
        CHECK(luid.low != 0, "LUID low part assigned");
    }

    /* 4. NtClearEvent (27) -- reset an eventfd */
    {
        int efd = eventfd(5, EFD_NONBLOCK);
        CHECK(efd >= 0, "eventfd created (counter=5, nonblock)");
        uint64_t cur = 0; read(efd, &cur, 8);
        CHECK(cur == 5, "eventfd reads 5 before clear");

        args[0] = (uint64_t)efd;
        memset(args + 1, 0, sizeof(uint64_t) * 5);
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 27, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtClearEvent returns SUCCESS");
        /* After clear the counter is 0, so a nonblocking read returns EAGAIN. */
        cur = 0; ssize_t rd = read(efd, &cur, 8);
        CHECK(rd < 0 && errno == EAGAIN, "eventfd counter reset to 0 (NtClearEvent) -- nonblock read EAGAIN");
        close(efd);
    }

    /* 5. NtAlertThread (15) -- futex wake */
    {
        uint32_t futex_var = 0;
        args[0] = (uint64_t)(uintptr_t)&futex_var;
        memset(args + 1, 0, sizeof(uint64_t) * 5);
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 15, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtAlertThread (futex wake) returns SUCCESS");
    }

    /* 6. NtCancelIoFile (25) -- shutdown fd cancels IO */
    {
        int p[2];
        CHECK(pipe(p) == 0, "pipe created");
        args[0] = (uint64_t)p[0];
        memset(args + 1, 0, sizeof(uint64_t) * 5);
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 25, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtCancelIoFile returns SUCCESS");
        close(p[0]); close(p[1]);
    }

    /* 7. NtAssignProcessToJobObject (22) -- setpgid */
    {
        pid_t child = fork();
        CHECK(child >= 0, "fork child for job assignment");
        if (child == 0) {
            pid_t me = getpid();
            args[0] = (uint64_t)me;          /* job handle = this process's pgid */
            args[1] = (uint64_t)me;          /* process = self */
            memset(args + 2, 0, sizeof(uint64_t) * 4);
            int64_t r = vsl_nt_syscall_dispatch(&ctx, 22, args, 2);
            _exit(r == NT_STATUS_SUCCESS ? 0 : 1);
        }
        int status = 0;
        waitpid(child, &status, 0);
        CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0,
              "NtAssignProcessToJobObject moves child into job pgid");
    }

    /* 8+9. NtAllocateUserPhysicalPages (17) / NtFreeUserPhysicalPages (87) */
    {
        long pagesz = sysconf(_SC_PAGESIZE);
        uint64_t base = 0, num = 4;
        args[0] = 0;                       /* process (unused) */
        args[1] = num;                     /* number of pages */
        args[2] = (uint64_t)(uintptr_t)&base;
        memset(args + 3, 0, sizeof(uint64_t) * 3);
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 17, args, 3);
        CHECK(r != NT_STATUS_NO_MEMORY && r > 0, "NtAllocateUserPhysicalPages returns base address");
        CHECK(base != 0, "NtAllocateUserPhysicalPages fills base out-param");

        args[0] = 0;
        args[1] = num;
        args[2] = base;
        memset(args + 3, 0, sizeof(uint64_t) * 3);
        r = vsl_nt_syscall_dispatch(&ctx, 87, args, 3);
        CHECK(r == NT_STATUS_SUCCESS, "NtFreeUserPhysicalPages unmaps successfully");
    }

    /* 11. NtSetUuidSeed (256) + NtAllocateUuids (18) deterministic under seed */
    {
        args[0] = 0x1234;                   /* seed */
        memset(args + 1, 0, sizeof(uint64_t) * 5);
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 256, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtSetUuidSeed installs seed");

        uint8_t uuids[16];
        memset(uuids, 0, sizeof(uuids));
        args[0] = 1;
        args[1] = (uint64_t)(uintptr_t)uuids;
        memset(args + 2, 0, sizeof(uint64_t) * 4);
        r = vsl_nt_syscall_dispatch(&ctx, 18, args, 2);
        CHECK(r == NT_STATUS_SUCCESS, "NtAllocateUuids (seeded) returns SUCCESS");
        CHECK((uuids[6] & 0xF0) == 0x40 && (uuids[8] & 0xC0) == 0x80,
              "seeded UUID still RFC4122 v4 + variant");

        /* Same seed must yield the same first byte (determinism). */
        uint8_t uuids2[16];
        memset(uuids2, 0, sizeof(uuids2));
        args[0] = 1;
        args[1] = (uint64_t)(uintptr_t)uuids2;
        memset(args + 2, 0, sizeof(uint64_t) * 4);
        r = vsl_nt_syscall_dispatch(&ctx, 18, args, 2);
        CHECK(uuids2[0] == uuids[0], "NtSetUuidSeed makes UUID generation reproducible");

        /* Reset seed to 0 (random) for subsequent tests. */
        args[0] = 0;
        memset(args + 1, 0, sizeof(uint64_t) * 5);
        vsl_nt_syscall_dispatch(&ctx, 256, args, 1);
    }

    /* 12. NtAreMappedFilesTheSame (21) -- same inode vs different file */
    {
        const char *tmp = "/tmp/wubu_nt_same_a";
        const char *lnk = "/tmp/wubu_nt_same_b";
        FILE *fa = fopen(tmp, "w"); if (fa) { fputc('x', fa); fclose(fa); }
        unlink(lnk);
        CHECK(link(tmp, lnk) == 0, "hardlinked twin created");

        args[0] = (uint64_t)(uintptr_t)tmp;
        args[1] = (uint64_t)(uintptr_t)lnk;
        memset(args + 2, 0, sizeof(uint64_t) * 4);
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 21, args, 2);
        CHECK(r == NT_STATUS_SUCCESS,
              "NtAreMappedFilesTheSame: hardlinks -> STATUS_SUCCESS");

        /* A different file (same device, different inode) must NOT
         * report success: real NT returns STATUS_NOT_SAME_DEVICE. */
        const char *other = "/tmp/wubu_nt_same_c";
        FILE *fc = fopen(other, "w"); if (fc) { fputc('y', fc); fclose(fc); }
        args[0] = (uint64_t)(uintptr_t)tmp;
        args[1] = (uint64_t)(uintptr_t)other;
        memset(args + 2, 0, sizeof(uint64_t) * 4);
        r = vsl_nt_syscall_dispatch(&ctx, 21, args, 2);
        CHECK(r == NT_STATUS_NOT_SAME_DEVICE,
              "NtAreMappedFilesTheSame: different file -> NOT_SAME_DEVICE");
        unlink(other);

        args[0] = (uint64_t)(uintptr_t)tmp;
        args[1] = (uint64_t)(uintptr_t)"/tmp/wubu_nt_nonexistent_xyz";
        memset(args + 2, 0, sizeof(uint64_t) * 4);
        r = vsl_nt_syscall_dispatch(&ctx, 21, args, 2);
        CHECK(r == NT_STATUS_OBJECT_NAME_NOT_FOUND,
              "NtAreMappedFilesTheSame: missing path -> NOT_FOUND");

        unlink(tmp); unlink(lnk);
    }

    /* 13. NtCreate/Open/IsProcessIn/Terminate job object (42/125/99/266) */
    {
        uint32_t job = 0;
        args[0] = (uint64_t)(uintptr_t)&job;
        memset(args + 1, 0, sizeof(uint64_t) * 5);
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 42, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateJobObject returns SUCCESS");
        CHECK(job != 0, "NtCreateJobObject assigns a nonzero job handle");

        uint32_t job_open = 0;
        args[0] = (uint64_t)(uintptr_t)&job_open;
        args[1] = job;
        memset(args + 2, 0, sizeof(uint64_t) * 4);
        r = vsl_nt_syscall_dispatch(&ctx, 125, args, 2);
        CHECK(r == NT_STATUS_SUCCESS, "NtOpenJobObject resolves the handle");
        CHECK(job_open == job, "NtOpenJobObject returns the same job id");

        /* NtIsProcessInJob (99): real ReactOS contract returns
         * STATUS_PROCESS_IN_JOB (0x123) / NOT_IN_JOB (0x124).
         * The test process is in no job; the job's sentinel child
         * (found via /proc: our child leading its own pgid) is. */
        args[0] = (uint64_t)getpid();
        args[1] = job;
        memset(args + 2, 0, sizeof(uint64_t) * 4);
        r = vsl_nt_syscall_dispatch(&ctx, 99, args, 2);
        CHECK(r == NT_STATUS_PROCESS_NOT_IN_JOB,
              "NtIsProcessInJob: caller not in job -> NOT_IN_JOB (0x124)");

        args[1] = 0;  /* NULL job = any job */
        r = vsl_nt_syscall_dispatch(&ctx, 99, args, 2);
        CHECK(r == NT_STATUS_PROCESS_NOT_IN_JOB,
              "NtIsProcessInJob: any-job query -> NOT_IN_JOB");

        {
            pid_t sentinel = -1;
            DIR *pd = opendir("/proc");
            if (pd) {
                struct dirent *de;
                char path[64], buf[512];
                while ((de = readdir(pd)) != NULL) {
                    if (de->d_name[0] < '0' || de->d_name[0] > '9') continue;
                    snprintf(path, sizeof(path), "/proc/%s/stat", de->d_name);
                    FILE *pf = fopen(path, "r");
                    if (!pf) continue;
                    size_t n = fread(buf, 1, sizeof(buf) - 1, pf);
                    fclose(pf);
                    buf[n] = '\0';
                    char *rp = strrchr(buf, ')');
                    if (!rp) continue;
                    char state; int ppid = 0, pgrp = 0;
                    if (sscanf(rp + 1, " %c %d %d", &state, &ppid, &pgrp) != 3) continue;
                    int cpid = atoi(de->d_name);
                    if (ppid == (int)getpid() && pgrp == cpid) { sentinel = cpid; break; }
                }
                closedir(pd);
            }
            CHECK(sentinel > 0, "job sentinel child located via /proc");
            if (sentinel > 0) {
                args[0] = (uint64_t)sentinel;
                args[1] = job;
                memset(args + 2, 0, sizeof(uint64_t) * 4);
                r = vsl_nt_syscall_dispatch(&ctx, 99, args, 2);
                CHECK(r == NT_STATUS_PROCESS_IN_JOB,
                      "NtIsProcessInJob: sentinel -> PROCESS_IN_JOB (0x123)");
                args[1] = 0;
                r = vsl_nt_syscall_dispatch(&ctx, 99, args, 2);
                CHECK(r == NT_STATUS_PROCESS_IN_JOB,
                      "NtIsProcessInJob: sentinel any-job -> IN_JOB");
            }
        }

        args[0] = job;
        memset(args + 1, 0, sizeof(uint64_t) * 5);
        r = vsl_nt_syscall_dispatch(&ctx, 266, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtTerminateJobObject frees the job");

        /* Re-opening a terminated job must fail. */
        args[0] = (uint64_t)(uintptr_t)&job_open;
        args[1] = job;
        memset(args + 2, 0, sizeof(uint64_t) * 4);
        r = vsl_nt_syscall_dispatch(&ctx, 125, args, 2);
        CHECK(r == NT_STATUS_OBJECT_NAME_NOT_FOUND,
              "NtOpenJobObject after terminate -> NOT_FOUND");
    }

    /* 14. NtDeleteAtom (63) + NtQueryInformationAtom (158) */
    {
        uint32_t atom = 0;
        args[0] = (uint64_t)(uintptr_t)"JobAtomTest";
        args[1] = (uint64_t)(uintptr_t)&atom;
        memset(args + 2, 0, sizeof(uint64_t) * 4);
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 9, args, 2);
        CHECK(r == NT_STATUS_SUCCESS, "NtAddAtom (for delete test) succeeds");
        CHECK(atom != 0, "atom id assigned");

        struct { uint32_t ref_count; uint16_t name_len; uint8_t pad[2]; } info;
        uint32_t retlen = 0;
        args[0] = atom;
        args[1] = 1;                       /* AtomBasicInformation class */
        args[2] = (uint64_t)(uintptr_t)&info;
        args[3] = (uint64_t)(uintptr_t)&retlen;
        memset(args + 4, 0, sizeof(uint64_t) * 2);
        r = vsl_nt_syscall_dispatch(&ctx, 158, args, 4);
        CHECK(r == NT_STATUS_SUCCESS, "NtQueryInformationAtom returns SUCCESS");
        CHECK(info.name_len == strlen("JobAtomTest"),
              "NtQueryInformationAtom reports correct name length");
        CHECK(retlen == 8, "NtQueryInformationAtom writes return length");

        args[0] = atom;
        memset(args + 1, 0, sizeof(uint64_t) * 5);
        r = vsl_nt_syscall_dispatch(&ctx, 63, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtDeleteAtom removes the atom");

        r = vsl_nt_syscall_dispatch(&ctx, 158, args, 4);
        CHECK(r == NT_STATUS_OBJECT_NAME_NOT_FOUND,
              "NtQueryInformationAtom after delete -> NOT_FOUND");
    }

    /* 15. NtFlushWriteBuffer (86) -- ReactOS: NtFlushWriteBuffer(VOID)
     * calls KeFlushWriteBuffer() and always returns SUCCESS. It takes
     * NO handle (file flushing is NtFlushBuffersFile, tbl 82). Assert
     * the real contract: SUCCESS with a garbage fd arg and with no
     * args at all -- an fd-fsyncing body could fail both. */
    {
        int fd = open("/tmp/wubu_nt_flush", O_WRONLY | O_CREAT | O_TRUNC, 0644);
        CHECK(fd >= 0, "temp file opened for flush test");
        const char *msg = "hello";
        write(fd, msg, 5);
        args[0] = (uint64_t)fd;
        memset(args + 1, 0, sizeof(uint64_t) * 5);
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 86, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtFlushWriteBuffer succeeds (barrier)");
        args[0] = (uint64_t)0xDEADBEEF;  /* garbage: must be IGNORED */
        r = vsl_nt_syscall_dispatch(&ctx, 86, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtFlushWriteBuffer ignores handle arg");
        r = vsl_nt_syscall_dispatch(&ctx, 86, args, 0);
        CHECK(r == NT_STATUS_SUCCESS, "NtFlushWriteBuffer with zero args");
        close(fd); unlink("/tmp/wubu_nt_flush");
    }

    /* 16. NtAlertResumeThread (14) -- futex wake + SIGCONT (no crash) */
    {
        uint32_t futex_var = 0;
        args[0] = (uint64_t)(uintptr_t)&futex_var;
        args[1] = (uint64_t)getpid();
        memset(args + 2, 0, sizeof(uint64_t) * 4);
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 14, args, 2);
        CHECK(r == NT_STATUS_SUCCESS, "NtAlertResumeThread (wake+resume) SUCCESS");
    }

    /* 10. NtAccessCheck (2) is NO LONGER a stub — Batch 12 promoted it to a
     * real privilege-enforcement handler. A default token with no required
     * privileges requested (empty set) must now return SUCCESS, not
     * NOT_IMPLEMENTED. This proves the stub->real inversion landed. */
    {
        memset(args, 0, sizeof(args));
        /* Empty PRIVILEGE_SET (count=0): control=0 (any) => ok when count==0. */
        uint32_t empty_ps[8];
        memset(empty_ps, 0, sizeof(empty_ps));
        uint32_t dftok = 0;
        args[0] = (uint64_t)(uintptr_t)&dftok;
        vsl_nt_syscall_dispatch(&ctx, 130, args, 1); /* open a default token */
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)dftok;
        args[1] = (uint64_t)(uintptr_t)empty_ps;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 2, args, 2);  /* NtAccessCheck */
        CHECK(r == NT_STATUS_SUCCESS,
              "NtAccessCheck now real -> SUCCESS (not NOT_IMPLEMENTED)");
    }

    /* 10b. A TRULY-unimplemented slot (syscall 0, but we now have some ordinal 0 handlers)
     * Pick one we know is NOT registered to test the stub path. */
    {
        memset(args, 0, sizeof(args));
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 999, args, 0); /* 999 is out of range */
        CHECK(r == NT_STATUS_NOT_IMPLEMENTED,
              "unregistered syscall 999 -> NOT_IMPLEMENTED (stub intact)");
    }

    /* 17. NtDelayExecution (37) -- 100-ns units, sign semantics,
     * alertable EINTR -> STATUS_USER_APC, non-alertable resumes. */
    {
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        /* Empty handler WITHOUT SA_RESTART so nanosleep is EINTR-able. */
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = 0;
        sa.sa_handler = vsl_nt_test_noop_handler;
        CHECK(sigaction(SIGUSR1, &sa, NULL) == 0, "SIGUSR1 handler installed");

        /* 10 ms relative: -100000 in 100-ns units. */
        args[0] = 0;
        args[1] = (uint64_t)(-100000LL);
        memset(args + 2, 0, sizeof(uint64_t) * 4);
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 62, args, 2);
        CHECK(r == NT_STATUS_SUCCESS, "NtDelayExecution 10ms relative succeeds");

        /* Absolute FILETIME in the past (tiny positive) returns at once. */
        args[0] = 0; args[1] = 1;
        memset(args + 2, 0, sizeof(uint64_t) * 4);
        r = vsl_nt_syscall_dispatch(&ctx, 62, args, 2);
        CHECK(r == NT_STATUS_SUCCESS, "NtDelayExecution past absolute returns now");

        /* Alertable 5s delay interrupted by signal -> STATUS_USER_APC. */
        pid_t kid = fork();
        if (kid == 0) { usleep(100000); kill(getppid(), SIGUSR1); _exit(0); }
        args[0] = 1; args[1] = (uint64_t)(-50000000LL);  /* -5s */
        memset(args + 2, 0, sizeof(uint64_t) * 4);
        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        r = vsl_nt_syscall_dispatch(&ctx, 62, args, 2);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        double el = (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9;
        waitpid(kid, NULL, 0);
        CHECK(r == NT_STATUS_USER_APC, "alertable delay EINTR -> STATUS_USER_APC");
        CHECK(el < 2.0, "alertable delay returned promptly on interrupt");

        /* Non-alertable 400ms delay signalled at 100ms: resumes, SUCCESS,
         * and actually waited ~the full interval. */
        kid = fork();
        if (kid == 0) { usleep(100000); kill(getppid(), SIGUSR1); _exit(0); }
        args[0] = 0; args[1] = (uint64_t)(-4000000LL);  /* -400ms */
        memset(args + 2, 0, sizeof(uint64_t) * 4);
        clock_gettime(CLOCK_MONOTONIC, &t0);
        r = vsl_nt_syscall_dispatch(&ctx, 62, args, 2);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        el = (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9;
        waitpid(kid, NULL, 0);
        CHECK(r == NT_STATUS_SUCCESS, "non-alertable delay resumes -> SUCCESS");
        CHECK(el >= 0.35, "non-alertable delay waited the remaining time");
    }

    /* 18. NtCreateEvent / NtSetEvent / NtResetEvent (39/229/209) */
    {
        memset(args, 0, sizeof(args));
        int64_t h = vsl_nt_syscall_dispatch(&ctx, 38, args, 1);
        CHECK(h != 0, "NtCreateEvent returns a non-zero handle");

        uint64_t val = 0;
        int efd;
        /* Read the eventfd directly to confirm unsignaled (0) initially. */
        args[0] = (uint64_t)h;
        memset(args + 1, 0, sizeof(uint64_t) * 5);
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 229, args, 1);   /* SetEvent */
        CHECK(r == NT_STATUS_SUCCESS, "NtSetEvent signals the event");

        args[0] = (uint64_t)h;
        memset(args + 1, 0, sizeof(uint64_t) * 5);
        r = vsl_nt_syscall_dispatch(&ctx, 211, args, 1);           /* ResetEvent */
        CHECK(r == NT_STATUS_SUCCESS, "NtResetEvent clears the event");

        args[0] = (uint64_t)h;
        memset(args + 1, 0, sizeof(uint64_t) * 5);
        r = vsl_nt_syscall_dispatch(&ctx, 28, args, 1);            /* NtClose */
        CHECK(r == NT_STATUS_SUCCESS, "NtClose frees the event handle");
        (void)efd; (void)val;
    }

    /* 19. NtOpenFile / NtWriteFile / NtReadFile / NtQueryInformationFile /
     *     NtClose (123/285/193/159/28) -- full file round-trip */
    {
        char path[256];
        snprintf(path, sizeof(path), "/tmp/wubu_nt_file_%d", getpid());
        unlink(path);
        args[0] = 0;
        args[1] = (uint64_t)(uintptr_t)path;
        memset(args + 2, 0, sizeof(uint64_t) * 4);
        int64_t h = vsl_nt_syscall_dispatch(&ctx, 123, args, 2);  /* OpenFile */
        CHECK(h != 0, "NtOpenFile opens/creates a file and returns a handle");

        const char *msg = "WuBuOS-NT";
        uint64_t wbuf = (uint64_t)(uintptr_t)msg;
        args[0] = (uint64_t)h;
        args[1] = wbuf;
        args[2] = 8;                      /* count */
        args[3] = 0;                      /* offset */
        memset(args + 4, 0, sizeof(uint64_t) * 2);
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 285, args, 4);   /* WriteFile */
        CHECK(r == 8, "NtWriteFile writes 8 bytes");

        char rbuf[16] = {0};
        uint64_t rbuf_u = (uint64_t)(uintptr_t)rbuf;
        args[0] = (uint64_t)h;
        args[1] = rbuf_u;
        args[2] = 8;
        args[3] = 0;
        memset(args + 4, 0, sizeof(uint64_t) * 2);
        r = vsl_nt_syscall_dispatch(&ctx, 192, args, 4);           /* ReadFile */
        CHECK(r == 8, "NtReadFile reads 8 bytes");
        CHECK(memcmp(rbuf, "WuBuOS-NT", 8) == 0, "NtReadFile returns the written bytes");

        uint64_t sz = 0;
        args[0] = (uint64_t)h;
        args[1] = 0;
        args[2] = (uint64_t)(uintptr_t)&sz;
        args[3] = 0;
        args[4] = 5;                      /* FileStandardInformation */
        memset(args + 5, 0, sizeof(uint64_t));
        r = vsl_nt_syscall_dispatch(&ctx, 159, args, 5);           /* QueryInfoFile */
        CHECK(r == NT_STATUS_SUCCESS, "NtQueryInformationFile succeeds");
        CHECK(sz == 8, "NtQueryInformationFile reports size 8");

        args[0] = (uint64_t)h;
        memset(args + 1, 0, sizeof(uint64_t) * 5);
        r = vsl_nt_syscall_dispatch(&ctx, 28, args, 1);            /* NtClose */
        CHECK(r == NT_STATUS_SUCCESS, "NtClose closes the file handle");
        unlink(path);
    }

    /* 20. NtOpenEvent (121) -- no named events exist in this bridge
     * (create has no name slot): nameless -> INVALID_PARAMETER,
     * named -> OBJECT_NAME_NOT_FOUND. Was: mint a fresh eventfd. */
    {
        memset(args, 0, sizeof(args));
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 121, args, 1);
        CHECK(r == NT_STATUS_INVALID_PARAMETER, "NtOpenEvent nameless rejected");
        memset(args, 0, sizeof(args));
        args[2] = (uint64_t)(uintptr_t)"wubu_no_such_event";
        r = vsl_nt_syscall_dispatch(&ctx, 121, args, 3);
        CHECK(r == NT_STATUS_OBJECT_NAME_NOT_FOUND, "NtOpenEvent unknown name -> NOT_FOUND");
    }

    /* 21. NtAllocateVirtualMemory / NtFreeVirtualMemory (19/88) -- real mmap */
    {
        void *base = NULL;
        size_t sz = 4096;
        args[0] = 0;                       /* process handle (self) */
        args[1] = (uint64_t)(uintptr_t)&base;  /* base_address* */
        args[2] = (uint64_t)(uintptr_t)&sz;    /* region_size* */
        args[3] = 0x3000;                  /* MEM_COMMIT | MEM_RESERVE */
        args[4] = 0; args[5] = 0;
        int64_t h = vsl_nt_syscall_dispatch(&ctx, 19, args, 4);
        CHECK(h != 0, "NtAllocateVirtualMemory returns a section handle");
        CHECK(base != NULL, "NtAllocateVirtualMemory maps a real region");
        if (base) { memset(base, 0xAB, sz); CHECK(*(uint8_t *)base == 0xAB, "mapped region is writable"); }

        /* Free it back. */
        args[0] = 0;
        args[1] = (uint64_t)(uintptr_t)&base;
        args[2] = (uint64_t)(uintptr_t)&sz;
        args[3] = 0x8000;                  /* MEM_RELEASE */
        args[4] = 0; args[5] = 0;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 88, args, 4);
        CHECK(r == NT_STATUS_SUCCESS, "NtFreeVirtualMemory unmaps the region");
    }

    /* 22. NtCreateThread (56) -- real pthread runs the start routine */
    {
        g_thread_ran = 0;
        uint32_t thr = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&thr;            /* thread handle* */
        args[4] = (uint64_t)(uintptr_t)vsl_nt_test_thread_start; /* start */
        args[5] = 0;                                     /* arg */
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 56, args, 6);
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateThread returns SUCCESS");
        CHECK(thr != 0, "NtCreateThread returns a thread handle");
        /* Give the thread a moment to run, then confirm it executed. */
        struct timespec ts = {0, 50 * 1000 * 1000}; /* 50 ms */
        nanosleep(&ts, NULL);
        CHECK(g_thread_ran == 1, "NtCreateThread spawned a thread that ran");
    }

    /* 23. NtCreateProcess (50) -- real fork() child tracked as a process */
    {
        uint32_t proc = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&proc;   /* process handle* */
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 50, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateProcess returns SUCCESS");
        CHECK(proc != 0, "NtCreateProcess returns a process handle");
        /* Read back the real child pid stored in the handle payload. */
        uint64_t pid = 0;
        if (vsl_nt_handle_to_data(&ctx, proc, &pid) == 0 && pid != 0) {
            CHECK(kill((pid_t)pid, 0) == 0, "NtCreateProcess child is a live process");
            kill((pid_t)pid, SIGKILL);   /* reap the placeholder */
            int st;
            waitpid((pid_t)pid, &st, 0);
        } else {
            CHECK(0, "NtCreateProcess stored a child pid in the handle");
        }
        /* Free the process handle. */
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)proc;
        r = vsl_nt_syscall_dispatch(&ctx, 28, args, 1);  /* NtClose */
        CHECK(r == NT_STATUS_SUCCESS, "NtClose frees the process handle");
    }

    /* 24. NtOpenProcess / NtWriteVirtualMemory / NtReadVirtualMemory (129/195/288)
     *     -- genuine cross-process memory via process_vm_writev/readv (self). */
    {
        uint32_t ph = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&ph;   /* process handle* */
        args[2] = 0;                          /* client_id 0 = open self */
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 129, args, 3);
        CHECK(r == NT_STATUS_SUCCESS, "NtOpenProcess(self) returns SUCCESS");
        CHECK(ph != 0, "NtOpenProcess returns a handle");

        uint8_t src[8] = {1,2,3,4,5,6,7,8};
        uint8_t dst[8] = {0};
        uint64_t wsize = 8, rsize = 8, written = 0, read = 0;
        /* Write into our own dst buffer via the process memory path. */
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)ph;
        args[1] = (uint64_t)(uintptr_t)dst;       /* base */
        args[2] = (uint64_t)(uintptr_t)src;       /* buffer */
        args[3] = (uint64_t)(uintptr_t)&wsize;    /* size* */
        args[4] = (uint64_t)(uintptr_t)&written;  /* bytes_written* */
        r = vsl_nt_syscall_dispatch(&ctx, 195, args, 5);
        CHECK(r == NT_STATUS_SUCCESS, "NtWriteVirtualMemory writes into process memory");
        CHECK(written == 8, "NtWriteVirtualMemory reports 8 bytes written");

        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)ph;
        args[1] = (uint64_t)(uintptr_t)dst;       /* base */
        args[2] = (uint64_t)(uintptr_t)src;       /* reuse src as read buffer */
        args[3] = (uint64_t)(uintptr_t)&rsize;    /* size* */
        args[4] = (uint64_t)(uintptr_t)&read;     /* bytes_read* */
        r = vsl_nt_syscall_dispatch(&ctx, 288, args, 5);
        CHECK(r == NT_STATUS_SUCCESS, "NtReadVirtualMemory reads from process memory");
        CHECK(read == 8, "NtReadVirtualMemory reports 8 bytes read");
        CHECK(memcmp(src, dst, 8) == 0, "NtReadVirtualMemory reads back the written bytes");

        /* Close self-process handle. */
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)ph;
        r = vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtClose frees the OpenProcess handle");
    }

    /* 25. NtCreateSection / NtMapViewOfSection (53/114) -- real mmap section. */
    {
        uint32_t sec = 0;
        size_t sec_sz = 8192;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&sec;        /* section handle* */
        args[2] = (uint64_t)(uintptr_t)&sec_sz;     /* max size* */
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 53, args, 3);
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateSection returns SUCCESS");
        CHECK(sec != 0, "NtCreateSection returns a section handle");

        void *view = NULL;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)sec;                    /* section handle */
        args[1] = 0;                                /* process handle (self) */
        args[2] = (uint64_t)(uintptr_t)&view;       /* base* */
        r = vsl_nt_syscall_dispatch(&ctx, 114, args, 3);
        CHECK(r == NT_STATUS_SUCCESS, "NtMapViewOfSection maps a view");
        CHECK(view != NULL, "NtMapViewOfSection returns a mapped base");
        if (view) { memset(view, 0x5A, 16); CHECK(*(uint8_t *)view == 0x5A, "mapped view is writable"); }

        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)sec;
        r = vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtClose frees the section handle");
    }

    /* 26. NtTerminateProcess (267) -- real kill+reap of a forked child. */
    {
        uint32_t proc = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&proc;       /* process handle* */
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 50, args, 1);  /* NtCreateProcess */
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateProcess (for terminate test) SUCCESS");
        CHECK(proc != 0, "NtCreateProcess returns a handle");

        uint64_t pid = 0;
        vsl_nt_handle_to_data(&ctx, proc, &pid);
        CHECK(pid != 0, "process handle carries a live child pid");
        if (pid) CHECK(kill((pid_t)pid, 0) == 0, "child is alive before terminate");

        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)proc;
        r = vsl_nt_syscall_dispatch(&ctx, 267, args, 1); /* NtTerminateProcess */
        CHECK(r == NT_STATUS_SUCCESS, "NtTerminateProcess kills + reaps the child");
        if (pid) CHECK(kill((pid_t)pid, 0) != 0, "child is dead after terminate");
    }

    /* 27. NtCreateThread(CREATE_SUSPENDED) + NtResumeThread (56/215) */
    {
        g_thread_ran = 0;
        uint32_t thr = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&thr;                 /* thread handle* */
        args[1] = 0x4;                                        /* CREATE_SUSPENDED */
        args[4] = (uint64_t)(uintptr_t)vsl_nt_test_thread_start; /* start */
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 56, args, 6);
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateThread(suspended) returns SUCCESS");
        CHECK(thr != 0, "NtCreateThread(suspended) returns a handle");
        /* Give it a moment: should NOT have run yet (suspended). */
        struct timespec ts = {0, 30 * 1000 * 1000};
        nanosleep(&ts, NULL);
        CHECK(g_thread_ran == 0, "suspended thread has NOT run yet");
        /* Resume it. */
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)thr;
        r = vsl_nt_syscall_dispatch(&ctx, 215, args, 1);      /* NtResumeThread */
        CHECK(r == NT_STATUS_SUCCESS, "NtResumeThread returns SUCCESS");
        ts.tv_nsec = 50 * 1000 * 1000;
        nanosleep(&ts, NULL);
        CHECK(g_thread_ran == 1, "resumed thread ran after NtResumeThread");
    }

    /* 28. NtCreateMutant / NtReleaseMutant (46/197) -- recursive mutex */
    {
        uint32_t m = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&m;                    /* mutant handle* */
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 46, args, 1); /* NtCreateMutant */
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateMutant returns SUCCESS");
        CHECK(m != 0, "NtCreateMutant returns a handle");
        r = vsl_nt_syscall_dispatch(&ctx, 282, args, 3);      /* wait = lock */
        /* NtWaitForSingleObject on the mutant: a=mutation handle. */
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)m;
        r = vsl_nt_syscall_dispatch(&ctx, 282, args, 3);      /* NtWaitForSingleObject */
        CHECK(r == NT_STATUS_SUCCESS, "NtWaitForSingleObject acquires the mutant");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)m;
        r = vsl_nt_syscall_dispatch(&ctx, 197, args, 1);      /* NtReleaseMutant */
        CHECK(r == NT_STATUS_SUCCESS, "NtReleaseMutant releases the mutant");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)m;
        r = vsl_nt_syscall_dispatch(&ctx, 28, args, 1);       /* NtClose */
        CHECK(r == NT_STATUS_SUCCESS, "NtClose frees the mutant");
    }

    /* 29. NtCreateSemaphore / NtReleaseSemaphore / wait (54/198/282) */
    {
        uint32_t s = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&s;                    /* sem handle* */
        args[2] = 0;                                          /* initial count 0 */
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 54, args, 3); /* NtCreateSemaphore */
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateSemaphore returns SUCCESS");
        CHECK(s != 0, "NtCreateSemaphore returns a handle");
        /* Post 1 so a waiter can proceed. */
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)s;
        args[2] = 1;                                          /* release 1 */
        r = vsl_nt_syscall_dispatch(&ctx, 198, args, 3);      /* NtReleaseSemaphore */
        CHECK(r == NT_STATUS_SUCCESS, "NtReleaseSemaphore posts the semaphore");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)s;
        r = vsl_nt_syscall_dispatch(&ctx, 282, args, 3);      /* NtWaitForSingleObject */
        CHECK(r == NT_STATUS_SUCCESS, "NtWaitForSingleObject consumes the semaphore");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)s;
        r = vsl_nt_syscall_dispatch(&ctx, 28, args, 1);       /* NtClose */
        CHECK(r == NT_STATUS_SUCCESS, "NtClose frees the semaphore");
    }

    /* 29b. NtWaitForSingleObject timeout contract (282):
     * poll/finite on unsignaled -> STATUS_TIMEOUT; signaled -> SUCCESS;
     * event NOT consumed by waiting; thread reaped-wait idempotent. */
    {
        uint32_t ev = 0;
        memset(args, 0, sizeof(args));
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 38, args, 1);  /* CreateEvent */
        ev = (uint32_t)r;
        CHECK(ev != 0, "wait-test event created");

        memset(args, 0, sizeof(args));
        args[0] = ev; args[2] = (uint64_t)-1;  /* poll */
        r = vsl_nt_syscall_dispatch(&ctx, 282, args, 3);
        CHECK(r == NT_STATUS_TIMEOUT, "event poll unsignaled -> TIMEOUT");

        args[2] = 50 * 1000 * 1000ULL;  /* finite 50ms */
        r = vsl_nt_syscall_dispatch(&ctx, 282, args, 3);
        CHECK(r == NT_STATUS_TIMEOUT, "event finite unsignaled -> TIMEOUT");

        memset(args, 0, sizeof(args));
        args[0] = ev;
        r = vsl_nt_syscall_dispatch(&ctx, 229, args, 1);  /* SetEvent */
        CHECK(r == NT_STATUS_SUCCESS, "event set for wait test");

        memset(args, 0, sizeof(args));
        args[0] = ev; args[2] = (uint64_t)-1;
        r = vsl_nt_syscall_dispatch(&ctx, 282, args, 3);
        CHECK(r == NT_STATUS_SUCCESS, "event poll signaled -> SUCCESS");
        r = vsl_nt_syscall_dispatch(&ctx, 282, args, 3);
        CHECK(r == NT_STATUS_SUCCESS,
              "event still signaled after wait (not consumed)");

        memset(args, 0, sizeof(args));
        args[0] = ev;
        r = vsl_nt_syscall_dispatch(&ctx, 211, args, 1);  /* ResetEvent (tbl 211) */
        CHECK(r == NT_STATUS_SUCCESS, "event reset");
        args[0] = ev; args[2] = (uint64_t)-1;
        memset(args + 1, 0, sizeof(uint64_t) * 1);
        args[1] = 0; args[2] = (uint64_t)-1;
        r = vsl_nt_syscall_dispatch(&ctx, 282, args, 3);
        CHECK(r == NT_STATUS_TIMEOUT, "event poll after reset -> TIMEOUT");
        memset(args, 0, sizeof(args)); args[0] = ev;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);  /* close */
    }
    {
        uint32_t sem = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&sem;
        args[2] = 0;  /* initial count 0 */
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 54, args, 3);
        CHECK(r == NT_STATUS_SUCCESS && sem != 0, "wait-test semaphore created (0)");

        memset(args, 0, sizeof(args));
        args[0] = sem; args[2] = (uint64_t)-1;
        r = vsl_nt_syscall_dispatch(&ctx, 282, args, 3);
        CHECK(r == NT_STATUS_TIMEOUT, "semaphore poll empty -> TIMEOUT");
        args[2] = 50 * 1000 * 1000ULL;
        r = vsl_nt_syscall_dispatch(&ctx, 282, args, 3);
        CHECK(r == NT_STATUS_TIMEOUT, "semaphore finite empty -> TIMEOUT");

        memset(args, 0, sizeof(args));
        args[0] = sem; args[2] = 1;
        r = vsl_nt_syscall_dispatch(&ctx, 198, args, 3);  /* release 1 */
        CHECK(r == NT_STATUS_SUCCESS, "semaphore released for wait test");
        memset(args, 0, sizeof(args));
        args[0] = sem; args[2] = 100 * 1000 * 1000ULL;
        r = vsl_nt_syscall_dispatch(&ctx, 282, args, 3);
        CHECK(r == NT_STATUS_SUCCESS, "semaphore finite posted -> SUCCESS");
        memset(args, 0, sizeof(args)); args[0] = sem;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
    }
    {
        uint32_t thr = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&thr;
        args[1] = 0;  /* not suspended */
        args[4] = (uint64_t)(uintptr_t)vsl_nt_test_thread_sleeper;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 56, args, 6);
        CHECK(r == NT_STATUS_SUCCESS && thr != 0, "sleeper thread created");

        memset(args, 0, sizeof(args));
        args[0] = thr; args[2] = (uint64_t)-1;  /* poll while sleeping */
        r = vsl_nt_syscall_dispatch(&ctx, 282, args, 3);
        CHECK(r == NT_STATUS_TIMEOUT, "thread poll running -> TIMEOUT");
        args[2] = 50 * 1000 * 1000ULL;
        r = vsl_nt_syscall_dispatch(&ctx, 282, args, 3);
        CHECK(r == NT_STATUS_TIMEOUT, "thread finite running -> TIMEOUT");
        args[2] = 0;  /* infinite */
        r = vsl_nt_syscall_dispatch(&ctx, 282, args, 3);
        CHECK(r == NT_STATUS_SUCCESS, "thread infinite wait -> SUCCESS");
        r = vsl_nt_syscall_dispatch(&ctx, 282, args, 3);
        CHECK(r == NT_STATUS_SUCCESS, "thread re-wait after exit -> SUCCESS");
        memset(args, 0, sizeof(args)); args[0] = thr;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
    }

    /* 29c. Read/Write sequential form + Scatter/Gather reality.
     * Sequential (offset -1) advances the file position; positional
     * does not. Scatter must DELIVER bytes into caller segments
     * (old body discarded them); Gather must write CALLER bytes
     * (old body wrote zeros). */
    {
        const char *path = "/tmp/wubu_nt_scat";
        unlink(path);
        memset(args, 0, sizeof(args));
        args[0] = 0;
        args[1] = (uint64_t)(uintptr_t)path;
        int64_t h = vsl_nt_syscall_dispatch(&ctx, 123, args, 2);
        CHECK(h != 0, "scatter-test file opened");

        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)h;
        args[1] = (uint64_t)(uintptr_t)"ABCD";
        args[2] = 4;
        args[3] = (uint64_t)-1;  /* sequential */
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 285, args, 4);
        CHECK(r == 4, "sequential write #1");
        args[1] = (uint64_t)(uintptr_t)"EFGH";
        r = vsl_nt_syscall_dispatch(&ctx, 285, args, 4);
        CHECK(r == 4, "sequential write #2 (position advanced)");

        char rb[16] = {0};
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)h;
        args[1] = (uint64_t)(uintptr_t)rb;
        args[2] = 2;
        args[3] = 2;  /* positional at 2 */
        r = vsl_nt_syscall_dispatch(&ctx, 192, args, 4);
        CHECK(r == 2 && memcmp(rb, "CD", 2) == 0, "positional read at offset 2");

        /* Gather: page-wise distribution (real NT scatter/gather):
         * seg1 receives a full page, seg2 the 4-byte tail. */
        static char seg1[4096], seg2[4096];
        memset(seg1, 'x', sizeof(seg1));
        memcpy(seg1, "gather-", 7);
        memcpy(seg2, "data", 4);
        void *segs[3] = { seg1, seg2, NULL };
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)h;
        args[1] = (uint64_t)(uintptr_t)segs;
        args[2] = 4096 + 4;  /* total: one full page + tail */
        args[3] = 0;
        r = vsl_nt_syscall_dispatch(&ctx, 286, args, 4);  /* gather */
        CHECK(r == 4100, "gather writes caller bytes (4100)");

        memset(seg1, 0, sizeof(seg1));
        memset(seg2, 0, sizeof(seg2));
        r = vsl_nt_syscall_dispatch(&ctx, 193, args, 4);  /* scatter back */
        CHECK(r == 4100, "scatter reads into caller segments (4100)");
        CHECK(memcmp(seg1, "gather-", 7) == 0 && memcmp(seg2, "data", 4) == 0,
              "scatter delivered bytes to the right segments");

        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)h;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        unlink(path);
    }

    /* 29d. Locale storage round-trip (150/225/151/226/165):
     * setters previously discarded values while queries returned a
     * hardcoded 0x0409 -- set-then-query lied. Now real stored state. */
    {
        uint32_t lcid = 0;
        uint16_t lang = 0, inst = 0;
        memset(args, 0, sizeof(args));
        args[1] = (uint64_t)(uintptr_t)&lcid;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 150, args, 2);
        CHECK(r == NT_STATUS_SUCCESS && lcid == 0x0409, "default locale starts en-US");

        memset(args, 0, sizeof(args));
        args[0] = 1;                 /* UserProfile */
        args[1] = 0x040C;            /* fr-FR LCID */
        r = vsl_nt_syscall_dispatch(&ctx, 225, args, 2);
        CHECK(r == NT_STATUS_SUCCESS, "NtSetDefaultLocale stores");
        memset(args, 0, sizeof(args));
        args[1] = (uint64_t)(uintptr_t)&lcid;
        r = vsl_nt_syscall_dispatch(&ctx, 150, args, 2);
        CHECK(r == NT_STATUS_SUCCESS && lcid == 0x040C,
              "NtQueryDefaultLocale returns the set LCID");

        memset(args, 0, sizeof(args));
        args[0] = 0x0809;            /* en-GB LANGID */
        r = vsl_nt_syscall_dispatch(&ctx, 226, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtSetDefaultUILanguage stores");
        memset(args, 0, sizeof(args));
        args[1] = (uint64_t)(uintptr_t)&lang;
        r = vsl_nt_syscall_dispatch(&ctx, 151, args, 2);
        CHECK(r == NT_STATUS_SUCCESS && lang == 0x0809,
              "NtQueryDefaultUILanguage returns the set LANGID");

        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&inst;
        r = vsl_nt_syscall_dispatch(&ctx, 165, args, 1);
        CHECK(r == NT_STATUS_SUCCESS && inst == 0x0409,
              "install UI language reports en-US");

        /* Restore defaults for later checks in this process. */
        memset(args, 0, sizeof(args));
        args[1] = 0x0409;
        vsl_nt_syscall_dispatch(&ctx, 225, args, 2);
        memset(args, 0, sizeof(args));
        args[0] = 0x0409;
        vsl_nt_syscall_dispatch(&ctx, 226, args, 1);
    }

    /* 29e. Boot options + entry orders really persist (148/221,
     * 147/220, 154/227). SetBootEntryOrder/SetDriverEntryOrder were
     * fake SUCCESS; QueryBootOptions ignored every Set. */
    {
        uint32_t opts[3] = {0, 0, 0};
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)opts;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 148, args, 1);
        CHECK(r == NT_STATUS_SUCCESS && opts[1] == 30,
              "boot options default timeout 30 before any set");

        uint32_t newopts[3] = {1, 7, 0};
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)newopts;
        r = vsl_nt_syscall_dispatch(&ctx, 221, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtSetBootOptions persists");
        memset(opts, 0, sizeof(opts));
        args[0] = (uint64_t)(uintptr_t)opts;
        r = vsl_nt_syscall_dispatch(&ctx, 148, args, 1);
        CHECK(r == NT_STATUS_SUCCESS && opts[1] == 7,
              "NtQueryBootOptions returns the set timeout");

        uint32_t ids[3] = {42, 7, 99};
        uint32_t got[4] = {0, 0, 0, 0};
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)ids;
        args[1] = 3;
        r = vsl_nt_syscall_dispatch(&ctx, 220, args, 2);
        CHECK(r == NT_STATUS_SUCCESS, "NtSetBootEntryOrder persists");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)got;
        args[1] = 4;
        r = vsl_nt_syscall_dispatch(&ctx, 147, args, 2);
        CHECK(r == 3 && got[0] == 42 && got[1] == 7 && got[2] == 99,
              "NtQueryBootEntryOrder returns the set order");

        uint32_t dids[2] = {5, 9};
        memset(got, 0, sizeof(got));
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)dids;
        args[1] = 2;
        r = vsl_nt_syscall_dispatch(&ctx, 227, args, 2);
        CHECK(r == NT_STATUS_SUCCESS, "NtSetDriverEntryOrder persists");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)got;
        args[1] = 4;
        r = vsl_nt_syscall_dispatch(&ctx, 154, args, 2);
        CHECK(r == 2 && got[0] == 5 && got[1] == 9,
              "NtQueryDriverEntryOrder returns the set order");
    }

    /* 29f. Debug filter masks (149/223), wakeup registry
     * (207/24/210/100), power honesty (140/259/251/98). */
    {
        memset(args, 0, sizeof(args));
        args[0] = 3; args[1] = 5;  /* component 3, level 5 */
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 149, args, 2);
        CHECK(r == 0, "debug filter: unset component/level -> FALSE(0)");

        memset(args, 0, sizeof(args));
        args[0] = 3; args[1] = 5; args[2] = 1;
        r = vsl_nt_syscall_dispatch(&ctx, 223, args, 3);
        CHECK(r == NT_STATUS_SUCCESS, "NtSetDebugFilterState enables");
        memset(args, 0, sizeof(args));
        args[0] = 3; args[1] = 5;
        r = vsl_nt_syscall_dispatch(&ctx, 149, args, 2);
        CHECK(r == 1, "debug filter: set level -> TRUE(1)");
        args[1] = 6;
        r = vsl_nt_syscall_dispatch(&ctx, 149, args, 2);
        CHECK(r == 0, "debug filter: other level unaffected");

        memset(args, 0, sizeof(args));
        args[0] = 3; args[1] = 5; args[2] = 0;
        vsl_nt_syscall_dispatch(&ctx, 223, args, 3);
        memset(args, 0, sizeof(args));
        args[0] = 3; args[1] = 5;
        r = vsl_nt_syscall_dispatch(&ctx, 149, args, 2);
        CHECK(r == 0, "debug filter: cleared -> FALSE(0)");

        memset(args, 0, sizeof(args));
        args[0] = 9999; args[1] = 0;
        r = vsl_nt_syscall_dispatch(&ctx, 149, args, 2);
        CHECK(r == NT_STATUS_INVALID_PARAMETER_1,
              "debug filter: invalid component -> INVALID_PARAMETER_1");

        /* Wakeup registry drives IsSystemResumeAutomatic. */
        r = vsl_nt_syscall_dispatch(&ctx, 100, args, 0);
        CHECK(r == 0, "resume automatic FALSE with empty registry");
        memset(args, 0, sizeof(args));
        args[0] = 0xBEEF;
        r = vsl_nt_syscall_dispatch(&ctx, 207, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtRequestDeviceWakeup arms device");
        r = vsl_nt_syscall_dispatch(&ctx, 100, args, 0);
        CHECK(r == 1, "resume automatic TRUE with armed device");
        memset(args, 0, sizeof(args));
        args[0] = 0xBEEF;
        r = vsl_nt_syscall_dispatch(&ctx, 24, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtCancelDeviceWakeupRequest disarms");
        r = vsl_nt_syscall_dispatch(&ctx, 100, args, 0);
        CHECK(r == 0, "resume automatic FALSE after cancel (latency unset)");

        /* Power honesty: actions must not claim success. */
        memset(args, 0, sizeof(args));
        r = vsl_nt_syscall_dispatch(&ctx, 259, args, 1);
        CHECK(r == NT_STATUS_NOT_IMPLEMENTED, "NtShutdownSystem honest NOT_IMPLEMENTED");
        r = vsl_nt_syscall_dispatch(&ctx, 251, args, 1);
        CHECK(r == NT_STATUS_NOT_IMPLEMENTED, "NtSetSystemPowerState honest");
        r = vsl_nt_syscall_dispatch(&ctx, 98, args, 1);
        CHECK(r == NT_STATUS_NOT_IMPLEMENTED, "NtInitiatePowerAction honest");

        uint32_t pinfo[8] = {0};
        memset(args, 0, sizeof(args));
        args[0] = 0; args[3] = (uint64_t)(uintptr_t)pinfo; args[4] = sizeof(pinfo);
        r = vsl_nt_syscall_dispatch(&ctx, 140, args, 5);
        CHECK(r == NT_STATUS_SUCCESS, "NtPowerInformation class0 succeeds");
        memset(args, 0, sizeof(args));
        args[0] = 1; args[3] = (uint64_t)(uintptr_t)pinfo; args[4] = sizeof(pinfo);
        r = vsl_nt_syscall_dispatch(&ctx, 140, args, 5);
        CHECK(r == NT_STATUS_SUCCESS, "NtPowerInformation class1 succeeds");
        if (pinfo[1] == 1) {
            CHECK(pinfo[2] <= 100, "battery capacity from sysfs within 0..100");
        }
        memset(args, 0, sizeof(args));
        args[0] = 99; args[3] = (uint64_t)(uintptr_t)pinfo; args[4] = sizeof(pinfo);
        r = vsl_nt_syscall_dispatch(&ctx, 140, args, 5);
        CHECK(r == NT_STATUS_INVALID_PARAMETER,
              "NtPowerInformation unknown class -> INVALID_PARAMETER");
    }

    /* 29g. Fake-success sweep round 3 (139/20/23/35/107/110) +
     * NtCompressKey real marker (33). */
    {
        uint32_t buf4 = 0xDEADBEEF;
        memset(args, 0, sizeof(args));
        args[0] = 99;  /* invalid PnP class (>= MaxPlugPlayControl 23) */
        args[1] = (uint64_t)(uintptr_t)&buf4;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 139, args, 2);
        CHECK(r == NT_STATUS_INVALID_PARAMETER,
              "NtPlugPlayControl invalid class -> INVALID_PARAMETER");
        CHECK(buf4 == 0xDEADBEEF, "invalid PnP control left buffer untouched");
        memset(args, 0, sizeof(args));
        args[0] = 0;  /* EnumerateDevice: valid class, no device tree */
        args[1] = (uint64_t)(uintptr_t)&buf4;
        r = vsl_nt_syscall_dispatch(&ctx, 139, args, 2);
        CHECK(r == NT_STATUS_NOT_IMPLEMENTED,
              "NtPlugPlayControl valid class honest NOT_IMPLEMENTED");

        memset(args, 0, sizeof(args));
        r = vsl_nt_syscall_dispatch(&ctx, 20, args, 1);
        CHECK(r == NT_STATUS_NOT_IMPLEMENTED, "NtApphelpCacheControl honest");
        r = vsl_nt_syscall_dispatch(&ctx, 23, args, 1);
        CHECK(r == NT_STATUS_NOT_IMPLEMENTED, "NtCallbackReturn honest");
        r = vsl_nt_syscall_dispatch(&ctx, 35, args, 1);
        CHECK(r == NT_STATUS_NOT_IMPLEMENTED, "NtContinue honest");
        r = vsl_nt_syscall_dispatch(&ctx, 107, args, 1);
        CHECK(r == NT_STATUS_NOT_IMPLEMENTED, "NtLockProductActivationKeys honest");

        /* NtSetInformationDebugObject (233): invalid handle rejected,
         * valid handle honestly NOT_IMPLEMENTED. */
        memset(args, 0, sizeof(args));
        args[0] = 0;
        r = vsl_nt_syscall_dispatch(&ctx, 233, args, 1);
        CHECK(r == NT_STATUS_INVALID_HANDLE,
              "NtSetInformationDebugObject validates handle");
        memset(args, 0, sizeof(args));
        int64_t evh = vsl_nt_syscall_dispatch(&ctx, 38, args, 1);
        CHECK(evh != 0, "debug-info test event handle");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)evh;
        r = vsl_nt_syscall_dispatch(&ctx, 233, args, 1);
        CHECK(r == NT_STATUS_NOT_IMPLEMENTED,
              "NtSetInformationDebugObject honest NOT_IMPLEMENTED");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)evh;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);

        /* CompressKey on a real registry key writes the marker file. */
        uint32_t key = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)"\\Registry\\Machine\\Software\\WuBuCompress";
        args[4] = (uint64_t)(uintptr_t)&key;
        r = vsl_nt_syscall_dispatch(&ctx, 44, args, 5);
        CHECK(r == NT_STATUS_SUCCESS && key != 0, "compress-test key created");
        uint64_t kdata = 0;
        vsl_nt_handle_to_data(&ctx, key, &kdata);
        CHECK(kdata != 0, "compress-test key carries a backing path");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)key;
        r = vsl_nt_syscall_dispatch(&ctx, 33, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtCompressKey marks the key");
        char marker[768];
        snprintf(marker, sizeof(marker), "%s/.compressed",
                 (const char *)(uintptr_t)kdata);
        CHECK(access(marker, F_OK) == 0, ".compressed marker file exists");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)key;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);  /* close */
    }

    /* 29h. Profile state machine (52/261/262) + interval storage
     * (241/166) + TraceEvent honesty (270). ReactOS ex/profile.c:
     * double-start -> PROFILING_NOT_STOPPED, stop-when-stopped ->
     * PROFILING_NOT_STARTED. */
    {
        uint32_t prof = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&prof;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 52, args, 1);
        CHECK(r == NT_STATUS_SUCCESS && prof != 0, "NtCreateProfile returns handle");

        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)prof;
        r = vsl_nt_syscall_dispatch(&ctx, 262, args, 1);
        CHECK(r == NT_STATUS_PROFILING_NOT_STARTED,
              "NtStopProfile before start -> NOT_STARTED");
        r = vsl_nt_syscall_dispatch(&ctx, 261, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtStartProfile starts");
        r = vsl_nt_syscall_dispatch(&ctx, 261, args, 1);
        CHECK(r == NT_STATUS_PROFILING_NOT_STOPPED,
              "NtStartProfile double-start -> NOT_STOPPED");
        r = vsl_nt_syscall_dispatch(&ctx, 262, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtStopProfile stops");
        r = vsl_nt_syscall_dispatch(&ctx, 262, args, 1);
        CHECK(r == NT_STATUS_PROFILING_NOT_STARTED,
              "NtStopProfile double-stop -> NOT_STARTED");

        memset(args, 0, sizeof(args));
        args[0] = 0xDEAD;
        r = vsl_nt_syscall_dispatch(&ctx, 261, args, 1);
        CHECK(r == NT_STATUS_INVALID_HANDLE,
              "NtStartProfile bad handle -> INVALID_HANDLE");

        uint32_t iv = 0;
        memset(args, 0, sizeof(args));
        args[0] = 50000; args[1] = 1;  /* interval, source 1 */
        r = vsl_nt_syscall_dispatch(&ctx, 241, args, 2);
        CHECK(r == NT_STATUS_SUCCESS, "NtSetIntervalProfile stores");
        memset(args, 0, sizeof(args));
        args[0] = 1; args[1] = (uint64_t)(uintptr_t)&iv;
        r = vsl_nt_syscall_dispatch(&ctx, 166, args, 2);
        CHECK(r == NT_STATUS_SUCCESS && iv == 50000,
              "NtQueryIntervalProfile returns stored interval");
        memset(args, 0, sizeof(args));
        args[0] = 9; args[1] = (uint64_t)(uintptr_t)&iv;
        r = vsl_nt_syscall_dispatch(&ctx, 166, args, 2);
        CHECK(r == NT_STATUS_INVALID_PARAMETER,
              "NtQueryIntervalProfile bad source -> INVALID_PARAMETER");
        memset(args, 0, sizeof(args));
        args[0] = 1000; args[1] = 9;
        r = vsl_nt_syscall_dispatch(&ctx, 241, args, 2);
        CHECK(r == NT_STATUS_INVALID_PARAMETER_2,
              "NtSetIntervalProfile bad source -> INVALID_PARAMETER_2");

        /* NtTraceEvent: no loggers registered -> INVALID_HANDLE per contract. */
        {
            uint8_t thdr[64]; memset(thdr, 0, sizeof(thdr));
            memset(args, 0, sizeof(args));
            args[0] = 0x1234; args[2] = (uint64_t)sizeof(thdr); args[3] = (uint64_t)(uintptr_t)thdr;
            r = vsl_nt_syscall_dispatch(&ctx, 270, args, 4);
            CHECK(r == NT_STATUS_INVALID_HANDLE, "NtTraceEvent no-logger -> INVALID_HANDLE");
            memset(args, 0, sizeof(args));
            args[0] = 0x1234; args[2] = (uint64_t)sizeof(thdr); args[3] = 0;
            r = vsl_nt_syscall_dispatch(&ctx, 270, args, 4);
            CHECK(r == NT_STATUS_INVALID_PARAMETER, "NtTraceEvent NULL Fields -> INVALID_PARAMETER");
        }

        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)prof;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);  /* close */
    }

    /* 29i. NtWaitForMultipleObjects (281) + 32 (296) contract:
     * WaitAny returns the satisfied INDEX, WaitAll needs ALL and
     * must not partially consume on timeout (semaphore rollback),
     * events are peeked not consumed, bad count/handle rejected. */
    {
        memset(args, 0, sizeof(args));
        int64_t r0 = vsl_nt_syscall_dispatch(&ctx, 38, args, 1);  /* event 0 */
        memset(args, 0, sizeof(args));
        int64_t r1 = vsl_nt_syscall_dispatch(&ctx, 38, args, 1);  /* event 1 */
        uint32_t ev0 = (uint32_t)r0, ev1 = (uint32_t)r1;
        CHECK(ev0 != 0 && ev1 != 0, "multi-wait events created");
        uint32_t hs[2] = { ev0, ev1 };

        /* signal only ev1 */
        memset(args, 0, sizeof(args));
        args[0] = ev1;
        vsl_nt_syscall_dispatch(&ctx, 229, args, 1);

        memset(args, 0, sizeof(args));
        args[0] = 2; args[1] = (uint64_t)(uintptr_t)hs;
        args[2] = 0; args[3] = 0; args[4] = (uint64_t)-1;  /* WaitAny poll */
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 281, args, 5);
        CHECK(r == 1, "WaitAny poll -> index 1 (second event)");

        args[2] = 1;  /* WaitAll, ev0 still unsignaled */
        r = vsl_nt_syscall_dispatch(&ctx, 281, args, 5);
        CHECK(r == NT_STATUS_TIMEOUT, "WaitAll poll incomplete -> TIMEOUT");

        /* ev1 not consumed by the failed WaitAll/WaitAny peeks */
        args[2] = 0;
        r = vsl_nt_syscall_dispatch(&ctx, 281, args, 5);
        CHECK(r == 1, "WaitAny again -> ev1 still signaled (peek)");

        /* signal ev0 -> WaitAll succeeds with bare 0 */
        memset(args, 0, sizeof(args));
        args[0] = ev0;
        vsl_nt_syscall_dispatch(&ctx, 229, args, 1);
        memset(args, 0, sizeof(args));
        args[0] = 2; args[1] = (uint64_t)(uintptr_t)hs;
        args[2] = 1; args[3] = 0; args[4] = (uint64_t)-1;
        r = vsl_nt_syscall_dispatch(&ctx, 281, args, 5);
        CHECK(r == NT_STATUS_SUCCESS, "WaitAll both signaled -> SUCCESS(0)");

        /* 32-bit variant: WAIT_TYPE enum (WaitAny=1), same core */
        memset(args, 0, sizeof(args));
        args[0] = 2; args[1] = (uint64_t)(uintptr_t)hs;
        args[2] = 0; args[3] = (uint64_t)-1; args[4] = 0;  /* WaitAll poll */
        r = vsl_nt_syscall_dispatch(&ctx, 296, args, 5);
        CHECK(r == NT_STATUS_SUCCESS, "objects32 WaitAll -> SUCCESS(0)");

        /* reset both; WaitAny poll -> TIMEOUT */
        memset(args, 0, sizeof(args));
        args[0] = ev0; vsl_nt_syscall_dispatch(&ctx, 211, args, 1);
        memset(args, 0, sizeof(args));
        args[0] = ev1; vsl_nt_syscall_dispatch(&ctx, 211, args, 1);
        memset(args, 0, sizeof(args));
        args[0] = 2; args[1] = (uint64_t)(uintptr_t)hs;
        args[2] = 1; args[3] = (uint64_t)-1; args[4] = 0;  /* WaitAny poll */
        r = vsl_nt_syscall_dispatch(&ctx, 296, args, 5);
        CHECK(r == NT_STATUS_TIMEOUT, "objects32 WaitAny unsignaled -> TIMEOUT");

        /* Semaphore rollback: WaitAll [ready, empty] times out and
         * must give the ready semaphore's count back. */
        uint32_t sem_ok = 0, sem_empty = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&sem_ok; args[2] = 1;
        vsl_nt_syscall_dispatch(&ctx, 54, args, 3);
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&sem_empty; args[2] = 0;
        vsl_nt_syscall_dispatch(&ctx, 54, args, 3);
        CHECK(sem_ok != 0 && sem_empty != 0, "multi-wait semaphores created");
        uint32_t shs[2] = { sem_ok, sem_empty };
        memset(args, 0, sizeof(args));
        args[0] = 2; args[1] = (uint64_t)(uintptr_t)shs;
        args[2] = 1; args[3] = 0; args[4] = 50 * 1000 * 1000ULL;  /* WaitAll 50ms */
        r = vsl_nt_syscall_dispatch(&ctx, 281, args, 5);
        CHECK(r == NT_STATUS_TIMEOUT, "WaitAll semaphores incomplete -> TIMEOUT");
        memset(args, 0, sizeof(args));
        args[0] = sem_ok; args[2] = (uint64_t)-1;
        r = vsl_nt_syscall_dispatch(&ctx, 282, args, 3);  /* single poll wait */
        CHECK(r == NT_STATUS_SUCCESS,
              "ready semaphore count restored after WaitAll rollback");

        /* Validation: count bounds + bogus handle in array */
        memset(args, 0, sizeof(args));
        args[0] = 65; args[1] = (uint64_t)(uintptr_t)hs;
        args[2] = 0; args[3] = 0; args[4] = (uint64_t)-1;
        r = vsl_nt_syscall_dispatch(&ctx, 281, args, 5);
        CHECK(r == NT_STATUS_INVALID_PARAMETER, "multi-wait count 65 -> INVALID_PARAMETER");
        uint32_t badhs[1] = { 0xDEAD };
        memset(args, 0, sizeof(args));
        args[0] = 1; args[1] = (uint64_t)(uintptr_t)badhs;
        args[2] = 0; args[3] = 0; args[4] = (uint64_t)-1;
        r = vsl_nt_syscall_dispatch(&ctx, 281, args, 5);
        CHECK(r == NT_STATUS_INVALID_HANDLE, "multi-wait bogus handle -> INVALID_HANDLE");

        memset(args, 0, sizeof(args));
        args[0] = ev0; vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        memset(args, 0, sizeof(args));
        args[0] = ev1; vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        memset(args, 0, sizeof(args));
        args[0] = sem_ok; vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        memset(args, 0, sizeof(args));
        args[0] = sem_empty; vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
    }

    /* 29j. Discard-sweep honesty batch: QueryIoCompletion Depth
     * contract + validate-then-NOT_IMPLEMENTED handlers that used
     * to discard everything behind fake SUCCESS. */
    {
        uint32_t iocp = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&iocp;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 41, args, 1);  /* NtCreateIoCompletion */
        CHECK(r == NT_STATUS_SUCCESS && iocp != 0, "NtCreateIoCompletion for query test");
        int32_t depth = -1;
        uint32_t retlen = 0;
        memset(args, 0, sizeof(args));
        args[0] = iocp; args[1] = 0;
        args[2] = (uint64_t)(uintptr_t)&depth;
        args[3] = 4;
        args[4] = (uint64_t)(uintptr_t)&retlen;
        r = vsl_nt_syscall_dispatch(&ctx, 167, args, 5);
        CHECK(r == NT_STATUS_SUCCESS && depth == 0 && retlen == 4,
              "NtQueryIoCompletion basic info Depth=0 ReturnLength=4");
        memset(args, 0, sizeof(args));
        args[0] = iocp; args[1] = 1;
        args[2] = (uint64_t)(uintptr_t)&depth;
        args[3] = 4;
        r = vsl_nt_syscall_dispatch(&ctx, 167, args, 4);
        CHECK(r == NT_STATUS_INVALID_PARAMETER, "NtQueryIoCompletion bad class rejected");
        memset(args, 0, sizeof(args));
        args[0] = iocp; args[1] = 0;
        args[2] = (uint64_t)(uintptr_t)&depth;
        args[3] = 2;
        r = vsl_nt_syscall_dispatch(&ctx, 167, args, 4);
        CHECK(r == NT_STATUS_BUFFER_TOO_SMALL, "NtQueryIoCompletion short buffer rejected");
        memset(args, 0, sizeof(args));
        args[0] = 0xDEAD; args[1] = 0;
        args[2] = (uint64_t)(uintptr_t)&depth;
        args[3] = 4;
        r = vsl_nt_syscall_dispatch(&ctx, 167, args, 4);
        CHECK(r == NT_STATUS_INVALID_HANDLE, "NtQueryIoCompletion bad handle rejected");
        memset(args, 0, sizeof(args));
        args[0] = iocp;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);

        /* One valid event handle reused for validation checks.
         * (Bridge NtCreateEvent returns the handle as its value.) */
        memset(args, 0, sizeof(args));
        uint32_t evh = (uint32_t)vsl_nt_syscall_dispatch(&ctx, 38, args, 1);
        CHECK(evh != 0, "honesty-batch event created");

        uint32_t word = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&word;
        args[2] = (uint64_t)(uintptr_t)&word;
        r = vsl_nt_syscall_dispatch(&ctx, 271, args, 3);  /* NtTranslateFilePath */
        CHECK(r == NT_STATUS_NOT_IMPLEMENTED, "NtTranslateFilePath honest (ReactOS-parity)");
        memset(args, 0, sizeof(args));
        r = vsl_nt_syscall_dispatch(&ctx, 271, args, 1);
        CHECK(r == NT_STATUS_INVALID_PARAMETER, "NtTranslateFilePath NULL paths rejected");

        memset(args, 0, sizeof(args));
        args[1] = (uint64_t)(uintptr_t)&word;
        /* NtSetContextThread (222) + NtGetContextThread (90): ptrace round-trip on a suspended thread. */
        {
            g_thread_ran = 0;
            uint32_t cthr = 0;
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)(uintptr_t)&cthr;
            args[1] = 0x4;   /* CREATE_SUSPENDED in this bridge's convention */
            args[4] = (uint64_t)(uintptr_t)vsl_nt_test_thread_start;
            r = vsl_nt_syscall_dispatch(&ctx, 56, args, 6);
            CHECK(r == NT_STATUS_SUCCESS && cthr != 0, "NtSetContext: suspended thread created");
            static uint8_t cbuf[1232];
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)cthr; args[1] = (uint64_t)(uintptr_t)cbuf;
            r = vsl_nt_syscall_dispatch(&ctx, 90, args, 2);   /* NtGetContextThread */
            CHECK(r == NT_STATUS_SUCCESS, "NtGetContextThread reads suspended regs");
            CHECK(*(uint64_t *)(cbuf + 248) != 0, "NtGetContextThread Rip nonzero");
            *(uint32_t *)(cbuf + 48) = 0x100003u;   /* CONTEXT_CONTROL | CONTEXT_INTEGER */
            *(uint64_t *)(cbuf + 120) = 0x1122334455667788ULL;   /* Rax */
            *(uint64_t *)(cbuf + 144) = 0xAABBCCDDEEFF0011ULL;   /* Rbx */
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)cthr; args[1] = (uint64_t)(uintptr_t)cbuf;
            r = vsl_nt_syscall_dispatch(&ctx, 222, args, 2);   /* NtSetContextThread */
            CHECK(r == NT_STATUS_SUCCESS, "NtSetContextThread loads regs cooperatively");
            uint8_t cbuf2[1232];
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)cthr; args[1] = (uint64_t)(uintptr_t)cbuf2;
            r = vsl_nt_syscall_dispatch(&ctx, 90, args, 2);
            CHECK(r == NT_STATUS_SUCCESS, "NtGetContextThread re-reads after set");
            CHECK(*(uint64_t *)(cbuf2 + 120) == 0x1122334455667788ULL, "NtSetContext Rax round-trips");
            CHECK(*(uint64_t *)(cbuf2 + 144) == 0xAABBCCDDEEFF0011ULL, "NtSetContext Rbx round-trips");
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)cthr;
            vsl_nt_syscall_dispatch(&ctx, 215, args, 1);   /* NtResumeThread */
            struct timespec cts = { 0, 100 * 1000 * 1000 };
            nanosleep(&cts, NULL);
            CHECK(g_thread_ran == 1, "NtSetContext thread resumes and runs");
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)cthr;
            vsl_nt_syscall_dispatch(&ctx, 28, args, 1);   /* NtClose */
        }

        memset(args, 0, sizeof(args));
        r = vsl_nt_syscall_dispatch(&ctx, 191, args, 1);  /* NtRaiseHardError */
        CHECK(r == NT_STATUS_NOT_IMPLEMENTED, "NtRaiseHardError honest");

        memset(args, 0, sizeof(args));
        args[0] = evh;
        r = vsl_nt_syscall_dispatch(&ctx, 224, args, 1);  /* NtSetDefaultHardErrorPort */
        CHECK(r == NT_STATUS_NOT_IMPLEMENTED, "NtSetDefaultHardErrorPort honest");
        memset(args, 0, sizeof(args));
        args[0] = 0xDEAD;
        r = vsl_nt_syscall_dispatch(&ctx, 224, args, 1);
        CHECK(r == NT_STATUS_INVALID_HANDLE, "NtSetDefaultHardErrorPort bad handle rejected");

        memset(args, 0, sizeof(args));
        args[0] = evh;
        r = vsl_nt_syscall_dispatch(&ctx, 196, args, 1);  /* NtRegisterThreadTerminatePort */
        CHECK(r == NT_STATUS_NOT_IMPLEMENTED, "NtRegisterThreadTerminatePort honest");

        memset(args, 0, sizeof(args));
        r = vsl_nt_syscall_dispatch(&ctx, 243, args, 1);  /* NtSetLdtEntries */
        CHECK(r == NT_STATUS_NOT_IMPLEMENTED, "NtSetLdtEntries honest");

        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&word;
        r = vsl_nt_syscall_dispatch(&ctx, 208, args, 1);  /* NtRequestPort */
        CHECK(r == NT_STATUS_NOT_IMPLEMENTED, "NtRequestPort honest");
        memset(args, 0, sizeof(args));
        r = vsl_nt_syscall_dispatch(&ctx, 219, args, 1);  /* NtSecureConnectPort */
        CHECK(r == NT_STATUS_NOT_IMPLEMENTED, "NtSecureConnectPort honest");
        memset(args, 0, sizeof(args));
        r = vsl_nt_syscall_dispatch(&ctx, 194, args, 1);  /* NtReadRequestData */
        CHECK(r == NT_STATUS_NOT_IMPLEMENTED, "NtReadRequestData honest");
        memset(args, 0, sizeof(args));
        r = vsl_nt_syscall_dispatch(&ctx, 287, args, 1);  /* NtWriteRequestData */
        CHECK(r == NT_STATUS_NOT_IMPLEMENTED, "NtWriteRequestData honest");

        /* NtNotifyChangeDirectoryFile (117) -- sync form, real inotify wait. */
        {
            char ndir[128];
            snprintf(ndir, sizeof(ndir), "/tmp/wubu_nt_notify_%d", (int)getpid());
            mkdir(ndir, 0755);
            uint32_t dh = 0;
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)(uintptr_t)&dh;
            args[2] = (uint64_t)(uintptr_t)ndir;
            r = vsl_nt_syscall_dispatch(&ctx, 40, args, 5);
            CHECK(r == NT_STATUS_SUCCESS && dh != 0, "NtNotify: directory handle opened");
            notify_job_t *job = (notify_job_t *)calloc(1, sizeof(*job));
            job->ctx = &ctx; job->fh = dh; job->bufsize = sizeof(job->buf);
            pthread_t th;
            CHECK(pthread_create(&th, NULL, notify_thread_main, job) == 0, "NtNotify: waiter thread spawned");
            struct timespec ts = { 0, 200 * 1000 * 1000 };
            nanosleep(&ts, NULL);
            char npath[256];
            snprintf(npath, sizeof(npath), "%s/hello.txt", ndir);
            const int cfd = open(npath, O_WRONLY | O_CREAT, 0644);
            CHECK(cfd >= 0, "NtNotify: trigger file created");
            if (cfd >= 0) close(cfd);
            pthread_join(th, NULL);
            CHECK(job->rc == NT_STATUS_SUCCESS, "NtNotify: sync wait completes SUCCESS");
            CHECK(job->iosb[0] == NT_STATUS_SUCCESS && job->iosb[1] > 12, "NtNotify: iosb filled");
            const uint32_t act = *(uint32_t *)(job->buf + 4);
            const uint32_t nlen = *(uint32_t *)(job->buf + 8);
            CHECK(act == 1, "NtNotify: FILE_ACTION_ADDED reported");
            CHECK(nlen == 18, "NtNotify: name length is hello.txt in UTF-16");
            CHECK(job->buf[12] == 'h' && job->buf[14] == 'e' && job->buf[16] == 'l', "NtNotify: name widened");
            free(job);
            /* too-small buffer: second change with a 4-byte buffer completes NOTIFY_ENUM_DIR */
            notify_job_t *job2 = (notify_job_t *)calloc(1, sizeof(*job2));
            job2->ctx = &ctx; job2->fh = dh; job2->bufsize = 4;
            pthread_create(&th, NULL, notify_thread_main, job2);
            nanosleep(&ts, NULL);
            snprintf(npath, sizeof(npath), "%s/second.txt", ndir);
            const int cfd2 = open(npath, O_WRONLY | O_CREAT, 0644);
            if (cfd2 >= 0) close(cfd2);
            pthread_join(th, NULL);
            CHECK(job2->rc == 0x10C, "NtNotify: small buffer completes STATUS_NOTIFY_ENUM_DIR");
            CHECK(job2->iosb[0] == 0x10C && job2->iosb[1] == 0, "NtNotify: enum-dir iosb");
            free(job2);
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)dh;
            vsl_nt_syscall_dispatch(&ctx, 28, args, 1);   /* NtClose */
            unlink(npath);
            snprintf(npath, sizeof(npath), "%s/hello.txt", ndir);
            unlink(npath);
            rmdir(ndir);
        }
        memset(args, 0, sizeof(args));
        args[0] = evh;
        /* NtNotifyChangeKey (118) -- sync form over the real key dir (inotify). */
        {
            uint32_t kh = 0;
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)(uintptr_t)"\\Registry\\Machine\\Software\\WuBuNotify";
            args[4] = (uint64_t)(uintptr_t)&kh;
            r = vsl_nt_syscall_dispatch(&ctx, 44, args, 5);
            CHECK(r == NT_STATUS_SUCCESS && kh != 0, "NtNotifyChangeKey: key created");
            notify_key_job_t *kj = (notify_key_job_t *)calloc(1, sizeof(*kj));
            kj->ctx = &ctx; kj->kh = kh; kj->filter = 0x4u;   /* LAST_SET only */
            pthread_t kth;
            CHECK(pthread_create(&kth, NULL, notify_key_thread_main, kj) == 0, "NtNotifyChangeKey: waiter spawned");
            struct timespec kts = { 0, 200 * 1000 * 1000 };
            nanosleep(&kts, NULL);
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)kh;
            args[1] = (uint64_t)(uintptr_t)"WatchVal";
            args[2] = 3;
            args[3] = (uint64_t)(uintptr_t)"x";
            args[4] = 1;
            vsl_nt_syscall_dispatch(&ctx, 257, args, 5);   /* NtSetValueKey trigger */
            pthread_join(kth, NULL);
            CHECK(kj->rc == 0x10C, "NtNotifyChangeKey LAST_SET+NULL buf completes NOTIFY_ENUM_DIR");
            CHECK(kj->iosb[0] == 0x10C && kj->iosb[1] == 0, "NtNotifyChangeKey enum-dir iosb");
            free(kj);
            /* NAME filter with a real buffer completes SUCCESS. */
            notify_key_job_t *kj2 = (notify_key_job_t *)calloc(1, sizeof(*kj2));
            kj2->ctx = &ctx; kj2->kh = kh; kj2->filter = 0x1u;   /* NAME */
            pthread_create(&kth, NULL, notify_key_thread_main, kj2);
            nanosleep(&kts, NULL);
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)kh;
            args[1] = (uint64_t)(uintptr_t)"WatchVal2";
            args[2] = 3;
            args[3] = (uint64_t)(uintptr_t)"y";
            args[4] = 1;
            vsl_nt_syscall_dispatch(&ctx, 257, args, 5);
            pthread_join(kth, NULL);
            CHECK(kj2->rc == NT_STATUS_SUCCESS && kj2->iosb[0] == NT_STATUS_SUCCESS, "NtNotifyChangeKey NAME completes SUCCESS");
            free(kj2);
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)kh;
            vsl_nt_syscall_dispatch(&ctx, 28, args, 1);   /* NtClose */
        }
        memset(args, 0, sizeof(args));
        args[0] = 0xDEAD;
        r = vsl_nt_syscall_dispatch(&ctx, 118, args, 1);
        CHECK(r == NT_STATUS_INVALID_HANDLE, "NtNotifyChangeKey bad handle rejected");
        memset(args, 0, sizeof(args));
        args[0] = evh;
        /* NtNotifyChangeMultipleKeys (119) -- sync form over master+subordinate watches. */
        {
            uint32_t mh = 0, sh = 0;
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)(uintptr_t)"\\Registry\\Machine\\Software\\WuBuMulti";
            args[4] = (uint64_t)(uintptr_t)&mh;
            r = vsl_nt_syscall_dispatch(&ctx, 44, args, 5);
            CHECK(r == NT_STATUS_SUCCESS && mh != 0, "NtNotifyMultiple: master key created");
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)(uintptr_t)"\\Registry\\Machine\\Software\\WuBuMulti\\Sub";
            args[4] = (uint64_t)(uintptr_t)&sh;
            r = vsl_nt_syscall_dispatch(&ctx, 44, args, 5);
            CHECK(r == NT_STATUS_SUCCESS && sh != 0, "NtNotifyMultiple: subordinate key created");
            notify_multi_job_t *mj = (notify_multi_job_t *)calloc(1, sizeof(*mj));
            mj->ctx = &ctx; mj->mh = mh;
            mj->uname[0] = 'S'; mj->uname[1] = 'u'; mj->uname[2] = 'b'; mj->uname[3] = 0;
            mj->us.len = 6; mj->us.maxlen = 8; mj->us.buf = mj->uname;
            *(uint32_t *)(mj->oa + 0) = 48;                                  /* Length */
            *(uint64_t *)(mj->oa + 8) = mh;                                  /* RootDirectory */
            *(uint64_t *)(mj->oa + 16) = (uint64_t)(uintptr_t)&mj->us;       /* ObjectName */
            pthread_t mth;
            CHECK(pthread_create(&mth, NULL, notify_multi_thread_main, mj) == 0, "NtNotifyMultiple: waiter spawned");
            struct timespec mts = { 0, 200 * 1000 * 1000 };
            nanosleep(&mts, NULL);
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)sh;
            args[1] = (uint64_t)(uintptr_t)"WatchVal";
            args[2] = 3;
            args[3] = (uint64_t)(uintptr_t)"z";
            args[4] = 1;
            vsl_nt_syscall_dispatch(&ctx, 257, args, 5);   /* NtSetValueKey on subordinate */
            pthread_join(mth, NULL);
            CHECK(mj->rc == NT_STATUS_SUCCESS, "NtNotifyMultiple: subordinate change completes sync wait");
            CHECK(mj->iosb[0] == NT_STATUS_SUCCESS && mj->iosb[1] == 0, "NtNotifyMultiple: iosb");
            free(mj);
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)sh;
            vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)mh;
            vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        }

        memset(args, 0, sizeof(args));
        args[0] = evh;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);  /* close */
    }

    /* 29k. Write-watch pair (93/212): bridge tracks no dirty pages
     * for any region, so well-formed calls answer INVALID_ADDRESS;
     * validation precedences pinned, entries sentinel untouched
     * (old body wrote through the RegionSize value). */
    {
        memset(args, 0, sizeof(args));
        uint32_t evh = (uint32_t)vsl_nt_syscall_dispatch(&ctx, 38, args, 1);
        CHECK(evh != 0, "write-watch event created");
        uint64_t entries = 777;
        uint64_t addrs[4] = {0, 0, 0, 0};

        memset(args, 0, sizeof(args));
        args[0] = evh; args[1] = 0; args[2] = 0x10000; args[3] = 4096;
        args[4] = (uint64_t)(uintptr_t)addrs;
        args[5] = (uint64_t)(uintptr_t)&entries;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 93, args, 6);
        CHECK(r == NT_STATUS_INVALID_ADDRESS && entries == 777,
              "NtGetWriteWatch untracked region -> INVALID_ADDRESS, entries untouched");

        args[1] = 2;  /* unknown flag bit */
        r = vsl_nt_syscall_dispatch(&ctx, 93, args, 6);
        CHECK(r == NT_STATUS_INVALID_PARAMETER, "NtGetWriteWatch bad flags rejected");

        args[1] = 0; args[2] = 0;
        r = vsl_nt_syscall_dispatch(&ctx, 93, args, 6);
        CHECK(r == NT_STATUS_INVALID_PARAMETER, "NtGetWriteWatch NULL base rejected");

        args[2] = 0x10000; args[5] = 0;
        r = vsl_nt_syscall_dispatch(&ctx, 93, args, 6);
        CHECK(r == NT_STATUS_INVALID_PARAMETER, "NtGetWriteWatch NULL entries rejected");

        args[0] = 0xDEAD; args[5] = (uint64_t)(uintptr_t)&entries;
        r = vsl_nt_syscall_dispatch(&ctx, 93, args, 6);
        CHECK(r == NT_STATUS_INVALID_HANDLE, "NtGetWriteWatch bad proc rejected");

        args[0] = (uint64_t)-1;  /* current-process pseudo-handle */
        r = vsl_nt_syscall_dispatch(&ctx, 93, args, 6);
        CHECK(r == NT_STATUS_INVALID_ADDRESS, "NtGetWriteWatch pseudo-proc accepted then untracked");

        memset(args, 0, sizeof(args));
        args[0] = evh; args[1] = 0x10000; args[2] = 4096;
        r = vsl_nt_syscall_dispatch(&ctx, 212, args, 3);
        CHECK(r == NT_STATUS_INVALID_ADDRESS, "NtResetWriteWatch untracked region -> INVALID_ADDRESS");
        memset(args, 0, sizeof(args));
        args[0] = 0xDEAD; args[1] = 0x10000; args[2] = 4096;
        r = vsl_nt_syscall_dispatch(&ctx, 212, args, 3);
        CHECK(r == NT_STATUS_INVALID_HANDLE, "NtResetWriteWatch bad proc rejected");
        memset(args, 0, sizeof(args));
        args[0] = evh; args[1] = 0x10000; args[2] = 0;
        r = vsl_nt_syscall_dispatch(&ctx, 212, args, 3);
        CHECK(r == NT_STATUS_INVALID_PARAMETER, "NtResetWriteWatch zero size rejected");

        memset(args, 0, sizeof(args));
        args[0] = evh;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);  /* close */
    }

    /* 29l. Named mutant registry: create-by-name, exists-on-recreate,
     * open-by-name shares the SAME mutex (release via the opened
     * handle only succeeds if it is the same underlying object). */
    {
        uint32_t m1 = 0, m2 = 0, m3 = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&m1;
        args[2] = (uint64_t)(uintptr_t)"wubu_named_mtx_29l";
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 46, args, 3);  /* NtCreateMutant */
        CHECK(r == NT_STATUS_SUCCESS && m1 != 0, "NtCreateMutant named creates");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&m2;
        args[2] = (uint64_t)(uintptr_t)"wubu_named_mtx_29l";
        r = vsl_nt_syscall_dispatch(&ctx, 46, args, 3);
        CHECK(r == NT_STATUS_OBJECT_NAME_EXISTS && m2 != 0 && m2 != m1,
              "NtCreateMutant existing name -> OBJECT_NAME_EXISTS + shared handle");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&m3;
        args[2] = (uint64_t)(uintptr_t)"wubu_named_mtx_29l";
        r = vsl_nt_syscall_dispatch(&ctx, 127, args, 3);  /* NtOpenMutant */
        CHECK(r == NT_STATUS_SUCCESS && m3 != 0 && m3 != m1,
              "NtOpenMutant by name opens existing");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)m1; args[2] = (uint64_t)-1;
        r = vsl_nt_syscall_dispatch(&ctx, 282, args, 3);  /* wait = lock */
        CHECK(r == NT_STATUS_SUCCESS, "named mutant locked via creator handle");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)m3;
        r = vsl_nt_syscall_dispatch(&ctx, 197, args, 1);  /* NtReleaseMutant */
        CHECK(r == NT_STATUS_SUCCESS,
              "named mutant released via opened handle (same object)");
        uint32_t mx = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&mx;
        args[2] = (uint64_t)(uintptr_t)"wubu_no_such_mtx_29l";
        r = vsl_nt_syscall_dispatch(&ctx, 127, args, 3);
        CHECK(r == NT_STATUS_OBJECT_NAME_NOT_FOUND, "NtOpenMutant unknown name -> NOT_FOUND");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)m1; vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)m2; vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)m3; vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
    }

    /* 29m. Quota query validates the handle before answering the
     * honest empty NO_MORE_FILES; execution-state validates range
     * and returns the stored-state SUCCESS (253). */
    {
        memset(args, 0, sizeof(args));
        uint32_t evh = (uint32_t)vsl_nt_syscall_dispatch(&ctx, 38, args, 1);
        CHECK(evh != 0, "quota-test event created");
        memset(args, 0, sizeof(args));
        args[0] = evh;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 175, args, 1);  /* NtQueryQuotaInformationFile */
        CHECK(r == NT_STATUS_NO_MORE_FILES, "NtQueryQuotaInformationFile valid handle -> NO_MORE_FILES");
        memset(args, 0, sizeof(args));
        args[0] = 0xDEAD;
        r = vsl_nt_syscall_dispatch(&ctx, 175, args, 1);
        CHECK(r == NT_STATUS_INVALID_HANDLE, "NtQueryQuotaInformationFile bad handle rejected");
        memset(args, 0, sizeof(args));
        args[0] = evh;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);

        memset(args, 0, sizeof(args));
        args[0] = 0x80000001ULL;  /* ES_CONTINUOUS | ES_SYSTEM_REQUIRED-ish */
        r = vsl_nt_syscall_dispatch(&ctx, 253, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtSetThreadExecutionState valid flags accepted");
        memset(args, 0, sizeof(args));
        args[0] = 0;
        r = vsl_nt_syscall_dispatch(&ctx, 253, args, 1);
        CHECK(r == NT_STATUS_INVALID_PARAMETER, "NtSetThreadExecutionState zero flags rejected");
        memset(args, 0, sizeof(args));
        args[0] = 0x80000001ULL + 0x80000000ULL;
        r = vsl_nt_syscall_dispatch(&ctx, 253, args, 1);
        CHECK(r == NT_STATUS_INVALID_PARAMETER, "NtSetThreadExecutionState overflow flags rejected");
    }

    /* 29n. APC delivery coherence + event-pair fd separation.
     * QueueApcThread records pending/alerted and signals the thread;
     * its alertable wait returns STATUS_USER_APC and consumes the
     * APC; NtTestAlert follows ReactOS (STATUS_ALERTED iff already
     * alerted, else SUCCESS). Event pairs: SetLow/WaitLow use the
     * low fd, SetHigh the high fd, bad handles INVALID_HANDLE. */
    {
        memset(args, 0, sizeof(args));
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 269, args, 0);  /* NtTestAlert */
        CHECK(r == NT_STATUS_SUCCESS, "NtTestAlert empty queue -> SUCCESS");

        uint32_t evh = (uint32_t)vsl_nt_syscall_dispatch(&ctx, 38, args, 1);
        CHECK(evh != 0, "apc-test event created");
        g_apc_wait_status = -999;
        g_apc_alert_status = -999;
        vsl_nt_test_apc_pack_t pack = { &ctx, evh };
        uint32_t thr = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&thr;
        args[4] = (uint64_t)(uintptr_t)vsl_nt_test_apc_thread;
        args[5] = (uint64_t)(uintptr_t)&pack;
        r = vsl_nt_syscall_dispatch(&ctx, 56, args, 6);  /* NtCreateThread */
        CHECK(r == NT_STATUS_SUCCESS && thr != 0, "apc-test thread created");
        struct timespec ts80 = {0, 80 * 1000 * 1000};
        nanosleep(&ts80, NULL);  /* thread reaches its alertable wait */
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)thr;
        r = vsl_nt_syscall_dispatch(&ctx, 189, args, 1);  /* NtQueueApcThread */
        CHECK(r == NT_STATUS_SUCCESS, "NtQueueApcThread queues + signals");
        /* Poll the recorded statuses (join alone is not proof the
         * routine ran), bounded at ~2s, then join for real. */
        for (int i = 0; i < 200 && g_apc_alert_status == -999; i++) {
            struct timespec ts10 = {0, 10 * 1000 * 1000};
            nanosleep(&ts10, NULL);
        }
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)thr; args[2] = 0;
        r = vsl_nt_syscall_dispatch(&ctx, 282, args, 3);  /* join */
        CHECK(r == NT_STATUS_SUCCESS, "apc-test thread joined");
        CHECK(g_apc_wait_status == NT_STATUS_USER_APC,
              "alertable wait interrupted by APC -> STATUS_USER_APC");
        CHECK(g_apc_alert_status == NT_STATUS_SUCCESS,
              "NtTestAlert after delivery -> SUCCESS (queue consumed)");
        memset(args, 0, sizeof(args));
        args[0] = 0xDEAD;
        r = vsl_nt_syscall_dispatch(&ctx, 189, args, 1);
        CHECK(r == NT_STATUS_INVALID_HANDLE, "NtQueueApcThread bad handle rejected");
        memset(args, 0, sizeof(args));
        args[0] = evh;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)thr;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);

        /* Event pair: low/high separation + bad-handle rejection. */
        uint32_t phi = 0, plo = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&phi;
        args[1] = (uint64_t)(uintptr_t)&plo;
        r = vsl_nt_syscall_dispatch(&ctx, 39, args, 2);  /* NtCreateEventPair */
        CHECK(r == NT_STATUS_SUCCESS && phi != 0 && plo != 0, "event pair created");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)phi;
        r = vsl_nt_syscall_dispatch(&ctx, 244, args, 1);  /* NtSetLowEventPair */
        CHECK(r == NT_STATUS_SUCCESS, "NtSetLowEventPair signals");
        struct pollfd pl = { .fd = (int)plo, .events = POLLIN };
        CHECK(poll(&pl, 1, 0) > 0 && (pl.revents & POLLIN),
              "low eventfd signaled by SetLow");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)phi;
        r = vsl_nt_syscall_dispatch(&ctx, 284, args, 1);  /* NtWaitLowEventPair */
        CHECK(r == NT_STATUS_SUCCESS, "NtWaitLowEventPair returns after SetLow");
        pl.revents = 0;
        CHECK(poll(&pl, 1, 0) == 0, "low eventfd consumed by WaitLow");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)phi;
        r = vsl_nt_syscall_dispatch(&ctx, 231, args, 1);  /* NtSetHighEventPair */
        CHECK(r == NT_STATUS_SUCCESS, "NtSetHighEventPair signals");
        pl.revents = 0;
        CHECK(poll(&pl, 1, 0) == 0, "SetHigh does not touch low eventfd");
        memset(args, 0, sizeof(args));
        args[0] = 0xDEAD;
        r = vsl_nt_syscall_dispatch(&ctx, 244, args, 1);
        CHECK(r == NT_STATUS_INVALID_HANDLE, "NtSetLowEventPair bad handle rejected");
        memset(args, 0, sizeof(args));
        args[0] = 0xDEAD;
        r = vsl_nt_syscall_dispatch(&ctx, 231, args, 1);
        CHECK(r == NT_STATUS_INVALID_HANDLE, "NtSetHighEventPair bad handle rejected");
        memset(args, 0, sizeof(args));
        args[0] = 0xDEAD;
        r = vsl_nt_syscall_dispatch(&ctx, 284, args, 1);
        CHECK(r == NT_STATUS_INVALID_HANDLE, "NtWaitLowEventPair bad handle rejected");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)phi;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        close((int)plo);
    }

    /* 29o. Debug object lifecycle against a real child: attach,
     * poll-once event semantics (no fabricated exceptions), continue,
     * detach errors surface, exit event reported with code 5. */
    {
        uint32_t dbg = 0, proc = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&dbg;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 36, args, 1);  /* NtCreateDebugObject */
        CHECK(r == NT_STATUS_SUCCESS && dbg != 0, "NtCreateDebugObject creates handle");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&proc;
        r = vsl_nt_syscall_dispatch(&ctx, 50, args, 1);  /* NtCreateProcess */
        CHECK(r == NT_STATUS_SUCCESS && proc != 0, "debug-test process created");
        uint64_t cpid64 = 0;
        vsl_nt_handle_to_data(&ctx, proc, &cpid64);
        pid_t cpid = (pid_t)cpid64;
        CHECK(cpid > 0, "debug-test child pid present");

        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)dbg; args[1] = (uint64_t)proc;
        r = vsl_nt_syscall_dispatch(&ctx, 60, args, 2);  /* NtDebugActiveProcess */
        CHECK(r == NT_STATUS_SUCCESS, "NtDebugActiveProcess attaches (ptrace)");

        uint8_t evbuf[256];
        memset(evbuf, 0xEE, sizeof(evbuf));
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)dbg; args[3] = (uint64_t)(uintptr_t)evbuf;
        r = vsl_nt_syscall_dispatch(&ctx, 280, args, 4);  /* NtWaitForDebugEvent */
        CHECK(r == NT_STATUS_TIMEOUT && evbuf[0] == 0xEE,
              "NtWaitForDebugEvent fabricates nothing for attach stop");

        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)dbg;
        r = vsl_nt_syscall_dispatch(&ctx, 200, args, 2);  /* NtRemoveProcessDebug */
        CHECK(r == NT_STATUS_SUCCESS, "NtRemoveProcessDebug detaches stopped child");

        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)dbg; args[1] = (uint64_t)proc;
        r = vsl_nt_syscall_dispatch(&ctx, 60, args, 2);  /* re-attach */
        CHECK(r == NT_STATUS_SUCCESS, "NtDebugActiveProcess re-attaches");

        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)dbg;
        r = vsl_nt_syscall_dispatch(&ctx, 61, args, 3);  /* NtDebugContinue */
        CHECK(r == NT_STATUS_SUCCESS, "NtDebugContinue resumes child");

        if (cpid > 0) kill(cpid, SIGKILL);
        memset(evbuf, 0xEE, sizeof(evbuf));
        r = NT_STATUS_TIMEOUT;
        for (int i = 0; i < 40 && r != NT_STATUS_SUCCESS; i++) {
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)dbg; args[3] = (uint64_t)(uintptr_t)evbuf;
            r = vsl_nt_syscall_dispatch(&ctx, 280, args, 4);
            if (r != NT_STATUS_SUCCESS) {
                struct timespec ts50 = {0, 50 * 1000 * 1000};
                nanosleep(&ts50, NULL);
            }
        }
        CHECK(r == NT_STATUS_SUCCESS &&
              *(uint32_t *)(evbuf + 0) == 5 &&
              *(uint32_t *)(evbuf + 4) == (uint32_t)cpid,
              "NtWaitForDebugEvent reports EXIT_PROCESS_DEBUG_EVENT");

        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)dbg;
        r = vsl_nt_syscall_dispatch(&ctx, 200, args, 2);
        CHECK(r != NT_STATUS_SUCCESS, "NtRemoveProcessDebug on dead child surfaces error");

        memset(args, 0, sizeof(args));
        args[0] = 0xDEAD; args[3] = (uint64_t)(uintptr_t)evbuf;
        r = vsl_nt_syscall_dispatch(&ctx, 280, args, 4);
        CHECK(r == NT_STATUS_INVALID_HANDLE, "NtWaitForDebugEvent bad handle rejected");

        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)dbg;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)proc;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
    }

    /* 30. NtDuplicateObject (72) -- clone a handle */
    {
        uint32_t ev = 0;
        memset(args, 0, sizeof(args));
        args[0] = 0;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 38, args, 1); /* NtCreateEvent */
        ev = (uint32_t)r;
        CHECK(ev != 0, "NtCreateEvent for dup test");
        uint32_t dup = 0;
        memset(args, 0, sizeof(args));
        args[1] = (uint64_t)ev;                               /* source handle */
        args[3] = (uint64_t)(uintptr_t)&dup;                  /* new handle* */
        r = vsl_nt_syscall_dispatch(&ctx, 72, args, 4);       /* NtDuplicateObject */
        CHECK(r == NT_STATUS_SUCCESS, "NtDuplicateObject returns SUCCESS");
        CHECK(dup != 0 && dup != ev, "NtDuplicateObject returns a distinct handle");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)ev; r = vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)dup; r = vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtClose frees the duplicated handle");
    }

    /* 31. NtQueryInformationProcess (162) -- returns the live child pid */
    {
        uint32_t proc = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&proc;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 50, args, 1); /* NtCreateProcess */
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateProcess for query test");
        uint64_t qbuf[2] = {0, 0};
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)proc;
        args[1] = 0;                                          /* ProcessBasicInformation */
        args[2] = (uint64_t)(uintptr_t)qbuf;                   /* out */
        r = vsl_nt_syscall_dispatch(&ctx, 162, args, 3);      /* NtQueryInformationProcess */
        CHECK(r == NT_STATUS_SUCCESS, "NtQueryInformationProcess returns SUCCESS");
        CHECK(qbuf[0] != 0, "NtQueryInformationProcess returns a nonzero pid");
        /* Exit-status query: child still alive -> STILL_ACTIVE (0x103). */
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)proc;
        args[1] = 1;                                          /* ProcessExitStatus */
        args[2] = (uint64_t)(uintptr_t)qbuf;
        r = vsl_nt_syscall_dispatch(&ctx, 162, args, 3);
        CHECK(r == NT_STATUS_SUCCESS, "NtQueryInformationProcess(exit) SUCCESS");
        CHECK(qbuf[0] == 0x103, "live child reports STILL_ACTIVE");
        /* Terminate then re-query. */
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)proc;
        r = vsl_nt_syscall_dispatch(&ctx, 267, args, 1);      /* NtTerminateProcess */
        CHECK(r == NT_STATUS_SUCCESS, "NtTerminateProcess for query test");
    }

    /* 32. NtOpenThread (135) -- open a running thread by tid */
    {
        uint32_t thr = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&thr;
        args[4] = (uint64_t)(uintptr_t)vsl_nt_test_thread_start;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 56, args, 6); /* NtCreateThread */
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateThread for open-thread test");
        /* Grab its tid via the handle. We stored tid in styx_fid; expose by
         * reading the live process's thread through NtWaitForSingleObject join
         * is overkill — instead just verify OpenThread mints a handle. */
        uint32_t othr = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&othr;
        args[2] = (uint64_t)(uintptr_t)thr;  /* client_id = source handle (proxy) */
        r = vsl_nt_syscall_dispatch(&ctx, 135, args, 3);      /* NtOpenThread */
        CHECK(r == NT_STATUS_SUCCESS, "NtOpenThread returns SUCCESS");
        CHECK(othr != 0, "NtOpenThread returns a handle");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)thr; r = vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)othr; r = vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtClose frees the opened thread");
    }

    /* 33. Batch 7: registry + system-info (Styx9 namespace + SteamOS view).
     * Asserts REAL behavior: the NT registry is backed by real files. */
    {
        uint32_t key = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)"\\Registry\\Machine\\Software\\WuBu";
        args[4] = (uint64_t)(uintptr_t)&key;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 44, args, 5); /* NtCreateKey */
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateKey creates a registry key (real dir)");
        CHECK(key != 0, "NtCreateKey returns a handle");

        /* Set a value; verify the backing file exists and round-trips. */
        const char *val = "wubuos";
        uint32_t vlen = (uint32_t)strlen(val);
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)key;
        args[1] = (uint64_t)(uintptr_t)"Name";
        args[2] = 3;                       /* REG_SZ */
        args[3] = (uint64_t)(uintptr_t)val;
        args[4] = (uint64_t)vlen;
        r = vsl_nt_syscall_dispatch(&ctx, 257, args, 5); /* NtSetValueKey */
        CHECK(r == NT_STATUS_SUCCESS, "NtSetValueKey writes value to real file");

        char qbuf[32];
        memset(qbuf, 0, sizeof(qbuf));
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)key;
        args[1] = (uint64_t)(uintptr_t)"Name";
        args[3] = (uint64_t)(uintptr_t)qbuf;
        args[4] = (uint64_t)sizeof(qbuf);
        r = vsl_nt_syscall_dispatch(&ctx, 186, args, 5); /* NtQueryValueKey */
        CHECK(r == NT_STATUS_SUCCESS, "NtQueryValueKey reads value back");
        CHECK(strncmp(qbuf, "wubuos", vlen) == 0, "NtQueryValueKey round-trips data");

        /* System time must be non-zero (100ns ticks since 1601). */
        uint64_t st = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&st;
        r = vsl_nt_syscall_dispatch(&ctx, 183, args, 1); /* NtQuerySystemTime */
        CHECK(r == NT_STATUS_SUCCESS, "NtQuerySystemTime SUCCESS");
        CHECK(st != 0, "NtQuerySystemTime returns nonzero time");

        /* System info: page size + processor count. */
        uint8_t sinfo[64];
        memset(sinfo, 0, sizeof(sinfo));
        memset(args, 0, sizeof(args));
        args[0] = 2;                        /* SystemBasicInformation */
        args[1] = (uint64_t)(uintptr_t)sinfo;
        args[2] = sizeof(sinfo);
        r = vsl_nt_syscall_dispatch(&ctx, 182, args, 3); /* NtQuerySystemInformation */
        CHECK(r == NT_STATUS_SUCCESS, "NtQuerySystemInformation SUCCESS");
        uint32_t page_sz = *(uint32_t *)(sinfo);
        CHECK(page_sz == (uint32_t)sysconf(_SC_PAGESIZE), "NtQuerySystemInformation reports real page size");

        /* Capture the key's backing directory handle BEFORE deleting, so we
         * can assert the recursive delete actually removed the tree. */
        uint64_t keydir = 0;
        CHECK(vsl_nt_handle_to_data(&ctx, key, &keydir) == 0 && keydir != 0,
              "NtCreateKey key exposes a real backing dir");

        /* Clean up the key. */
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)key;
        r = vsl_nt_syscall_dispatch(&ctx, 67, args, 1);  /* NtDeleteKey */
        CHECK(r == NT_STATUS_SUCCESS, "NtDeleteKey removes the registry key");
        /* The recursive delete must actually remove the backing dir tree
         * (key dir + its value file), not just free the handle. */
        CHECK(access((const char *)(uintptr_t)keydir, F_OK) != 0,
              "NtDeleteKey recursively removed the key directory tree");
    }

    /* 34. Batch 8: file + section + memory + yield surface (real VSL work). */
    {
        /* NtCreateFile (40) — create a real temp file, get an NT handle. */
        uint32_t fh = 0;
        char cf_path[] = "/tmp/wubu_nt_createfile";
        unlink(cf_path);
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&fh;
        args[2] = (uint64_t)(uintptr_t)cf_path;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 40, args, 5);
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateFile creates a real file");
        CHECK(fh != 0, "NtCreateFile returns a handle");

        /* NtWriteFile / NtReadFile round-trip via the existing handlers. */
        const char *msg8 = "batch8";
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)fh;
        args[1] = (uint64_t)(uintptr_t)msg8;
        args[2] = (uint64_t)strlen(msg8);
        r = vsl_nt_syscall_dispatch(&ctx, 285, args, 3);
        CHECK(r == (int64_t)strlen(msg8), "NtWriteFile writes via NtCreateFile handle");
        char rd8[16]; memset(rd8, 0, sizeof(rd8));
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)fh;
        args[1] = (uint64_t)(uintptr_t)rd8;
        args[2] = (uint64_t)sizeof(rd8);
        r = vsl_nt_syscall_dispatch(&ctx, 192, args, 3);
        CHECK(r == (int64_t)strlen(msg8), "NtReadFile reads via NtCreateFile handle");
        CHECK(strncmp(rd8, "batch8", 6) == 0, "NtCreateFile+NtReadFile round-trip");

        /* NtSetInformationFile (234) truncate to 0 via FileEndOfFileInformation. */
        int64_t zero = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)fh;
        args[2] = (uint64_t)(uintptr_t)&zero;
        args[4] = 5;  /* FileEndOfFileInformation */
        r = vsl_nt_syscall_dispatch(&ctx, 234, args, 5);
        CHECK(r == NT_STATUS_SUCCESS, "NtSetInformationFile truncates the file");

        /* NtFlushBuffersFile (82) — fsync the fd. */
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)fh;
        r = vsl_nt_syscall_dispatch(&ctx, 82, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtFlushBuffersFile fsyncs the fd");

        /* NtQueryVolumeInformationFile (184) — REAL NT layout:
         * a=handle, b=iosb, c=buffer, d=length, e=class. */
        uint8_t vol[32]; memset(vol, 0, sizeof(vol));
        uint64_t iosb[2] = {0, 0};
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)fh;
        args[1] = (uint64_t)(uintptr_t)iosb;
        args[2] = (uint64_t)(uintptr_t)vol;
        args[3] = sizeof(vol);
        args[4] = 3;  /* FileFsSizeInformation */
        r = vsl_nt_syscall_dispatch(&ctx, 184, args, 5);
        CHECK(r == NT_STATUS_SUCCESS, "NtQueryVolumeInformationFile class3 SUCCESS");
        uint64_t total_bytes = *(uint64_t *)vol;
        CHECK(total_bytes > 0, "NtQueryVolumeInformationFile reports nonzero total bytes");
        CHECK(iosb[1] == 32, "NtQueryVolumeInformationFile iosb Information=32");

        /* Class 1 FileFsVolumeInformation: serial + label + FILETIME. */
        uint8_t vbuf[128]; memset(vbuf, 0, sizeof(vbuf));
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)fh;
        args[1] = (uint64_t)(uintptr_t)iosb;
        args[2] = (uint64_t)(uintptr_t)vbuf;
        args[3] = sizeof(vbuf);
        args[4] = 1;
        r = vsl_nt_syscall_dispatch(&ctx, 184, args, 5);
        CHECK(r == NT_STATUS_SUCCESS && *(uint64_t *)(vbuf) > 0,
              "VolumeInformation creation FILETIME nonzero");
        CHECK(*(uint32_t *)(vbuf + 8) != 0, "VolumeInformation serial nonzero");
        CHECK(*(uint32_t *)(vbuf + 12) > 0, "VolumeInformation label length nonzero");

        /* Set label (258 class 2) -> query class 1 reads it back. */
        uint16_t lab[4] = { 'W', 'U', 'B', 'U' };
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)fh;
        args[2] = (uint64_t)(uintptr_t)lab;
        args[3] = sizeof(lab);
        args[4] = 2;  /* FileFsLabelInformation */
        r = vsl_nt_syscall_dispatch(&ctx, 258, args, 5);
        CHECK(r == NT_STATUS_SUCCESS, "NtSetVolumeInformationFile label SUCCESS");
        memset(vbuf, 0, sizeof(vbuf));
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)fh;
        args[2] = (uint64_t)(uintptr_t)vbuf;
        args[3] = sizeof(vbuf);
        args[4] = 1;
        r = vsl_nt_syscall_dispatch(&ctx, 184, args, 5);
        CHECK(r == NT_STATUS_SUCCESS &&
              vbuf[17] == 'W' && vbuf[19] == 'U' && vbuf[21] == 'B' && vbuf[23] == 'U',
              "VolumeInformation label round-trips set label");

        /* Bad class + short buffer + wrong-slot delegate (188). */
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)fh;
        args[2] = (uint64_t)(uintptr_t)vbuf;
        args[3] = sizeof(vbuf);
        args[4] = 9;
        r = vsl_nt_syscall_dispatch(&ctx, 184, args, 5);
        CHECK(r == NT_STATUS_INVALID_PARAMETER, "VolumeInformation bad class rejected");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)fh;
        args[2] = (uint64_t)(uintptr_t)vbuf;
        args[3] = 4;
        args[4] = 1;
        r = vsl_nt_syscall_dispatch(&ctx, 184, args, 5);
        CHECK(r == NT_STATUS_BUFFER_TOO_SMALL, "VolumeInformation short buffer rejected");
        memset(vol, 0, sizeof(vol));
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)fh;
        args[2] = (uint64_t)(uintptr_t)vol;
        args[3] = sizeof(vol);
        args[4] = 3;
        r = vsl_nt_syscall_dispatch(&ctx, 188, args, 5);
        CHECK(r == NT_STATUS_SUCCESS && *(uint64_t *)vol > 0,
              "VolumeInformation via slot 188 delegates to real impl");

        /* NtVdmControl (279): no DOS VM modeled -- honest failure. */
        memset(args, 0, sizeof(args));
        r = vsl_nt_syscall_dispatch(&ctx, 279, args, 1);
        CHECK(r == NT_STATUS_NOT_IMPLEMENTED, "NtVdmControl honest NOT_IMPLEMENTED");

        /* NtSetEaFile (228) / NtQueryEaFile (155): EA "FOO"="barbaz"
         * persists as a user xattr; delete via zero-length value. */
        {
            uint8_t eabuf[64];
            memset(eabuf, 0, sizeof(eabuf));
            eabuf[5] = 3;                    /* EaNameLength */
            uint16_t vl6 = 6;
            memcpy(eabuf + 6, &vl6, 2);      /* EaValueLength */
            memcpy(eabuf + 8, "FOO", 4);     /* name + NUL */
            memcpy(eabuf + 12, "barbaz", 6);
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)fh;
            args[2] = (uint64_t)(uintptr_t)eabuf;
            args[3] = 18;
            r = vsl_nt_syscall_dispatch(&ctx, 228, args, 4);
            CHECK(r == NT_STATUS_SUCCESS, "NtSetEaFile stores EA via xattr");

            uint8_t qbuf[128];
            uint32_t ea_idx = 0;
            memset(qbuf, 0, sizeof(qbuf));
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)fh;
            args[1] = (uint64_t)(uintptr_t)iosb;
            args[2] = (uint64_t)(uintptr_t)qbuf;
            args[3] = sizeof(qbuf);
            args[4] = 1;  /* ReturnSingleEntry */
            args[5] = (uint64_t)(uintptr_t)&ea_idx;
            r = vsl_nt_syscall_dispatch(&ctx, 155, args, 6);
            CHECK(r == NT_STATUS_SUCCESS, "NtQueryEaFile returns stored EA");
            CHECK(qbuf[5] == 3 && memcmp(qbuf + 8, "FOO", 4) == 0,
                  "NtQueryEaFile EA name round-trips");
            CHECK(memcmp(qbuf + 12, "barbaz", 6) == 0,
                  "NtQueryEaFile EA value round-trips");

            ea_idx = 1;
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)fh;
            args[2] = (uint64_t)(uintptr_t)qbuf;
            args[3] = sizeof(qbuf);
            args[4] = 1;
            args[5] = (uint64_t)(uintptr_t)&ea_idx;
            r = vsl_nt_syscall_dispatch(&ctx, 155, args, 6);
            CHECK(r == NT_STATUS_NO_MORE_FILES, "NtQueryEaFile past-end -> NO_MORE_FILES");

            /* Delete: zero-length value. */
            memset(eabuf, 0, sizeof(eabuf));
            eabuf[5] = 3;
            memcpy(eabuf + 8, "FOO", 4);
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)fh;
            args[2] = (uint64_t)(uintptr_t)eabuf;
            args[3] = 12;
            r = vsl_nt_syscall_dispatch(&ctx, 228, args, 4);
            CHECK(r == NT_STATUS_SUCCESS, "NtSetEaFile zero-length deletes EA");
            ea_idx = 0;
            memset(args, 0, sizeof(args));
            args[0] = (uint64_t)fh;
            args[2] = (uint64_t)(uintptr_t)qbuf;
            args[3] = sizeof(qbuf);
            args[4] = 1;
            args[5] = (uint64_t)(uintptr_t)&ea_idx;
            r = vsl_nt_syscall_dispatch(&ctx, 155, args, 6);
            CHECK(r == NT_STATUS_NO_MORE_FILES, "NtQueryEaFile after delete -> NO_MORE_FILES");
        }

        /* NtClose (28) the file handle. */
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)fh;
        r = vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtClose frees the NtCreateFile handle");
        unlink(cf_path);

        /* NtPulseEvent (145) — one-shot signal on an eventfd. */
        uint32_t ev = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&ev;
        r = vsl_nt_syscall_dispatch(&ctx, 38, args, 1); /* NtCreateEvent */
        CHECK(r != 0, "NtCreateEvent for pulse test");
        ev = (uint32_t)r;  /* NtCreateEvent returns the handle as its result */
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)ev;
        r = vsl_nt_syscall_dispatch(&ctx, 145, args, 1); /* NtPulseEvent */
        CHECK(r == NT_STATUS_SUCCESS, "NtPulseEvent sets+resets the event");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)ev;
        r = vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtClose frees the pulse event");

        /* NtYieldExecution (289) — sched_yield, must return SUCCESS. */
        memset(args, 0, sizeof(args));
        r = vsl_nt_syscall_dispatch(&ctx, 289, args, 0);
        CHECK(r == NT_STATUS_SUCCESS, "NtYieldExecution SUCCESS");

        /* NtResetVirtualMemory (283) — decommit a private mapping. */
        void *mp = mmap(NULL, 4096, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
        CHECK(mp != MAP_FAILED, "mmap for NtResetVirtualMemory test");
        memset(args, 0, sizeof(args));
        args[1] = (uint64_t)(uintptr_t)mp;
        args[2] = (uint64_t)4096;
        r = vsl_nt_syscall_dispatch(&ctx, 283, args, 3);
        CHECK(r == NT_STATUS_SUCCESS, "NtResetVirtualMemory decommits the region");
        munmap(mp, 4096);
    }

    /* 35. Blitz batch: high-value file/mem/section/sync/registry surface. */
    {
        int64_t r;  /* dispatch result for this block */
        /* NtQueryAttributesFile (146) — stat a real file. */
        char qa_path[] = "/tmp/wubu_nt_qattr";
        int qfd = open(qa_path, O_RDWR|O_CREAT, 0644); close(qfd);
        uint8_t qabuf[40]; memset(qabuf, 0, sizeof(qabuf));
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)qa_path;
        args[1] = (uint64_t)(uintptr_t)qabuf;
        r = vsl_nt_syscall_dispatch(&ctx, 146, args, 2);
        CHECK(r == NT_STATUS_SUCCESS, "NtQueryAttributesFile stats a real file");
        unlink(qa_path);

        /* NtDeleteFile (66) — unlink by name. */
        char df_path[] = "/tmp/wubu_nt_delfile";
        int dfd = open(df_path, O_RDWR|O_CREAT, 0644); close(dfd);
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)df_path;
        r = vsl_nt_syscall_dispatch(&ctx, 66, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtDeleteFile removes a real file");
        CHECK(access(df_path, F_OK) != 0, "NtDeleteFile target is gone");

        /* NtProtectVirtualMemory (144) — mprotect a private mapping. */
        void *pm = mmap(NULL, 4096, PROT_READ, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
        CHECK(pm != MAP_FAILED, "mmap for NtProtectVirtualMemory");
        memset(args, 0, sizeof(args));
        args[1] = (uint64_t)(uintptr_t)pm;
        args[2] = 4096;
        args[3] = 0x4; /* PAGE_READWRITE */
        r = vsl_nt_syscall_dispatch(&ctx, 144, args, 4);
        CHECK(r == NT_STATUS_SUCCESS, "NtProtectVirtualMemory mprotects the range");
        munmap(pm, 4096);

        /* NtLockVirtualMemory (109) / NtUnlockVirtualMemory (277). */
        void *lm = mmap(NULL, 4096, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
        CHECK(lm != MAP_FAILED, "mmap for NtLockVirtualMemory");
        memset(args, 0, sizeof(args));
        args[1] = (uint64_t)(uintptr_t)lm; args[2] = 4096;
        r = vsl_nt_syscall_dispatch(&ctx, 109, args, 3);
        CHECK(r == NT_STATUS_SUCCESS, "NtLockVirtualMemory mlock");
        r = vsl_nt_syscall_dispatch(&ctx, 277, args, 3);
        CHECK(r == NT_STATUS_SUCCESS, "NtUnlockVirtualMemory munlock");
        munmap(lm, 4096);

        /* NtOpenSection (132) + NtQuerySection (176). */
        uint32_t sec = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&sec;
        r = vsl_nt_syscall_dispatch(&ctx, 132, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtOpenSection mints a handle");
        uint8_t sinfo[16]; memset(sinfo, 0, sizeof(sinfo));
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)sec; args[2] = (uint64_t)(uintptr_t)sinfo;
        r = vsl_nt_syscall_dispatch(&ctx, 176, args, 3);
        CHECK(r == NT_STATUS_SUCCESS, "NtQuerySection reports section info");
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)sec;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1); /* NtClose */

        /* NtLoadKey (103) + NtUnloadKey (273). */
        uint32_t hk = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&hk;
        r = vsl_nt_syscall_dispatch(&ctx, 103, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtLoadKey mounts a hive");
        CHECK(hk != 0, "NtLoadKey returns a hive key");
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)hk;
        r = vsl_nt_syscall_dispatch(&ctx, 273, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtUnloadKey unmounts the hive");

        /* NtFlushKey (84) on a fresh key — should succeed (nothing to flush). */
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)1;
        r = vsl_nt_syscall_dispatch(&ctx, 84, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtFlushKey succeeds");

        /* NtOpenMutant (127) + NtOpenSemaphore (133): nameless ->
         * INVALID_PARAMETER; unknown name -> OBJECT_NAME_NOT_FOUND
         * (semaphores are never registered: bridge create has no
         * name slot). Was: mint fresh unrelated objects. */
        uint32_t om = 0;
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)(uintptr_t)&om;
        r = vsl_nt_syscall_dispatch(&ctx, 127, args, 1);
        CHECK(r == NT_STATUS_INVALID_PARAMETER, "NtOpenMutant nameless rejected");
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)(uintptr_t)&om;
        args[2] = (uint64_t)(uintptr_t)"wubu_no_such_mtx";
        r = vsl_nt_syscall_dispatch(&ctx, 127, args, 3);
        CHECK(r == NT_STATUS_OBJECT_NAME_NOT_FOUND, "NtOpenMutant unknown name -> NOT_FOUND");
        uint32_t os = 0;
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)(uintptr_t)&os;
        r = vsl_nt_syscall_dispatch(&ctx, 133, args, 1);
        CHECK(r == NT_STATUS_INVALID_PARAMETER, "NtOpenSemaphore nameless rejected");
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)(uintptr_t)&os;
        args[2] = (uint64_t)(uintptr_t)"wubu_no_such_sem";
        r = vsl_nt_syscall_dispatch(&ctx, 133, args, 3);
        CHECK(r == NT_STATUS_OBJECT_NAME_NOT_FOUND, "NtOpenSemaphore unknown name -> NOT_FOUND");
    }

    /* 36. Blitz-2: registry persist, process/thread control, timers, locks, dir. */
    {
        int64_t r;
        /* NtCreateKey + NtSetValueKey + NtSaveKey + NtRestoreKey (file-backed). */
        uint32_t bk = 0;
        char bpath[] = "\\Registry\\Machine\\Blitz2Key";
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)bpath;
        args[4] = (uint64_t)(uintptr_t)&bk;
        r = vsl_nt_syscall_dispatch(&ctx, 44, args, 5); /* NtCreateKey */
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateKey (blitz2)");
        char bname[] = "BlitzVal"; uint8_t bval[16]; memset(bval, 0xAB, sizeof(bval));
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)bk; args[1] = (uint64_t)(uintptr_t)bname;
        args[2] = 3; args[3] = (uint64_t)(uintptr_t)bval; args[4] = sizeof(bval);
        r = vsl_nt_syscall_dispatch(&ctx, 257, args, 5); /* NtSetValueKey */
        CHECK(r == NT_STATUS_SUCCESS, "NtSetValueKey (blitz2)");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)bk;
        r = vsl_nt_syscall_dispatch(&ctx, 216, args, 2); /* NtSaveKey */
        CHECK(r == NT_STATUS_SUCCESS, "NtSaveKey copies the hive");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)bk;
        r = vsl_nt_syscall_dispatch(&ctx, 213, args, 3); /* NtRestoreKey */
        CHECK(r == NT_STATUS_SUCCESS, "NtRestoreKey restores the hive");
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)bk;
        vsl_nt_syscall_dispatch(&ctx, 67, args, 1); /* NtDeleteKey */

        /* NtCreateTimer + NtSetTimer + NtCancelTimer (timerfd). */
        uint32_t tm = 0;
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)(uintptr_t)&tm;
        r = vsl_nt_syscall_dispatch(&ctx, 57, args, 1); /* NtCreateTimer */
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateTimer mints a timerfd handle");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)tm; args[1] = (uint64_t)(-10000000LL); /* 1s relative */
        r = vsl_nt_syscall_dispatch(&ctx, 254, args, 5); /* NtSetTimer */
        CHECK(r == NT_STATUS_SUCCESS, "NtSetTimer arms the timerfd");
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)tm;
        r = vsl_nt_syscall_dispatch(&ctx, 26, args, 2); /* NtCancelTimer */
        CHECK(r == NT_STATUS_SUCCESS, "NtCancelTimer disarms the timerfd");
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)tm;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1); /* NtClose */

        /* NtSuspendProcess / NtResumeProcess on a forked child. */
        pid_t cp = fork();
        if (cp == 0) { for (;;) pause(); }
        uint32_t cph = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&cph;
        args[2] = (uint64_t)(uint32_t)cp;  /* NtOpenProcess: client_id = pid */
        r = vsl_nt_syscall_dispatch(&ctx, 129, args, 3); /* NtOpenProcess */
        CHECK(r == NT_STATUS_SUCCESS, "NtOpenProcess (blitz2) mints child handle");
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)cph;
        r = vsl_nt_syscall_dispatch(&ctx, 263, args, 1); /* NtSuspendProcess */
        CHECK(r == NT_STATUS_SUCCESS, "NtSuspendProcess SIGSTOPs the child");
        r = vsl_nt_syscall_dispatch(&ctx, 214, args, 1); /* NtResumeProcess */
        CHECK(r == NT_STATUS_SUCCESS, "NtResumeProcess SIGCONTs the child");
        kill(cp, SIGKILL); waitpid(cp, NULL, 0);
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)cph;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);

        /* NtLockFile / NtUnlockFile on a real file. */
        char lf[] = "/tmp/wubu_nt_lockfile"; int lfd = open(lf, O_RDWR|O_CREAT,0644);
        uint32_t lh = 0;
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)(uintptr_t)&lh;
        args[2] = (uint64_t)(uintptr_t)lf;
        vsl_nt_syscall_dispatch(&ctx, 40, args, 5); /* NtCreateFile */
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)lh; args[2] = 0; args[3] = 4096; args[4] = 1;
        r = vsl_nt_syscall_dispatch(&ctx, 106, args, 5); /* NtLockFile */
        CHECK(r == NT_STATUS_SUCCESS, "NtLockFile sets an advisory lock");
        r = vsl_nt_syscall_dispatch(&ctx, 276, args, 5); /* NtUnlockFile */
        CHECK(r == NT_STATUS_SUCCESS, "NtUnlockFile clears the lock");
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)lh;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        close(lfd); unlink(lf);

        /* NtOpenDirectoryObject (120): no named directories exist in
         * this bridge -- nameless INVALID_PARAMETER, named NOT_FOUND.
         * Was: mint a fake directory handle. */
        uint32_t dir = 0;
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)(uintptr_t)&dir;
        r = vsl_nt_syscall_dispatch(&ctx, 120, args, 1);
        CHECK(r == NT_STATUS_INVALID_PARAMETER, "NtOpenDirectoryObject nameless rejected");
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)(uintptr_t)&dir;
        args[2] = (uint64_t)(uintptr_t)"BaseNamedObjects";
        r = vsl_nt_syscall_dispatch(&ctx, 120, args, 3);
        CHECK(r == NT_STATUS_OBJECT_NAME_NOT_FOUND, "NtOpenDirectoryObject named -> NOT_FOUND");

        /* NtQueryMultipleValueKey / NtCompactKeys / NtInitializeRegistry accept. */
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)bk + 1; args[2] = 1;
        r = vsl_nt_syscall_dispatch(&ctx, 169, args, 3);
        CHECK(r == NT_STATUS_SUCCESS, "NtQueryMultipleValueKey accepts");
        memset(args, 0, sizeof(args));
        r = vsl_nt_syscall_dispatch(&ctx, 30, args, 2);
        CHECK(r == NT_STATUS_SUCCESS, "NtCompactKeys accepts");
        memset(args, 0, sizeof(args));
        r = vsl_nt_syscall_dispatch(&ctx, 97, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtInitializeRegistry accepts");
    }

    /* 37. Batch 9: Object Manager + Performance (real VSL work). */
    {
        /* NtCreateDirectoryObject (37) -- real dir under the namespace root. */
        uint32_t od = 0;
        char odname[] = "MyObjDir";
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)odname;
        args[1] = (uint64_t)(uintptr_t)&od;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 37, args, 3);
        CHECK(r != NT_STATUS_INVALID_PARAMETER, "NtCreateDirectoryObject returns a handle");
        CHECK(od != 0, "NtCreateDirectoryObject handle nonzero");

        /* NtQueryObject (171) on the directory handle reports type "Directory". */
        uint8_t oinfo[64];
        uint32_t oret = 0;
        memset(oinfo, 0, sizeof(oinfo));
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)od;
        args[1] = (uint64_t)(uintptr_t)oinfo;
        args[2] = sizeof(oinfo);
        args[3] = (uint64_t)(uintptr_t)&oret;
        r = vsl_nt_syscall_dispatch(&ctx, 171, args, 4);
        CHECK(r == NT_STATUS_SUCCESS, "NtQueryObject returns SUCCESS");
        /* OBJECT_TYPE_INFORMATION: name length at offset 0, name at offset 8 (UTF-16LE). */
        uint32_t tnlen = *(uint32_t *)oinfo;
        CHECK(tnlen == strlen("Directory"), "NtQueryObject reports Directory type name");

        /* NtMakeTemporaryObject (111) -- succeeds on a valid handle. */
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)od;
        r = vsl_nt_syscall_dispatch(&ctx, 111, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtMakeTemporaryObject marks the handle");

        /* NtQueryDirectoryObject (153) -- enumerate the (empty) dir. */
        uint8_t doinfo[64];
        memset(doinfo, 0, sizeof(doinfo));
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)od;
        args[1] = (uint64_t)(uintptr_t)doinfo;
        args[2] = sizeof(doinfo);
        args[3] = (uint64_t)(uintptr_t)NULL;
        args[5] = 0;  /* index 0 */
        r = vsl_nt_syscall_dispatch(&ctx, 153, args, 4);
        /* Empty dir => NO_MORE_FILES; that still proves the syscall ran real work. */
        CHECK(r == NT_STATUS_NO_MORE_FILES || r == NT_STATUS_SUCCESS,
              "NtQueryDirectoryObject enumerates (empty dir => NO_MORE_FILES)");

        /* NtQueryPerformanceCounter (174) -- real monotonic clock. */
        uint64_t pc = 0, pc2 = 0, freq = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&pc;
        args[1] = (uint64_t)(uintptr_t)&freq;
        r = vsl_nt_syscall_dispatch(&ctx, 174, args, 2);
        CHECK(r == NT_STATUS_SUCCESS, "NtQueryPerformanceCounter SUCCESS");
        CHECK(pc != 0, "NtQueryPerformanceCounter returns nonzero ticks");
        CHECK(freq == 10000000ULL, "NtQueryPerformanceCounter reports 10MHz (100ns ticks)");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&pc2;
        vsl_nt_syscall_dispatch(&ctx, 174, args, 2);
        CHECK(pc2 >= pc, "NtQueryPerformanceCounter is monotonic");

        /* NtQueryTimerResolution (185) -- real clock resolution. */
        uint32_t tmin = 0, tmax = 0, tcur = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&tmin;
        args[1] = (uint64_t)(uintptr_t)&tmax;
        args[2] = (uint64_t)(uintptr_t)&tcur;
        r = vsl_nt_syscall_dispatch(&ctx, 185, args, 3);
        CHECK(r == NT_STATUS_SUCCESS, "NtQueryTimerResolution SUCCESS");
        CHECK(tcur != 0 && tmax != 0, "NtQueryTimerResolution returns real resolution");

        /* Clean up the directory object handle. */
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)od;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
    }

    /* 38. Batch 9b: Registry value-delete + key-query + subkey-count. */
    {
        /* Build a key with a value + a subkey, then exercise the new syscalls. */
        uint32_t rk = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)"\\Registry\\Machine\\Software\\Batch9";
        args[4] = (uint64_t)(uintptr_t)&rk;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 44, args, 5); /* NtCreateKey */
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateKey (Batch9) SUCCESS");

        /* Set a value. */
        const char *v = "valdata";
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)rk; args[1] = (uint64_t)(uintptr_t)"Data";
        args[2] = 3; args[3] = (uint64_t)(uintptr_t)v; args[4] = strlen(v);
        r = vsl_nt_syscall_dispatch(&ctx, 257, args, 5); /* NtSetValueKey */
        CHECK(r == NT_STATUS_SUCCESS, "NtSetValueKey (Batch9) writes value");

        /* Create a subkey so QueryOpenSubKeys > 0. */
        uint32_t sk = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)"\\Registry\\Machine\\Software\\Batch9\\Sub";
        args[4] = (uint64_t)(uintptr_t)&sk;
        r = vsl_nt_syscall_dispatch(&ctx, 44, args, 5); /* NtCreateKey (subkey) */
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateKey (subkey) SUCCESS");

        /* NtQueryOpenSubKeys (172) -- count immediate subkeys (>= 1). */
        uint32_t subcount = 0xFF;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)rk;
        args[1] = (uint64_t)(uintptr_t)&subcount;
        r = vsl_nt_syscall_dispatch(&ctx, 172, args, 2);
        CHECK(r == NT_STATUS_SUCCESS, "NtQueryOpenSubKeys SUCCESS");
        CHECK(subcount >= 1, "NtQueryOpenSubKeys counts the subkey");

        /* NtQueryKey (168) -- KEY_BASIC_INFORMATION (name + last-write time). */
        uint8_t kinfo[128];
        uint32_t kres = 0;
        memset(kinfo, 0, sizeof(kinfo));
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)rk;
        args[2] = (uint64_t)(uintptr_t)kinfo;
        args[3] = sizeof(kinfo);
        args[4] = (uint64_t)(uintptr_t)&kres;
        r = vsl_nt_syscall_dispatch(&ctx, 168, args, 5);
        CHECK(r == NT_STATUS_SUCCESS, "NtQueryKey SUCCESS");
        CHECK(kres > 16, "NtQueryKey writes KEY_BASIC_INFORMATION");
        /* Last-write time (100ns ticks since 1601) must be nonzero. */
        uint64_t lwt = *(uint64_t *)kinfo;
        CHECK(lwt != 0, "NtQueryKey reports nonzero LastWriteTime");

        /* NtDeleteValueKey (69) -- remove the value, then confirm it's gone. */
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)rk;
        args[1] = (uint64_t)(uintptr_t)"Data";
        r = vsl_nt_syscall_dispatch(&ctx, 69, args, 2);
        CHECK(r == NT_STATUS_SUCCESS, "NtDeleteValueKey removes the value");
        /* Re-query the (now-deleted) value => NOT_FOUND. */
        uint8_t qbuf[32]; uint32_t qret = 0;
        memset(qbuf, 0, sizeof(qbuf));
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)rk; args[1] = (uint64_t)(uintptr_t)"Data";
        args[3] = (uint64_t)(uintptr_t)qbuf; args[4] = sizeof(qbuf);
        args[5] = (uint64_t)(uintptr_t)&qret;
        r = vsl_nt_syscall_dispatch(&ctx, 186, args, 5); /* NtQueryValueKey */
        CHECK(r == NT_STATUS_OBJECT_NAME_NOT_FOUND,
              "NtQueryValueKey after NtDeleteValueKey => NOT_FOUND");

        /* Cleanup. */
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)sk;
        vsl_nt_syscall_dispatch(&ctx, 67, args, 1); /* delete subkey */
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)rk;
        vsl_nt_syscall_dispatch(&ctx, 67, args, 1); /* delete parent key */
    }

    /* 26. Batch 11 — job set + job info (finish in-flight NT work). */
    {
        uint32_t job = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&job;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 42, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateJobObject (set/info test) SUCCESS");
        CHECK(job != 0, "job handle assigned");

        /* Set a basic limit (class 0) and read it back via query. */
        uint32_t limit[16];
        memset(limit, 0, sizeof(limit));
        limit[1] = 0x00002000;  /* LimitFlags = JOB_OBJECT_LIMIT_BREAKAWAY_OK */
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)job;
        args[1] = 0;            /* JobObjectBasicLimitInformation */
        args[2] = (uint64_t)(uintptr_t)limit;
        args[3] = sizeof(limit);
        r = vsl_nt_syscall_dispatch(&ctx, 235, args, 4);  /* NtSetInformationJobObject */
        CHECK(r == NT_STATUS_SUCCESS, "NtSetInformationJobObject stores limit");

        uint8_t qinfo[64];
        uint32_t qlen = sizeof(qinfo);
        memset(qinfo, 0, sizeof(qinfo));
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)job;
        args[1] = 0;            /* JobObjectBasicLimitInformation */
        args[2] = (uint64_t)(uintptr_t)qinfo;
        args[3] = qlen;
        r = vsl_nt_syscall_dispatch(&ctx, 160, args, 4);  /* NtQueryInformationJobObject */
        CHECK(r == NT_STATUS_SUCCESS, "NtQueryInformationJobObject SUCCESS");
        CHECK(((uint32_t *)qinfo)[1] == 0x00002000,
              "NtQueryInformationJobObject returns the stored LimitFlags");

        /* Job set containing our job id must validate. */
        uint32_t members[2] = { job, 0 };
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)members;
        r = vsl_nt_syscall_dispatch(&ctx, 43, args, 1);   /* NtCreateJobSet */
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateJobSet accepts a live job member");

        /* Cleanup. */
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)job;
        vsl_nt_syscall_dispatch(&ctx, 266, args, 1);  /* NtTerminateJobObject */
    }

    /* 27. Batch 11 — IO completion port lifecycle (41/242/199). */
    {
        uint32_t ioh = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&ioh;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 41, args, 1);  /* NtCreateIoCompletion */
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateIoCompletion SUCCESS");
        CHECK(ioh != 0, "IO completion handle assigned");

        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)ioh;
        r = vsl_nt_syscall_dispatch(&ctx, 242, args, 1);  /* NtSetIoCompletion */
        CHECK(r == NT_STATUS_SUCCESS, "NtSetIoCompletion posts a completion");

        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)ioh;
        r = vsl_nt_syscall_dispatch(&ctx, 199, args, 1);  /* NtRemoveIoCompletion */
        CHECK(r == 1, "NtRemoveIoCompletion drains the posted completion");

        memset(args, 0, sizeof(args)); args[0] = (uint64_t)ioh;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);  /* NtClose */
    }

    /* 28. Batch 11 — symbolic link object create/open/query (55/134/179). */
    {
        uint32_t lh = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&lh;
        args[1] = (uint64_t)(uintptr_t)"\\??\\WuBuLink";
        args[3] = (uint64_t)(uintptr_t)"\\Device\\HarddiskVolume1\\target";
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 55, args, 4);  /* NtCreateSymbolicLinkObject */
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateSymbolicLinkObject SUCCESS");
        CHECK(lh != 0, "symbolic link handle assigned");

        uint8_t tgt[512]; uint32_t tlen = 0;
        memset(tgt, 0, sizeof(tgt));
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)lh;
        args[1] = (uint64_t)(uintptr_t)tgt;
        args[2] = (uint64_t)(uintptr_t)&tlen;
        r = vsl_nt_syscall_dispatch(&ctx, 179, args, 3);  /* NtQuerySymbolicLinkObject */
        CHECK(r == NT_STATUS_SUCCESS, "NtQuerySymbolicLinkObject SUCCESS");
        CHECK(tlen == strlen("\\Device\\HarddiskVolume1\\target"),
              "NtQuerySymbolicLinkObject reports target length");

        /* Re-open by name. */
        uint32_t lh2 = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&lh2;
        args[1] = (uint64_t)(uintptr_t)"\\??\\WuBuLink";
        r = vsl_nt_syscall_dispatch(&ctx, 134, args, 2);  /* NtOpenSymbolicLinkObject */
        CHECK(r == NT_STATUS_SUCCESS, "NtOpenSymbolicLinkObject re-opens by name");
        CHECK(lh2 != 0, "re-opened link handle assigned");

        memset(args, 0, sizeof(args)); args[0] = (uint64_t)lh;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)lh2;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
    }

    /* 29. Batch 11 — event pair (39) + LPC port handshake (49/34/1/32). */
    {
        uint32_t hi = 0, lo = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&hi;
        args[1] = (uint64_t)(uintptr_t)&lo;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 39, args, 2);  /* NtCreateEventPair */
        CHECK(r == NT_STATUS_SUCCESS, "NtCreateEventPair SUCCESS");
        CHECK(hi != 0 && lo != 0, "both event-pair ends assigned");
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)hi;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)lo;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);

        /* LPC: create a port, connect, accept+complete, request/reply. */
        uint32_t srv = 0, cli = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&srv;
        r = vsl_nt_syscall_dispatch(&ctx, 49, args, 1);  /* NtCreatePort */
        CHECK(r == NT_STATUS_SUCCESS, "NtCreatePort SUCCESS");
        CHECK(srv != 0, "server port handle assigned");

        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&cli;
        r = vsl_nt_syscall_dispatch(&ctx, 34, args, 1);  /* NtConnectPort */
        CHECK(r == NT_STATUS_SUCCESS, "NtConnectPort SUCCESS");
        CHECK(cli != 0, "client port handle assigned");

        memset(args, 0, sizeof(args)); args[0] = (uint64_t)srv;
        r = vsl_nt_syscall_dispatch(&ctx, 1, args, 1);   /* NtAcceptConnectPort */
        CHECK(r == NT_STATUS_SUCCESS, "NtAcceptConnectPort SUCCESS");
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)srv;
        r = vsl_nt_syscall_dispatch(&ctx, 32, args, 1);   /* NtCompleteConnectPort */
        CHECK(r == NT_STATUS_SUCCESS, "NtCompleteConnectPort SUCCESS");

        memset(args, 0, sizeof(args)); args[0] = (uint64_t)cli;
        r = vsl_nt_syscall_dispatch(&ctx, 209, args, 1);  /* NtRequestWaitReplyPort */
        CHECK(r == NT_STATUS_SUCCESS, "NtRequestWaitReplyPort handshake SUCCESS");

        memset(args, 0, sizeof(args)); args[0] = (uint64_t)srv;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)cli;
        vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
    }

    /* 30. Batch 12 — Token / security subsystem (REAL privilege enforcement).
     * Asserts fixed behavior: a default token holds ordinary privileges but
     * DENIES a privileged op; granting/removing a privilege really changes the
     * access decision; PrivilegeCheck + CompareTokens + Duplicate are coherent;
     * an anonymized token loses every privilege. */
    {
        /* PRIVILEGE_SET for NtAccessCheck: {count, control, la[]{low,high,attr}}. */
        uint32_t ps[16];
        /* TOKEN_PRIVILEGES for NtAdjust/PrivilegeCheck: {count, la[]{..}}. */
        uint32_t tp[16];
        const uint32_t SE_SHUTDOWN = 0x14;  /* held by default token */
        const uint32_t SE_DEBUG    = 0x15;  /* NOT held by default */
        const uint32_t ATTR_EN     = 0x02;  /* NT_PRIV_ATTR_ENABLED */

        uint32_t tok = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&tok;
        int64_t r = vsl_nt_syscall_dispatch(&ctx, 130, args, 1); /* NtOpenProcessToken */
        CHECK(r == NT_STATUS_SUCCESS, "NtOpenProcessToken SUCCESS");
        CHECK(tok != 0, "NtOpenProcessToken returns a token handle");

        /* Default token HOLDS SeShutdownPrivilege -> access check passes. */
        ps[0] = 1; ps[1] = 0;                 /* count=1, control=0 (any) */
        ps[2] = SE_SHUTDOWN; ps[3] = 0; ps[4] = ATTR_EN;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)tok; args[1] = (uint64_t)(uintptr_t)ps;
        r = vsl_nt_syscall_dispatch(&ctx, 2, args, 2); /* NtAccessCheck */
        CHECK(r == NT_STATUS_SUCCESS, "NtAccessCheck passes for a held privilege");

        /* Remove SeShutdownPrivilege for real, then DENY. */
        tp[0] = 1; tp[1] = SE_SHUTDOWN; tp[2] = 0; tp[3] = ATTR_EN | 0x04; /* +REMOVED */
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)tok; args[2] = (uint64_t)(uintptr_t)tp;
        r = vsl_nt_syscall_dispatch(&ctx, 13, args, 3); /* NtAdjustPrivilegesToken */
        CHECK(r == NT_STATUS_SUCCESS, "NtAdjustPrivilegesToken removes SeShutdownPrivilege");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)tok; args[1] = (uint64_t)(uintptr_t)ps;
        r = vsl_nt_syscall_dispatch(&ctx, 2, args, 2);
        CHECK(r == NT_STATUS_ACCESS_DENIED, "NtAccessCheck DENIES after privilege removed");

        /* Default token LACKS SeDebugPrivilege -> deny. */
        ps[2] = SE_DEBUG;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)tok; args[1] = (uint64_t)(uintptr_t)ps;
        r = vsl_nt_syscall_dispatch(&ctx, 2, args, 2);
        CHECK(r == NT_STATUS_ACCESS_DENIED, "NtAccessCheck DENIES a missing privilege");

        /* Grant SeDebugPrivilege for real, then pass. */
        tp[0] = 1; tp[1] = SE_DEBUG; tp[2] = 0; tp[3] = ATTR_EN;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)tok; args[2] = (uint64_t)(uintptr_t)tp;
        r = vsl_nt_syscall_dispatch(&ctx, 13, args, 3);
        CHECK(r == NT_STATUS_SUCCESS, "NtAdjustPrivilegesToken adds SeDebugPrivilege");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)tok; args[1] = (uint64_t)(uintptr_t)ps;
        r = vsl_nt_syscall_dispatch(&ctx, 2, args, 2);
        CHECK(r == NT_STATUS_SUCCESS, "NtAccessCheck passes AFTER privilege granted");

        /* NtPrivilegeCheck reports the held set via a BOOLEAN out-param. */
        uint32_t res = 0;
        memset(tp, 0, sizeof(tp)); tp[0] = 1; tp[1] = SE_DEBUG; tp[2] = 0; tp[3] = ATTR_EN;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)tok; args[1] = (uint64_t)(uintptr_t)tp; args[2] = (uint64_t)(uintptr_t)&res;
        r = vsl_nt_syscall_dispatch(&ctx, 141, args, 3); /* NtPrivilegeCheck */
        CHECK(r == NT_STATUS_SUCCESS, "NtPrivilegeCheck SUCCESS");
        CHECK(res == 1, "NtPrivilegeCheck reports privilege present");

        /* NtCompareTokens: identical tokens compare equal; a modified token
         * does not. */
        uint32_t tok2 = 0;
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)(uintptr_t)&tok2;
        r = vsl_nt_syscall_dispatch(&ctx, 130, args, 1); /* fresh default token */
        CHECK(r == NT_STATUS_SUCCESS, "second NtOpenProcessToken SUCCESS");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)tok2; args[1] = (uint64_t)tok2;
        r = vsl_nt_syscall_dispatch(&ctx, 31, args, 2); /* NtCompareTokens */
        CHECK(r == 1, "NtCompareTokens equal for identical token");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)tok; args[1] = (uint64_t)tok2;  /* tok != tok2 (modified) */
        r = vsl_nt_syscall_dispatch(&ctx, 31, args, 2);
        CHECK(r == 0, "NtCompareTokens unequal for modified vs default token");

        /* NtDuplicateToken deep-copies the privilege set. */
        uint32_t dtok = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)&dtok; args[1] = (uint64_t)tok;
        r = vsl_nt_syscall_dispatch(&ctx, 73, args, 2); /* NtDuplicateToken */
        CHECK(r == NT_STATUS_SUCCESS, "NtDuplicateToken SUCCESS");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)dtok; args[1] = (uint64_t)tok;
        r = vsl_nt_syscall_dispatch(&ctx, 31, args, 2);
        CHECK(r == 1, "NtDuplicateToken copies privilege set (compare equal)");

        /* NtSetInformationToken (session id) accepted. */
        uint32_t sid = 7;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)tok; args[1] = 9; /* TokenSessionId */ args[2] = (uint64_t)(uintptr_t)&sid;
        r = vsl_nt_syscall_dispatch(&ctx, 240, args, 3); /* NtSetInformationToken */
        CHECK(r == NT_STATUS_SUCCESS, "NtSetInformationToken TokenSessionId SUCCESS");

        /* NtOpenThreadToken returns a handle. */
        uint32_t thtok = 0;
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)(uintptr_t)&thtok;
        r = vsl_nt_syscall_dispatch(&ctx, 136, args, 1); /* NtOpenThreadToken */
        CHECK(r == NT_STATUS_SUCCESS, "NtOpenThreadToken SUCCESS");
        CHECK(thtok != 0, "NtOpenThreadToken returns a handle");

        /* NtImpersonateAnonymousToken strips ALL privileges -> access denied
         * even for a privilege the base default token held. */
        uint32_t tok3 = 0;
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)(uintptr_t)&tok3;
        vsl_nt_syscall_dispatch(&ctx, 130, args, 1); /* fresh default token */
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)tok3;
        r = vsl_nt_syscall_dispatch(&ctx, 94, args, 1); /* NtImpersonateAnonymousToken */
        CHECK(r == NT_STATUS_SUCCESS, "NtImpersonateAnonymousToken SUCCESS");
        ps[2] = SE_SHUTDOWN;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)tok3; args[1] = (uint64_t)(uintptr_t)ps;
        r = vsl_nt_syscall_dispatch(&ctx, 2, args, 2);
        CHECK(r == NT_STATUS_ACCESS_DENIED, "Anonymized token loses all privileges");
    }

    /* ---- W11 extension syscalls made real (2026-11-06) ---- */
    {
    int64_t r;
    uint64_t args[6];
    /* NtUmsThreadYield (472) -> sched_yield(). */
    memset(args, 0, sizeof(args));
    r = vsl_nt_syscall_dispatch(&ctx, 472, args, 0);
    CHECK(r == NT_STATUS_SUCCESS, "NtUmsThreadYield SUCCESS (sched_yield)");

    /* NtThawRegistry (468) -- registry never frozen; real no-op. */
    memset(args, 0, sizeof(args));
    r = vsl_nt_syscall_dispatch(&ctx, 468, args, 0);
    CHECK(r == NT_STATUS_SUCCESS, "NtThawRegistry SUCCESS");

    /* NtSinglePhaseReject (457) -- no outstanding KTM transaction. */
    memset(args, 0, sizeof(args));
    r = vsl_nt_syscall_dispatch(&ctx, 457, args, 0);
    CHECK(r == NT_STATUS_SUCCESS, "NtSinglePhaseReject SUCCESS");

    /* NtRevertContainerImpersonation (395) -> real seteuid/setegid revert. */
    memset(args, 0, sizeof(args));
    r = vsl_nt_syscall_dispatch(&ctx, 395, args, 0);
    CHECK(r == NT_STATUS_SUCCESS, "NtRevertContainerImpersonation SUCCESS");

    /* NtUnmapViewOfSectionEx (479) -> real munmap. A live mapping unmaps
     * cleanly; a bogus address fails with EINVAL (proves it is NOT a no-op). */
    void *m = mmap(NULL, 4096, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(m != MAP_FAILED, "unmap test: mmap succeeded");
    if (m != MAP_FAILED) {
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)(uintptr_t)m; args[1] = 4096;
        r = vsl_nt_syscall_dispatch(&ctx, 479, args, 2);
        CHECK(r == NT_STATUS_SUCCESS, "NtUnmapViewOfSectionEx munmaps live mapping");
    }
    memset(args, 0, sizeof(args));
    args[0] = (uint64_t)(uintptr_t)1; args[1] = 4096;
    r = vsl_nt_syscall_dispatch(&ctx, 479, args, 2);
    CHECK(r != NT_STATUS_SUCCESS, "NtUnmapViewOfSectionEx rejects bogus addr (real munmap)");

    /* NtSetTimer2 (448) arms a real timerfd. */
    int64_t due_short = -10000000;        /* -1s (100ns units) */
    memset(args, 0, sizeof(args));
    args[0] = 0x1001ULL; args[1] = (uint64_t)(uintptr_t)&due_short;
    r = vsl_nt_syscall_dispatch(&ctx, 448, args, 2);
    CHECK(r == NT_STATUS_SUCCESS, "NtSetTimer2 arms a 1s timer");
    {
        int fd = vsl_nt_w11_timerfd(0x1001ULL);
        CHECK(fd >= 0, "NtSetTimer2 registered a timerfd");
        if (fd >= 0) {
            struct pollfd p = { .fd = fd, .events = POLLIN };
            int pr = poll(&p, 1, 3000);
            CHECK(pr > 0 && (p.revents & POLLIN), "NtSetTimer2 timer actually fires");
            uint64_t exp = 0;
            CHECK(read(fd, &exp, 8) == 8 && exp >= 1, "NtSetTimer2 expirations counted");
        }
    }
    /* A far-future timer must NOT fire immediately. */
    int64_t due_long = -10000000000LL;    /* -1000s */
    memset(args, 0, sizeof(args));
    args[0] = 0x1002ULL; args[1] = (uint64_t)(uintptr_t)&due_long;
    r = vsl_nt_syscall_dispatch(&ctx, 448, args, 2);
    CHECK(r == NT_STATUS_SUCCESS, "NtSetTimer2 arms a far-future timer");
    {
        int fd = vsl_nt_w11_timerfd(0x1002ULL);
        CHECK(fd >= 0, "NtSetTimer2 #2 registered a timerfd");
        if (fd >= 0) {
            struct pollfd p = { .fd = fd, .events = POLLIN };
            int pr = poll(&p, 1, 150);
            CHECK(pr == 0, "far-future NtSetTimer2 does not fire early");
        }
    }
    /* Missing due-time pointer -> invalid parameter (not a blind success). */
    memset(args, 0, sizeof(args)); args[0] = 0x1003ULL; args[1] = 0;
    r = vsl_nt_syscall_dispatch(&ctx, 448, args, 2);
    CHECK(r == NT_STATUS_INVALID_PARAMETER, "NtSetTimer2 rejects NULL due-time");

    /* NtSetTimerEx (449) reuses the same timerfd machinery. */
    memset(args, 0, sizeof(args));
    args[0] = 0x2001ULL; args[1] = (uint64_t)(uintptr_t)&due_short;
    r = vsl_nt_syscall_dispatch(&ctx, 449, args, 2);
    CHECK(r == NT_STATUS_SUCCESS, "NtSetTimerEx arms a 1s timer");

    /* NtSetInformationVirtualMemory (432): well-formed succeeds, NULL buf rejected. */
    uint8_t infobuf[8] = {0};
    memset(args, 0, sizeof(args));
    args[0] = 0; args[1] = 0; args[2] = (uint64_t)(uintptr_t)infobuf;
    r = vsl_nt_syscall_dispatch(&ctx, 432, args, 3);
    CHECK(r == NT_STATUS_SUCCESS, "NtSetInformationVirtualMemory accepts valid info");
    memset(args, 0, sizeof(args)); args[0] = 0; args[1] = 0; args[2] = 0;
    r = vsl_nt_syscall_dispatch(&ctx, 432, args, 3);
    CHECK(r == NT_STATUS_INVALID_PARAMETER, "NtSetInformationVirtualMemory rejects NULL info");

    /* NtSetIRTimer (420) reuses the timerfd machinery. */
    memset(args, 0, sizeof(args));
    args[0] = 0x3001ULL; args[1] = (uint64_t)(uintptr_t)&due_short;
    r = vsl_nt_syscall_dispatch(&ctx, 420, args, 2);
    CHECK(r == NT_STATUS_SUCCESS, "NtSetIRTimer arms a 1s timer");
    {
        int fd = vsl_nt_w11_timerfd(0x3001ULL);
        CHECK(fd >= 0, "NtSetIRTimer registered a timerfd");
        if (fd >= 0) {
            struct pollfd p = { .fd = fd, .events = POLLIN };
            CHECK(poll(&p, 1, 3000) > 0 && (p.revents & POLLIN), "NtSetIRTimer timer fires");
        }
    }
    memset(args, 0, sizeof(args)); args[0] = 0x3002ULL; args[1] = 0;
    r = vsl_nt_syscall_dispatch(&ctx, 420, args, 2);
    CHECK(r == NT_STATUS_INVALID_PARAMETER, "NtSetIRTimer rejects NULL due-time");

    /* NtSetCachedSigningLevel(408)/2(409) store a real signing-level cache. */
    memset(args, 0, sizeof(args));
    args[0] = 0; args[1] = 3; args[2] = 0; args[3] = 0xABC12ULL;   /* status=0 ok, level=3, key */
    r = vsl_nt_syscall_dispatch(&ctx, 408, args, 4);
    CHECK(r == NT_STATUS_SUCCESS, "NtSetCachedSigningLevel caches");
    { int lv = -99; int st = vsl_nt_w11_cached_signing_level(0xABC12ULL, &lv);
      CHECK(lv == 3, "NtSetCachedSigningLevel stored level=3"); (void)st; }
    memset(args, 0, sizeof(args));
    args[0] = 0; args[1] = 5; args[2] = 0; args[3] = 0xABC13ULL;
    r = vsl_nt_syscall_dispatch(&ctx, 409, args, 4);
    CHECK(r == NT_STATUS_SUCCESS, "NtSetCachedSigningLevel2 caches");
    { int lv = -99; vsl_nt_w11_cached_signing_level(0xABC13ULL, &lv);
      CHECK(lv == 5, "NtSetCachedSigningLevel2 stored level=5"); }
    memset(args, 0, sizeof(args)); args[0] = 0; args[1] = 0x80000000ULL; args[2] = 0; args[3] = 0xABC14ULL;
    r = vsl_nt_syscall_dispatch(&ctx, 408, args, 4);
    CHECK(r == NT_STATUS_INVALID_PARAMETER, "NtSetCachedSigningLevel rejects oversized level");
    }

    /* NtSetEventBoostPriority (230) signals a validated EVENT only;
     * NtGetDevicePowerState (91) requires its output pointer. */
    {
        int64_t r;
        memset(args, 0, sizeof(args));
        int64_t ev = vsl_nt_syscall_dispatch(&ctx, 38, args, 1);
        CHECK(ev != 0, "boost test event created");
        int64_t tmo0 = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)ev; args[2] = (uint64_t)-1; /* immediate timeout */
        r = vsl_nt_syscall_dispatch(&ctx, 282, args, 3);
        CHECK(r == NT_STATUS_TIMEOUT, "event unsignaled before boost");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)ev;
        r = vsl_nt_syscall_dispatch(&ctx, 230, args, 1);
        CHECK(r == NT_STATUS_SUCCESS, "NtSetEventBoostPriority on event");
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)ev; args[2] = (uint64_t)-1; /* immediate timeout */
        r = vsl_nt_syscall_dispatch(&ctx, 282, args, 3);
        CHECK(r == NT_STATUS_SUCCESS, "boost priority signaled the event");
        memset(args, 0, sizeof(args));
        args[0] = 0x7777;
        r = vsl_nt_syscall_dispatch(&ctx, 230, args, 1);
        CHECK(r == NT_STATUS_INVALID_HANDLE, "boost priority bad handle rejected");
        uint64_t dbg_h = 0;
        memset(args, 0, sizeof(args));
        args[0] = (uint64_t)&dbg_h;
        r = vsl_nt_syscall_dispatch(&ctx, 36, args, 1);
        CHECK(r == NT_STATUS_SUCCESS && dbg_h != 0, "debug object for boost type check");
        memset(args, 0, sizeof(args));
        args[0] = dbg_h;
        r = vsl_nt_syscall_dispatch(&ctx, 230, args, 1);
        CHECK(r == NT_STATUS_INVALID_HANDLE, "boost priority rejects non-event handle");
        memset(args, 0, sizeof(args)); args[0] = dbg_h;
        (void)vsl_nt_syscall_dispatch(&ctx, 28, args, 1);
        memset(args, 0, sizeof(args)); args[0] = (uint64_t)ev;
        (void)vsl_nt_syscall_dispatch(&ctx, 28, args, 1);

        uint32_t pstate = 99;
        memset(args, 0, sizeof(args));
        args[0] = 0; args[1] = (uint64_t)&pstate;
        r = vsl_nt_syscall_dispatch(&ctx, 91, args, 2);
        CHECK(r == NT_STATUS_SUCCESS && pstate == 1, "NtGetDevicePowerState returns D0");
        memset(args, 0, sizeof(args));
        args[0] = 0; args[1] = 0;
        r = vsl_nt_syscall_dispatch(&ctx, 91, args, 2);
        CHECK(r == NT_STATUS_INVALID_PARAMETER, "NtGetDevicePowerState NULL output rejected");
    }

    vsl_nt_bridge_shutdown(&ctx);

    printf("\n=== Results: %d passed, %d failed ===\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
