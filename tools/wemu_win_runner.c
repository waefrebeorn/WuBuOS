/* wemu_win_runner.c -- Windows runner: executes a static x86-64 Linux ELF via
 * the WEMU interpreter (wemu_cpu.c) with a Linux-syscall -> Windows host bridge.
 * Bypasses the Linux-only native executor (wemu_usermode.c: ucontext/seccomp/
 * clone/kcmp/MPK).  Build: gcc portable core + this file. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include "wemu.h"

/* Linux x86-64 syscall numbers */
enum {
  S_read=0, S_write=1, S_open=2, S_close=3, S_stat=4, S_fstat=5,
  S_lstat=6, S_lseek=8, S_mmap=9, S_mprotect=10, S_munmap=11, S_brk=12,
  S_exit=60, S_exit_group=231, S_getpid=39, S_time=201, S_clock_gettime=228,
  S_openat=257, S_newfstatat=262
};

typedef struct {
    int exit_code;
    uint64_t brk;        /* current program break (flat RAM) */
    uint64_t brk_start;
    uint64_t brk_limit;
    uint64_t mmap_top;
    int fd_map[256];     /* guest fd -> host fd; -1 free; 0/1/2 = stdin/out/err */
} Bridge;

static uint64_t align_up(uint64_t x, uint64_t a) { return (x + a - 1) & ~(a - 1); }

static int read_guest_str(WemuCpu *cpu, uint64_t ptr, char *out, size_t outsz) {
    size_t i = 0;
    while (i + 1 < outsz) {
        uint8_t c;
        if (wemu_mem_read(cpu, ptr + i, &c, 1) != 0) return -1;
        out[i] = (char)c;
        if (c == 0) return 0;
        i++;
    }
    out[i] = 0;
    return -1;
}

static int host_fd(Bridge *b, uint64_t gfd) {
    if (gfd <= 2) return (int)gfd;
    if (gfd >= 256) return -1;
    return b->fd_map[gfd];
}

/* flat-RAM bump allocator (guest VA == GPA, paging off) */
static uint64_t bump_alloc(Bridge *b, uint64_t len) {
    uint64_t p = align_up(b->mmap_top, 0x1000);
    uint64_t need = align_up(len, 0x1000);
    if (p == 0 || p + need > b->brk_limit) return 0;
    b->mmap_top = p + need;
    return p;
}

static int64_t sys_hook(WemuCpu *cpu, uint64_t nr, const uint64_t args[6], void *ud) {
    Bridge *b = (Bridge *)ud;
    switch (nr) {
    case S_exit: case S_exit_group:
        b->exit_code = (int)(args[0] & 0xff);
        wemu_cpu_halt(cpu);
        return 0;
    case S_write: {
        int h = host_fd(b, args[0]);
        if (h < 0) return -9;
        uint64_t count = args[2];
        uint8_t *tmp = malloc(count ? (size_t)count : 1);
        if (!tmp) return -12;
        if (wemu_mem_read(cpu, args[1], tmp, (size_t)count) != 0) { free(tmp); return -14; }
        ssize_t r = write(h, tmp, (size_t)count);
        free(tmp);
        return (int64_t)r;
    }
    case S_read: {
        int h = host_fd(b, args[0]);
        if (h < 0) return -9;
        uint64_t count = args[2];
        uint8_t *tmp = malloc(count ? (size_t)count : 1);
        if (!tmp) return -12;
        ssize_t r = read(h, tmp, (size_t)count);
        if (r > 0 && wemu_mem_write(cpu, args[1], tmp, (size_t)r) != 0) { free(tmp); return -14; }
        free(tmp);
        return (int64_t)r;
    }
    case S_brk: {
        uint64_t addr = args[0];
        if (addr == 0) return (int64_t)b->brk;
        if (addr >= b->brk_start && addr < b->brk_limit) { b->brk = addr; return (int64_t)addr; }
        return (int64_t)b->brk;
    }
    case S_mmap: {
        uint64_t len = args[1];
        if (len == 0) return -12;
        uint64_t p = bump_alloc(b, len);
        if (!p) return -12;
        uint8_t z[4096]; memset(z, 0, sizeof z);
        for (uint64_t o = 0; o < len; o += sizeof z)
            wemu_mem_write(cpu, p + o, z, (size_t)((len - o < sizeof z) ? (len - o) : sizeof z));
        return (int64_t)p;
    }
    case S_munmap: case S_mprotect:
        return 0;
    case S_open: case S_openat: {
        uint64_t pathptr = (nr == S_open) ? args[0] : args[1];
        char path[4096];
        if (read_guest_str(cpu, pathptr, path, sizeof path) != 0) return -14;
        int flags = (nr == S_open) ? (int)args[1] : (int)args[2];
        int mode  = (nr == S_open) ? 0 : (int)args[3];
        int hfd = open(path, flags, mode);
        if (hfd < 0) return -errno;
        for (int g = 3; g < 256; g++)
            if (b->fd_map[g] == -1) { b->fd_map[g] = hfd; return g; }
        close(hfd); return -24; /* -EMFILE */
    }
    case S_close: {
        uint64_t gfd = args[0];
        if (gfd <= 2) return -9;
        int h = host_fd(b, gfd);
        if (h < 0) return -9;
        b->fd_map[gfd] = -1;
        return close(h) == 0 ? 0 : -errno;
    }
    case S_lseek: {
        int h = host_fd(b, args[0]);
        if (h < 0) return -9;
        return (int64_t)lseek(h, (off_t)args[1], (int)args[2]);
    }
    case S_fstat: case S_stat: case S_lstat: case S_newfstatat:
        return -38; /* -ENOSYS (add correct Linux struct stat layout if needed) */
    case S_getpid: return 12345;
    case S_time: return 0;
    case S_clock_gettime: return 0;
    default: return -38; /* -ENOSYS */
    }
}

/* compute ELF image end (max p_vaddr+p_memsz over PT_LOAD), aligned up */
static uint64_t elf_image_end(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    unsigned char hdr[64];
    if (fread(hdr, 1, 64, f) != 64) { fclose(f); return 0; }
    if (memcmp(hdr, "\177ELF", 4) != 0 || hdr[4] != 2 /*64-bit*/ || hdr[5] != 1 /*LSB*/) { fclose(f); return 0; }
    uint64_t phoff, phentsize, phnum;
    memcpy(&phoff, hdr + 32, 8);
    memcpy(&phentsize, hdr + 54, 2);
    memcpy(&phnum, hdr + 56, 2);
    uint64_t end = 0;
    unsigned char *ph = malloc((size_t)phentsize * (phnum ? phnum : 1));
    if (!ph) { fclose(f); return 0; }
    if (fseek(f, (long)phoff, SEEK_SET) != 0 || fread(ph, 1, (size_t)phentsize * phnum, f) != (size_t)phentsize * phnum) { free(ph); fclose(f); return 0; }
    for (uint64_t i = 0; i < phnum; i++) {
        unsigned char *e = ph + (size_t)i * phentsize;
        uint32_t type; memcpy(&type, e, 4);
        if (type != 1 /*PT_LOAD*/) continue;
        uint64_t vaddr, memsz;
        memcpy(&vaddr, e + 16, 8);
        memcpy(&memsz, e + 32, 8);
        uint64_t e2 = vaddr + memsz;
        if (e2 > end) end = e2;
    }
    free(ph);
    fclose(f);
    return align_up(end, 0x1000);
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: wemu_win_runner <elf> [args...]\n"); return 125; }
    const uint64_t RAM = 512ull * 1024 * 1024; /* 512 MiB flat */
    WemuCpu *cpu = wemu_cpu_create(RAM);
    if (!cpu) { fprintf(stderr, "wemu_cpu_create failed\n"); return 125; }

    Bridge b;
    memset(&b, 0, sizeof b);
    b.fd_map[0] = 0; b.fd_map[1] = 1; b.fd_map[2] = 2;
    for (int g = 3; g < 256; g++) b.fd_map[g] = -1;
    uint64_t img_end = elf_image_end(argv[1]);
    if (!img_end) { fprintf(stderr, "wemu_win_runner: cannot parse ELF %s\n", argv[1]); wemu_cpu_destroy(cpu); return 125; }
    b.brk_start = b.brk = img_end;
    b.mmap_top = img_end;
    b.brk_limit = RAM - 0x1000000; /* leave 16 MiB at top for the guest stack */

    if (wemu_cpu_load_elf(cpu, argv[1], NULL, 0, argv + 1) != 0) {
        fprintf(stderr, "wemu_win_runner: failed to load %s\n", argv[1]);
        wemu_cpu_destroy(cpu);
        return 125;
    }
    wemu_cpu_set_syscall_hook(cpu, sys_hook, &b);
    int64_t n = wemu_cpu_run(cpu, (int64_t)1 << 40);
    if (wemu_cpu_fault(cpu)) {
        uint64_t frip = wemu_cpu_rip(cpu);
        uint8_t fb[32]; size_t flen = 0;
        if (wemu_mem_read(cpu, frip, fb, sizeof fb) == 0) flen = sizeof fb;
        fprintf(stderr, "wemu_win_runner: guest fault vector %d at rip=%llx (cr2=%llx, after %lld insns)\n",
                wemu_cpu_fault(cpu), (unsigned long long)frip,
                (unsigned long long)wemu_cpu_fault_addr(cpu), (long long)n);
        fprintf(stderr, "  bytes@rip:"); for (size_t k=0;k<flen;k++) fprintf(stderr," %02x", fb[k]); fprintf(stderr,"\n");
        uint8_t eb[32]; size_t elen = wemu_mem_read(cpu, 0x400078, eb, sizeof eb)==0 ? sizeof eb : 0;
        fprintf(stderr, "  bytes@entry:"); for (size_t k=0;k<elen;k++) fprintf(stderr," %02x", eb[k]); fprintf(stderr,"\n");
        wemu_cpu_destroy(cpu);
        return 125;
    }
    int rc = b.exit_code & 0xff;
    wemu_cpu_destroy(cpu);
    return rc;
}
