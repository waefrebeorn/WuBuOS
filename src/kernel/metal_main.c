/*
 * metal_main.c  --  WuBuOS Bare-Metal Kernel Entry Point
 * 
 * Called from crt0.S after Limine/Stivale2 boot.
 * Initializes all kernel subsystems, then starts the shell.
 */

#include "memory.h"
#include "tasking.h"
#include "vbe.h"
#include "interrupt.h"
#include "interrupt_apic.h"
#include "wubu_apic.h"
#include "input.h"
#include "wubu_gaad.h"
#include "wubu_agi_kernel.h"
#include "wubu_attest.h"
#include "wubu_hive.h"   /* G5: the metal's long-term memory */
#include "fat32.h"       /* G6: the AGI checkpoint file */
#include "ahci.h"        /* Gap DA: the boot volume's disk backend */
#include "wubu_virtio_blk.h"  /* L1: real persistent storage (virtio-blk) */
#include "wubu_pci.h"            /* wubu_pci_scan/find_class: display by class */
#include "wubu_virtio_pci_modern.h" /* read-only modern-virtio boot probe */
#include "wubu_virtio_net.h"  /* L5: bare-metal network (virtio-net) */
#include "wubu_netstack.h"    /* L5: minimal Ethernet/ARP/IPv4/ICMP/UDP */
#include "wubu_probe.h"  /* Gap DB: unified hardware discovery dispatcher */
#include "ps2.h"
#include "klog.h"
#include "wubu_vmm.h"     /* Wave 3: the 2 MB slab arena behind the KV tensor */
#include "wubu_kvfs.h"    /* the tensor's backing provider contract */
#include "../hosted/wubu_metal.h"

/* kernel libc (freestanding): declared here for the boot-path users */
void *memset(void *s, int c, size_t n);

/* Gap DA: the boot volume's AHCI block adapters (the fat32_blk_ops
 * contract: ctx = the ahci hba, port 0). The ahci read/write return
 * the SECTOR COUNT; the fat32 layer expects 0 on success -- the raw
 * returns made every format/mount fail through this backend. */
static int wubu_bootvol_read(void *ctx, uint64_t lba, uint32_t n, void *buf)
{
    return (ahci_read((ahci_hba_t *)ctx, 0, lba, n, buf) == (int)n) ? 0 : -1;
}
static int wubu_bootvol_write(void *ctx, uint64_t lba, uint32_t n,
                              const void *buf)
{
    return (ahci_write((ahci_hba_t *)ctx, 0, lba, n, buf) == (int)n) ? 0 : -1;
}

/* L1: the persistence proof hook -- runs ONLY when a real virtio-blk
 * disk backs the boot volume. First boot: write a deterministic marker
 * file through FAT32 (PERSIST-WROTE). Every later boot of the SAME
 * image: read it back and verify every byte (PERSIST-OK). The payload
 * is a fixed-seed LCG so both boots regenerate it identically -- a RAM
 * sim disk can never produce PERSIST-OK on a fresh QEMU process. */
static void wubu_virtio_persist_selftest(wubu_virtio_blk_t *vb)
{
    uint8_t payload[256], rd[256];
    uint32_t s = 0x57AB1234u;
    for (int i = 0; i < 256; i++) {
        s = s * 1664525u + 1013904223u;
        payload[i] = (uint8_t)(s >> 24);
    }
    fat32_volume *vol = fat32_boot_volume();
    fat32_file_info fi;
    fat32_file f;
    memset(&f, 0, sizeof(f));   /* close() must see a zero handle on failure */
    if (fat32_find(vol, 0, "PERSIST.MRK", &fi) == 0) {
        int ok = (fat32_open(vol, 0, "PERSIST.MRK", "r", &f) == 0 &&
                  fat32_read(&f, rd, sizeof(rd)) == sizeof(rd));
        fat32_close(&f);
        if (ok) {
            for (int i = 0; i < 256; i++)
                if (rd[i] != payload[i]) { ok = 0; break; }
        }
        if (ok)
            klog_printf("PERSIST-OK: marker read back verified across "
                        "reboot (virtio-blk)\n");
        else
            klog_printf("PERSIST-FAIL: marker read-back mismatch\n");
    } else {
        int ok = (fat32_create(vol, 0, "PERSIST.MRK", FAT32_ATTR_ARCHIVE,
                               &fi) == 0 &&
                  fat32_open(vol, 0, "PERSIST.MRK", "w", &f) == 0 &&
                  fat32_write(&f, payload, sizeof(payload)) ==
                      sizeof(payload));
        fat32_close(&f);
        if (ok) {
            fat32_flush(vol);
            wubu_virtio_blk_flush(vb);
            klog_printf("PERSIST-WROTE: marker stored on virtio-blk "
                        "(reboot the same image to verify)\n");
        } else {
            klog_printf("PERSIST-FAIL: marker create/write failed\n");
        }
    }
}

/* Gap G5: the metal's long-term hive -- file-scope (the AGI's memory
 * adapter cannot be a nested function). */
static wubu_hive_t *g_hive;
static uint64_t g_lm_count;
static int lm_put(const char *op, uint64_t id, const char *payload, void *ud)
{
    (void)op; (void)id; (void)ud;
    if (!g_hive || !payload) return -1;
    if (++g_lm_count % 25 != 0) return 0;   /* same cadence as the echo */
    extern void *mem_alloc(size_t);
    size_t len = 0;
    for (const char *p = payload; *p; p++) len++;
    char *copy = (char *)mem_alloc(len + 1);
    if (!copy) return -1;
    for (size_t i = 0; i < len; i++) copy[i] = payload[i];
    copy[len] = '\0';
    extern void *wubu_hive_insert(wubu_hive_t *, void *);
    return (wubu_hive_insert(g_hive, copy) != NULL) ? 0 : -1;
}

void metal_lm_setup(void *agi)
{
    extern void *mem_alloc(size_t);
    extern void mem_free(void *);
    extern wubu_hive_t *wubu_hive_new(size_t, void *(*)(size_t), void (*)(void *));
    extern void wubu_agi_kernel_set_memory(wubu_agi_kernel_t *,
                                           int (*)(const char *, uint64_t,
                                                   const char *, void *),
                                           void *);
    g_hive = wubu_hive_new(64, mem_alloc, mem_free);
    if (g_hive) {
        wubu_agi_kernel_set_memory((wubu_agi_kernel_t *)agi, lm_put, NULL);
        klog_printf("WuBuOS: long-term hive armed (gap G5)\n");
    }
}
#include <stdint.h>

/* Inline assembly helpers for freestanding mode */
#define ASM_VOLATILE(x) __asm__ __volatile__(x)
#define CLI() ASM_VOLATILE("cli")
#define STI() ASM_VOLATILE("sti")
#define HLT() ASM_VOLATILE("hlt")
#define PAUSE() ASM_VOLATILE("pause")

/* ==================================================================
 * External symbols from linker script / crt0
 * ================================================================= */
/* External symbols from linker script / crt0.
 * ARRAY declarations: the linker symbols are ADDRESSES; `extern
 * uint64_t x` would make the compiler LOAD the value AT the symbol
 * (garbage) instead of taking its address. */
extern char _kernel_start[];
extern char _kernel_end[];
extern char _bss_start[];
extern char _bss_end[];
extern char _stack_top[];

/* Gap J6: the kernel.ld ALIGN(16) fix -- assert at BOOT time (the
 * linker symbols are not compile-time constants) that the image + the
 * stack top are 16-byte aligned, so a future linker-script drift trips
 * a loud early halt instead of the movaps #GP class of corruption. */
static inline void kernel_alignment_assert(void)
{
    /* ARRAY declarations: the linker symbols are ADDRESSES, and
     * `extern uint64_t x` would make the compiler LOAD the value AT the
     * symbol (garbage!) instead of taking its address. The array form
     * makes (uintptr_t)x the symbol's address. This was the silent
     * intermittent boot hang: the assert read whatever sat at the image
     * start / stack top and fired on the garbage. */
    extern char _image_start[], _stack_top[];
    /* The ABI: the kernel is entered with rsp % 16 == 8 (a call pushed
     * 8); the compiler's 16-byte SSE stores then land on 16-byte
     * boundaries. A misaligned image or stack makes movaps #GP -- the
     * vmm-init crash class. NOTE: _kernel_start is the BSS END in the
     * linker script (a historical misnomer); _image_start is the true
     * text base and the right thing to check. */
    if ((uintptr_t)_image_start % 16 != 0 ||
        (uintptr_t)_stack_top % 16 != 0) {
        /* Raw serial FIRST: klog is not initialized yet at this point,
         * so a klog_printf-only panic is a SILENT halt. The raw bytes
         * make the failure visible in the boot trace. */
        __asm__ __volatile__(
            "movw $0x3F8, %%dx\n movb $'A', %%al\n outb %%al, %%dx\n"
            "movb $'L', %%al\n outb %%al, %%dx\n"
            "movb $'I', %%al\n outb %%al, %%dx\n"
            "movb $'G', %%al\n outb %%al, %%dx\n"
            "movb $'!', %%al\n outb %%al, %%dx\n" ::: "dx", "al");
        klog_printf("WuBuOS PANIC: kernel image misaligned (ld script?)\n");
        for (;;) __asm__ __volatile__("cli; hlt");
    }
}


/* =================================================================
 * Limine boot-protocol detection flag
 *
 * Written by crt0.S (64-bit phase) BEFORE kernel_main is called:
 *   g_limine_ok = 1  -> booted via Limine; the limine_*_request.response
 *                        pointers were populated by the loader and are valid.
 *   g_limine_ok = 0  -> booted via multiboot / `qemu -kernel`; the .response
 *                        fields are uninitialized garbage and MUST NOT be
 *                        dereferenced (would #PF triple-fault).
 *
 * Lives in .data (initialized, not BSS) deliberately: kernel_main zeroes BSS
 * below, and if this flag were in BSS the zeroing would clobber the value
 * crt0 already set.  `used` + `volatile` keep the linker from stripping it
 * (its only writer is assembly, invisible to the C compiler).
 * ================================================================= */
__attribute__((used, section(".data"))) volatile uint8_t g_limine_ok = 0;

/* =================================================================
 * Limine/Stivale2 boot info (passed in registers)
 * ================================================================= */

struct limine_framebuffer {
    uint64_t address;
    uint64_t width;
    uint64_t height;
    uint64_t pitch;
    uint16_t bpp;
    uint8_t memory_model;
    uint8_t red_mask_size, red_mask_shift;
    uint8_t green_mask_size, green_mask_shift;
    uint8_t blue_mask_size, blue_mask_shift;
    uint8_t reserved;
};

struct limine_memmap_entry {
    uint64_t base;
    uint64_t length;
    uint64_t type;
};

struct limine_memmap_response {
    uint64_t revision;
    uint64_t entry_count;
    struct limine_memmap_entry *entries[];
};

/* Limine requests (placed in .rodata) */
__attribute__((section(".limine_requests")))
static volatile struct {
    uint64_t id[4];
    uint64_t revision;
    void *response;
} limine_framebuffer_request = {
    .id = {0xc7b1dd30df4c8b88, 0x6e1b0a4b5b8d7c0a, 0, 0},
    .revision = 0
};

__attribute__((section(".limine_requests")))
static volatile struct {
    uint64_t id[4];
    uint64_t revision;
    void *response;
} limine_memmap_request = {
    .id = {0x67cf3d9d378a806f, 0xc323c3c6f73f3e2a, 0, 0},
    .revision = 0
};

/* =================================================================
 * L4: GOP/Limine framebuffer fallback (real-hardware UEFI display)
 *
 * When the Bochs DISPI interface is absent -- every real UEFI machine
 * whose GPU has no native driver yet -- the firmware (Limine, or the
 * WuBuFW chainloader publishing GOP) still hands us a live linear
 * framebuffer in limine_framebuffer_request.response. Map it with the
 * SAME page mapper the Bochs LFB path uses (wubu_vmm_map_page, one
 * owner) and point the renderer at it (vbe_set_render_target_pitched,
 * honoring the response's real pitch). 32bpp XRGB8888 only: anything
 * else is refused with a loud serial message, never faked.
 *
 * WUBU_FORCE_GOP_FB (build flag) forces this path even when Bochs IS
 * present, so the fallback is testable under QEMU stdvga.
 * ================================================================= */

/* Higher-half VA for the GOP surface. Deliberately NOT the Bochs LFB VA
 * (0xffffffff90000000): that window is shared with the demand-zero demo
 * and the 9P app loader, and the two display paths must never alias. */
#define WUBU_GOP_FB_VA 0xffffffff94000000ull
/* L20: the Bochs LFB gets its OWN VA inside the kernel syscall-validation
 * window. It used to map at 0x90000000 — the N9 app / demand-zero demo
 * region — and pre-vmm-init, so its first PT page was recycled by the
 * bitmap reset and silently refilled with RAM by the demand registration
 * (first framebuffer row wrote to RAM, invisible). Now: distinct VA,
 * mapped AFTER wubu_vmm_init, like the GOP path. */
#define WUBU_BOCHS_LFB_VA 0xffffffff98000000ull

/* Render selftest: write a known pattern through the PUBLIC render API,
 * then read it back through the raw mapped surface (independent of the
 * renderer's own accessors). Real pixels or it didn't happen. */
static void gop_fb_selftest(uint32_t *surf, int w, int h, uint64_t pitch)
{
    vbe_set_pixel(0, 0, 0x00FF0000u);
    vbe_set_pixel(w - 1, 0, 0x0000FF00u);
    vbe_set_pixel(0, h - 1, 0x000000FFu);
    vbe_set_pixel(w - 1, h - 1, 0x00FFFFFFu);
    vbe_set_pixel(1, 1, 0x00ABCDEFu);      /* row 1: proves the stride */
    if (w >= 8 && h >= 8)
        vbe_fill_rect(4, 2, 3, 3, 0x00123456u);

    volatile uint32_t *raw = (volatile uint32_t *)surf;
    const uint64_t stride = pitch / 4;
    struct { int x, y; uint32_t c; } px[8];
    unsigned n = 0;
    px[n].x = 0;     px[n].y = 0;     px[n].c = 0x00FF0000u; n++;
    px[n].x = w - 1; px[n].y = 0;     px[n].c = 0x0000FF00u; n++;
    px[n].x = 0;     px[n].y = h - 1; px[n].c = 0x000000FFu; n++;
    px[n].x = w - 1; px[n].y = h - 1; px[n].c = 0x00FFFFFFu; n++;
    px[n].x = 1;     px[n].y = 1;     px[n].c = 0x00ABCDEFu; n++;
    if (w >= 8 && h >= 8) {
        px[n].x = 4; px[n].y = 2; px[n].c = 0x00123456u; n++;
        px[n].x = 6; px[n].y = 4; px[n].c = 0x00123456u; n++;
        px[n].x = 5; px[n].y = 3; px[n].c = 0x00123456u; n++;
    }
    unsigned ok = 0;
    for (unsigned i = 0; i < n; i++) {
        uint32_t got = raw[(uint64_t)px[i].y * stride + (uint64_t)px[i].x];
        if (got == px[i].c) ok++;
        else klog_printf("WuBuOS: GOP selftest mismatch (%d,%d): "
                         "wrote=%x read=%x\n", px[i].x, px[i].y,
                         px[i].c, got);
    }
    /* Cross-check the renderer's own read path agrees with the surface. */
    if (vbe_get_pixel(1, 1) != 0x00ABCDEFu) {
        klog_printf("WuBuOS: GOP selftest: vbe_get_pixel disagrees\n");
    } else {
        ok++; n++;
    }
    if (ok == n)
        klog_printf("WuBuOS: GOP fb selftest PASS (%u pixels verified "
                    "via mapped fb)\n", ok);
    else
        klog_printf("WuBuOS: GOP fb selftest FAIL (%u/%u pixels)\n", ok, n);
}

static void gop_fb_attach(struct limine_framebuffer *gfb)
{
    klog_printf("WuBuOS: GOP fb response: phys=%x %ux%u pitch=%u bpp=%u "
                "model=%u\n", gfb->address, (unsigned)gfb->width,
                (unsigned)gfb->height, (unsigned)gfb->pitch,
                (unsigned)gfb->bpp, (unsigned)gfb->memory_model);
    if (!gfb->address || !gfb->width || !gfb->height || !gfb->pitch ||
        gfb->width > 0xFFFFu || gfb->height > 0xFFFFu) {
        klog_printf("WuBuOS: GOP fb refused: degenerate geometry "
                    "(black screen, no panel)\n");
        return;
    }
    if (gfb->bpp != 32) {
        klog_printf("WuBuOS: GOP fb refused: bpp=%u (only 32bpp supported) "
                    "-- no display, not faking it\n", (unsigned)gfb->bpp);
        return;
    }
    if (gfb->memory_model != 0 ||
        gfb->red_mask_size != 8   || gfb->red_mask_shift != 16 ||
        gfb->green_mask_size != 8 || gfb->green_mask_shift != 8 ||
        gfb->blue_mask_size != 8  || gfb->blue_mask_shift != 0) {
        klog_printf("WuBuOS: GOP fb refused: pixel layout is not XRGB8888 "
                    "(model=%u r=%u<<%u g=%u<<%u b=%u<<%u) -- no display\n",
                    (unsigned)gfb->memory_model,
                    (unsigned)gfb->red_mask_size, (unsigned)gfb->red_mask_shift,
                    (unsigned)gfb->green_mask_size, (unsigned)gfb->green_mask_shift,
                    (unsigned)gfb->blue_mask_size, (unsigned)gfb->blue_mask_shift);
        return;
    }
    const uint64_t rowbytes = gfb->width * 4;
    if (gfb->pitch < rowbytes) {
        klog_printf("WuBuOS: GOP fb refused: pitch=%u < width*4=%u "
                    "(black screen, no panel)\n",
                    (unsigned)gfb->pitch, (unsigned)rowbytes);
        return;
    }
    /* Map the WHOLE padded surface (pitch*height), page by page, with the
     * same mapper + P|RW flags as the Bochs LFB path. The firmware fb base
     * is normally page-aligned; handle a sub-page offset honestly anyway. */
    extern int wubu_vmm_map_page(uint64_t, uint64_t, uint32_t);
    const uint64_t off   = gfb->address & 0xFFFull;
    const uint64_t phys  = gfb->address & ~0xFFFull;
    const uint64_t bytes = off + gfb->pitch * gfb->height;
    const uint32_t pages = (uint32_t)((bytes + 0xFFF) >> 12);
    uint32_t nmapped = 0;
    for (uint32_t i = 0; i < pages; i++)
        if (wubu_vmm_map_page(WUBU_GOP_FB_VA + (uint64_t)i * 4096,
                              phys + (uint64_t)i * 4096, 3) == 0)
            nmapped++;
    if (nmapped != pages) {
        klog_printf("WuBuOS: GOP fb mapped %u/%u pages (staying RAM fb)\n",
                    nmapped, pages);
        return;
    }
    uint32_t *surf = (uint32_t *)(uintptr_t)(WUBU_GOP_FB_VA + off);
    vbe_set_render_target_pitched(surf, (int)gfb->width, (int)gfb->height,
                                  gfb->pitch);
    vbe_set_scanout_phys((uint64_t)gfb->address);   /* the compositor seam */
    klog_printf("WuBuOS: display LIVE via GOP (%dx%d@32, fb phys=%x "
                "pitch=%u, %u pages mapped)\n",
                (int)gfb->width, (int)gfb->height, gfb->address,
                (unsigned)gfb->pitch, nmapped);
    gop_fb_selftest(surf, (int)gfb->width, (int)gfb->height, gfb->pitch);
}

/* ==================================================================
 * Shell task entry (defined in wubu_shell.c)
 * ================================================================= */
extern void wubu_shell_run(void *arg);

/* =================================================================
 * Kernel Main  --  Bare Metal Entry
 * ================================================================= */

/* ---- the KV tensor's backing: 2 MB slabs from the vmm arena ----------
 * One physically contiguous, 2 MB-aligned run mapped PS=1 per slab, so the
 * tensor the AGI reads and a GPU would DMA are the same memory. A refusal
 * returns NULL and kvfs falls back to the heap. */
static void *kv_slab_acquire(size_t bytes, uint32_t *out_slabs)
{
    if (!out_slabs || bytes == 0) return NULL;
    uint64_t slabs = ((uint64_t)bytes + WUBU_VMM_HUGE_SLAB_BYTES - 1) /
                     WUBU_VMM_HUGE_SLAB_BYTES;
    if (slabs == 0 || slabs > WUBU_VMM_HUGE_SLOTS) return NULL;
    uint64_t va = wubu_vmm_huge_arena_alloc((uint32_t)slabs);
    if (!va) return NULL;
    *out_slabs = (uint32_t)slabs;
    return (void *)(uintptr_t)va;
}

static void kv_slab_release(void *mem, uint32_t slabs)
{
    if (mem) wubu_vmm_huge_arena_free((uint64_t)(uintptr_t)mem, slabs);
}

void kernel_main(void *boot_info) {
    (void)boot_info;  /* Parsed from registers in crt0.S */
    /* Gap J6: the image-alignment boot check FIRST (before anything
     * touches the heap -- the movaps #GP class of corruption). */
    kernel_alignment_assert();
    /* Raw serial heartbeat (no klog/string dependency) so we can tell from
     * the QEMU -serial trace whether we actually reached kernel_main and
     * where the boot dies.  'Z' = entered, 'A' = BSS zeroed, 'B' = heap ok. */
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'1', %%al\n outb %%al, %%dx\n movb $'6', %%al\n outb %%al, %%dx" ::: "dx","al");

    /* 1. Zero BSS FIRST -- before any subsystem init.  klog_init() below
     * sets g_klog_ready (a BSS variable); zeroing BSS *after* init would
     * wipe that flag and every later klog_printf would silently no-op. */
    /* crt0.S already zeroed _bss_start.._bss_end with one `rep stosb`
     * before it called us (it owns that region: WuBuFW's live page tables
     * sit inside it while the loader runs). This loop was a second full
     * pass over ~700 KB -- measured 348k of the boot's guest steps -- and
     * it also wiped the klog state crt0 had just initialised, which is why
     * klog_init() is called again below. One owner: crt0. */
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'1', %%al\n outb %%al, %%dx\n movb $'7', %%al\n outb %%al, %%dx" ::: "dx","al");

    /* Diagnostic: emit fixed bytes (no deref) to bracket klog_init. */
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'1', %%al\n outb %%al, %%dx\n movb $'8', %%al\n outb %%al, %%dx" ::: "dx","al");
    klog_init();
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'1', %%al\n outb %%al, %%dx\n movb $'9', %%al\n outb %%al, %%dx" ::: "dx","al");
    klog_printf("WuBuOS: kernel_main entered (long mode OK)\n");
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'2', %%al\n outb %%al, %%dx\n movb $'0', %%al\n outb %%al, %%dx" ::: "dx","al");
    klog_printf("WuBuOS: BSS zeroed\n");

    /* 1b. Consume the WuBuFW loader handoff (firmware attestation +
     * kernel digest). The AGI supervisor gates self-improvement promotion
     * on this: no attestation -> no self-modification. */
    {
        static const char hexd[] = "0123456789ABCDEF";
        char hexbuf[65];
        char *o = hexbuf;
        uint8_t p4[32];
        /* Gap I5: the loader->kernel ABI version negotiation. The
         * handoff block starts with the version; a future loader with
         * an incompatible ABI must be refused loudly, not misread. */
        volatile uint32_t *hd = (volatile uint32_t *)(uintptr_t)0x91000;
        uint32_t abi_ver = (hd && hd[0] == 1) ? 1 : 0;
        if (abi_ver == 0) {
            klog_printf("WuBuOS: loader ABI version mismatch/absent -- "
                        "promotion disabled\n");
        }
        if (wubu_attest_load_scratch() == 0 && wubu_attest_pcr4_digest(p4) == 0) {
            for (int i = 0; i < 32; i++) {
                *o++ = hexd[p4[i] >> 4]; *o++ = hexd[p4[i] & 15];
            }
            *o = 0;
            klog_printf("WuBuOS: firmware attestation consumed (boot=%d sb=%d setup=%d pcr4=%s)\n",
                        (int)wubu_attest_boot_counter(),
                        wubu_attest_sb_enabled() ? 1 : 0,
                        wubu_attest_setup_mode() ? 1 : 0, hexbuf);
        } else {
            klog_printf("WuBuOS: no firmware attestation (loader handoff absent) "
                        "-- self-improve promotion disabled\n");
        }
    }
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'2', %%al\n outb %%al, %%dx\n movb $'1', %%al\n outb %%al, %%dx" ::: "dx","al");

    /* 2. Initialize memory allocator FIRST (everything needs it) */
    /* Calculate available memory from Limine memmap (only if we actually
     * booted via Limine; g_limine_ok is set by crt0 and gates the otherwise
     * uninitialized .response pointers so a multiboot boot can't deref garbage). */
    uint64_t mem_size = 64 * 1024 * 1024;  /* Default 64MB fallback */
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'2', %%al\n outb %%al, %%dx\n movb $'2', %%al\n outb %%al, %%dx" ::: "dx","al");
    /* Gap I7: the Limine memory map is actually USED (was dead code).
     * When the boot went through Limine, the usable-RAM entries size
     * the heap instead of the 64 MB fallback. */
    if (g_limine_ok && limine_memmap_request.response) {
        struct limine_memmap_response *resp = limine_memmap_request.response;
        uint64_t usable = 0;
        for (uint64_t i = 0; i < resp->entry_count; i++) {
            if (resp->entries[i]->type == 0) {  /* Usable RAM */
                usable += resp->entries[i]->length;
            }
        }
        if (usable > mem_size) {
            mem_size = usable;
            klog_printf("WuBuOS: heap sized by the Limine memmap (%u MB usable)\n",
                        (unsigned)(usable >> 20));
        }
    }
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'2', %%al\n outb %%al, %%dx\n movb $'3', %%al\n outb %%al, %%dx" ::: "dx","al");
    if (mem_init(mem_size) != 0) {
        klog_printf("WuBuOS PANIC: mem_init failed\n");
        for (;;) { CLI(); HLT(); }
    }
    klog_printf("WuBuOS: heap initialized (%u MB)\n", (unsigned)(mem_size >> 20));
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'2', %%al\n outb %%al, %%dx\n movb $'4', %%al\n outb %%al, %%dx" ::: "dx","al");

    /* 3. Initialize interrupt subsystem (IDT, PIC, PIT) */
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'2', %%al\n outb %%al, %%dx\n movb $'5', %%al\n outb %%al, %%dx" ::: "dx","al");
    if (interrupt_init() != 0) {
        klog_printf("WuBuOS PANIC: interrupt_init failed\n");
        for (;;) { CLI(); HLT(); }
    }
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'2', %%al\n outb %%al, %%dx\n movb $'6', %%al\n outb %%al, %%dx" ::: "dx","al");
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'2', %%al\n outb %%al, %%dx\n movb $'7', %%al\n outb %%al, %%dx" ::: "dx","al");
    klog_printf("WuBuOS: interrupts initialized\n");

    /* 3b. Program the PIT (IRQ0 @ 100 Hz) + register the timer handler.
     * WITHOUT this, g_tick never advances: task_sleep never wakes tasks,
     * preemption never fires, and the AGI supervisor uptime stays 0. */
    if (pit_init(100) != 0) {
        klog_printf("WuBuOS PANIC: pit_init failed\n");
        for (;;) { CLI(); HLT(); }
    }
    klog_printf("WuBuOS: PIT timer @ 100 Hz\n");

    /* 3c. Enable the APIC (q35-correct delivery) + interrupts GLOBALLY.
     * crt0 cli'd at entry and nothing ever sti'd, so no hardware IRQ was
     * delivered: g_tick stayed 0 (task_sleep never woke tasks, no
     * preemption) and the AGI uptime never advanced.  And on q35 the
     * PIT/keyboard/mouse lines are wired to the I/O APIC, whose
     * redirection table was never programmable (broken accessor) -- the
     * APIC bring-up fixes both. */
    if (wubu_apic_enable() != 0) {
        klog_printf("WuBuOS PANIC: APIC enable failed\n");
        for (;;) { CLI(); HLT(); }
    }
    STI();
    klog_printf("WuBuOS: interrupts enabled (APIC mode)\n");

    /* 4. Initialize VBE/DRM-KMS framebuffer */
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'2', %%al\n outb %%al, %%dx\n movb $'8', %%al\n outb %%al, %%dx" ::: "dx","al");
    int fb_width = 1920, fb_height = 1080;
    int gop_fb_pending = 0;   /* L4: GOP fallback attaches after vmm init */
    int bochs_lfb_pending = 0; /* L20: Bochs LFB attaches after vmm init */
    uint64_t bochs_lfb_phys = 0;
    struct limine_framebuffer *fb = NULL;
    if (g_limine_ok && limine_framebuffer_request.response) {
        fb = limine_framebuffer_request.response;
        fb_width = fb->width;
        fb_height = fb->height;
        /* Map framebuffer - already identity-mapped by Limine */
        /* VBE init will use this directly */
    }
    if (vbe_init(fb_width, fb_height) != 0) {
        klog_printf("WuBuOS: VBE init failed (non-fatal under emulator)\n");
    } else {
        klog_printf("WuBuOS: VBE initialized (%ux%u)\n", fb_width, fb_height);
    }
    /* Bare-metal display increment 1: enable the Bochs VBE linear
     * framebuffer directly (ports 0x1CE/0x1CF, no int 0x10) and record the
     * LFB base. Pure-additive -- rendering still goes to the RAM buffers
     * until the mapping+attach increment lands, so absence is harmless. */
    {
        extern uint64_t vbe_bochs_enable(int, int, int);
        extern uint16_t vbe_bochs_id(void);
        uint64_t lfb = 0;
#ifdef WUBU_FORCE_GOP_FB
        /* Test build: force the GOP fallback even though QEMU stdvga HAS
         * Bochs DISPI. Do not touch the DISPI registers at all -- the
         * firmware's GOP mode must stay latched for the fallback. */
        klog_printf("WuBuOS: WUBU_FORCE_GOP_FB set -- Bochs DISPI forced "
                    "off (GOP fallback)\n");
#else
        klog_printf("WuBuOS: dispi ID raw=%x\n", (unsigned)vbe_bochs_id());
        lfb = vbe_bochs_enable(fb_width, fb_height, 32);
#endif
        if (lfb) {
            /* Read back the latched mode + the VGA PCI BAR0 (the real LFB). */
            extern uint16_t vbe_dispi_read_reg(uint16_t);
            klog_printf("WuBuOS: bochs mode now %ux%u bpp=%u\n",
                        vbe_dispi_read_reg(0x1), vbe_dispi_read_reg(0x2),
                        vbe_dispi_read_reg(0x3));
            /* Find the DISPLAY by class, never by a hardcoded slot. This used
             * to read config 00:02.0 -- on q35 that slot is the NIC (vendor
             * 0x10D3), so the "LFB" was a network device's MMIO window: the
             * desktop was drawn into it and the real scanout stayed empty. */
            uint32_t bar0 = 0;
            {
                extern int wubu_pci_scan(wubu_pci_dev_t *out, int max);
                extern int wubu_pci_find_class(wubu_pci_dev_t *devs, int n,
                                               uint8_t class_code, uint8_t subclass);
                extern uint32_t wubu_pci_read32(uint8_t bus, uint8_t dev,
                                                uint8_t fn, uint8_t off);
                wubu_pci_dev_t devs[WUBU_PCI_MAX_DEVS];
                int ndev = wubu_pci_scan(devs, WUBU_PCI_MAX_DEVS);
                int di = wubu_pci_find_class(devs, ndev, 0x03, 0x00);   /* VGA */
                if (di < 0) di = wubu_pci_find_class(devs, ndev, 0x03, 0x80);
                if (di >= 0) {
                    bar0 = wubu_pci_read32(devs[di].bus, devs[di].dev,
                                           devs[di].fn, 0x10);
                    klog_printf("WuBuOS: display at %x:%x.%x BAR0=%x (by class)\n",
                                devs[di].bus, devs[di].dev, devs[di].fn, bar0);
                } else {
                    klog_printf("WuBuOS: no display-class PCI device; keeping "
                                "the firmware framebuffer\n");
                }
            }
            klog_printf("WuBuOS: VGA PCI BAR0=%x\n", bar0);
            if (bar0)
                lfb = (uint64_t)(bar0 & ~0xFFFull);   /* mask bar type bits */
            klog_printf("WuBuOS: bochs VBE mode %dx%d@32 LFB phys=%x\n",
                        fb_width, fb_height, (unsigned)(lfb & 0xFFFFFFFFull));
            /* L20: defer the mapping until AFTER wubu_vmm_init() — same
             * rule as the GOP path (the mapper's PT pages come from the
             * vmm pool, whose bitmap wubu_vmm_init RESETS; a pre-init
             * mapping loses its first PT page). The old code mapped here
             * at 0x90000000 and survived only because the demand-zero
             * demo registration refilled the clobbered PTE with RAM —
             * the first framebuffer row was secretly RAM. */
            bochs_lfb_pending = 1;
            bochs_lfb_phys = lfb;
            klog_printf("WuBuOS: bochs LFB present -- attaching after vmm init\n");
        } else if (g_limine_ok && limine_framebuffer_request.response) {
            /* L4: no Bochs LFB (real UEFI hardware) or forced off -- the
             * firmware already gave us a GOP framebuffer. Defer the attach
             * until AFTER wubu_vmm_init(): the mapper allocates page-table
             * pages from the vmm pool, and wubu_vmm_init() RESETS that
             * pool's bitmap -- a pre-init mapping's PT pages get handed
             * out again and the surface #PFs the first time a task draws
             * (measured: cr2=GOP_VA in vbe_clear). Post-init allocations
             * are bitmap-tracked and survive. */
            gop_fb_pending = 1;
            klog_printf("WuBuOS: GOP fb present -- attaching after vmm init\n");
        } else {
            klog_printf("WuBuOS: bochs VBE absent (black screen, no panel)\n");
        }
    }
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'2', %%al\n outb %%al, %%dx\n movb $'9', %%al\n outb %%al, %%dx" ::: "dx","al");

    /* 5. Initialize GAAD (φ-structured allocation for window snap) */
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'3', %%al\n outb %%al, %%dx\n movb $'0', %%al\n outb %%al, %%dx" ::: "dx","al");
    extern void wubu_gaad_init(void);
    wubu_gaad_init();

    /* 6. Initialize input subsystem (PS/2 + evdev fallback) */
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'3', %%al\n outb %%al, %%dx\n movb $'1', %%al\n outb %%al, %%dx" ::: "dx","al");
    input_init();

    /* 6b. Initialize PS/2 keyboard/mouse for bare metal */
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'3', %%al\n outb %%al, %%dx\n movb $'2', %%al\n outb %%al, %%dx" ::: "dx","al");
    int fb_w = 1920, fb_h = 1080;
    if (g_limine_ok && limine_framebuffer_request.response) {
        struct limine_framebuffer *fb2 = limine_framebuffer_request.response;
        fb_w = fb2->width;
        fb_h = fb2->height;
    }
    ps2_probe_t ps2p;
    ps2_init(fb_w, fb_h, &ps2p);
    klog_printf("WuBuOS: PS2 self-test=%d kbd_id=%x mouse_id=%x ack=%d flags=%x\n",
                ps2p.self_test, (unsigned)ps2p.kbd_id,
                (unsigned)ps2p.mouse_id, ps2p.mouse_ack, (unsigned)ps2p.flags);
    klog_printf("WuBuOS: input/PS2 initialized\n");

    /* 6c. Discover ALL hardware (GPU/audio/storage/network/input/power/
     * virtual) via the unified probe dispatcher, then publish the machine
     * matrix to KV-FS so the Brain reads /kv/world/hw_matrix. This is the
     * "runs on everything" spine — every subsystem driver is bound here. */
    wubu_probe_all();
    klog_printf("WuBuOS: hardware probe complete (matrix published)\n");

    /* 7. Initialize tasking (cooperative scheduler, PIT timer) */
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'3', %%al\n outb %%al, %%dx\n movb $'3', %%al\n outb %%al, %%dx" ::: "dx","al");
    if (tasking_init() != 0) {
        klog_printf("WuBuOS PANIC: tasking_init failed\n");
        for (;;) { CLI(); HLT(); }
    }
    klog_printf("WuBuOS: tasking initialized\n");

    /* 7b. The /theme graphic-set namespace (self-modifying UI) +
     *     the unified input layer (GameInput-style, one event model) +
     *     the vmm (page allocator + demand-zero regions). */
    extern void wubu_ktheme_init(void);
    extern void wubu_hid_init(void);
    extern void wubu_vmm_init(void);
    extern uint64_t wubu_vmm_register_demand(uint64_t, uint32_t);
    wubu_ktheme_init();
    wubu_hid_init();
    wubu_vmm_init();
    /* L4: NOW map + attach the GOP framebuffer (see the deferral note at
     * the display block): the vmm bitmap is live, so the mapper's PT-page
     * allocations are owned and never recycled under the surface. */
    if (gop_fb_pending)
        gop_fb_attach(limine_framebuffer_request.response);
    /* L20: NOW map + attach the Bochs LFB at its own VA (post-init PT
     * allocations are bitmap-tracked and survive; the 0x90000000 region
     * stays demand-zero RAM for N9 apps / the console demo). */
    if (bochs_lfb_pending) {
        extern int  wubu_vmm_map_page(uint64_t, uint64_t, uint32_t);
        extern void vbe_set_render_target(uint32_t *, int, int);
        const uint64_t bytes = (uint64_t)fb_width * fb_height * 4;
        const uint32_t pages = (uint32_t)((bytes + 0xFFF) >> 12);
        uint32_t nmapped = 0;
        for (uint32_t i = 0; i < pages; i++)
            if (wubu_vmm_map_page(WUBU_BOCHS_LFB_VA + (uint64_t)i * 4096,
                                  bochs_lfb_phys + (uint64_t)i * 4096, 3) == 0)
                nmapped++;
        if (nmapped == pages) {
            vbe_set_render_target((uint32_t *)(uintptr_t)WUBU_BOCHS_LFB_VA,
                                  fb_width, fb_height);
            vbe_set_scanout_phys(bochs_lfb_phys);   /* the compositor seam */
            klog_printf("WuBuOS: bare-metal display LIVE (%dx%d@32, "
                        "%u LFB pages mapped)\n", fb_width, fb_height,
                        nmapped);
        } else {
            klog_printf("WuBuOS: LFB mapped %u/%u pages (staying RAM fb)\n",
                        nmapped, pages);
        }
    }
    /* D1: map bound devices' MMIO BARs through the single registry owner.
     * This MUST stay after wubu_vmm_init(): the mapper allocates PT pages
     * from the VMM pool, which init resets. Fail-soft -- an unmapped BAR
     * leaves the device routable, just without an MMIO window. */
    extern int wubu_drv_map_all_mmio(void);
    int nmio = wubu_drv_map_all_mmio();
    klog_printf("WuBuOS: %d device MMIO BARs mapped\n", nmio);
    {
        extern int wubu_drv_registry_line(char *out, size_t cap);
        char reg[128];
        if (wubu_drv_registry_line(reg, sizeof(reg)) > 0)
            klog_printf("WuBuOS: driver registry %s\n", reg);
    }

    /* interrupt-driven serial RX (gap E2): UART IRQ -> wubu_sync FIFO */
    extern void wubu_serial_init(void);
    wubu_serial_init();
    /* a demand-zero demo region in the free higher-half space */
    wubu_vmm_register_demand(0xffffffff90000000ull, 4096);
    klog_printf("WuBuOS: /theme + unified input + vmm + serial ready\n");
    /* 8. Timer-driven PREEMPTION. The tracked #GP (resumed iretq with the
     * NT flag + no TSS) is fixed: wubu_tss installs a real TSS64 + GDT
     * (stray task-returns defined), and tasking_switch.S masks NT out of
     * the restored rflags (the kernel never hardware-task-switches). */
    extern void wubu_tss_init(void);
    wubu_tss_init();
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'3', %%al\n outb %%al, %%dx\n movb $'4', %%al\n outb %%al, %%dx" ::: "dx","al");
    extern void task_preempt_enable(void);
    task_preempt_enable();

    /* Gap E7: arm the 8254 channel-2 hardware watchdog (2s one-shot);
     * the PIT tick feeds it from here on. If the kernel ever stalls,
     * the countdown fires and the panic path reports it. */
    extern int wdt_arm(uint32_t);
    wdt_arm(2000);

    /* Gap H6: publish the vDSO page (read-only, counters refreshed by
     * the tick -- user space reads time without a trap). */
    extern int wubu_vdso_init(void);
    wubu_vdso_init();

    /* 9. Boot the AGI kernel supervisor (ring-0 operator + agent realm).
     *    This replaces the old `for(;;) HLT();` shell: the OS is now an AGI
     *    kernel -- it decomposes the viewport via GAAD, spawns a co-resident
     *    REALM_AGENT task, and runs the independent-verifier self-improve loop
     *    ticked by the PIT timer. Safe by default (no verifier => no promote). */
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'3', %%al\n outb %%al, %%dx\n movb $'5', %%al\n outb %%al, %%dx" ::: "dx","al");
    int agi_w = 1920, agi_h = 1080;
    if (g_limine_ok && limine_framebuffer_request.response) {
        struct limine_framebuffer *fb3 = limine_framebuffer_request.response;
        agi_w = (int)fb3->width;
        agi_h = (int)fb3->height;
    }
    wubu_agi_kernel_t *agi = wubu_agi_kernel_init(agi_w, agi_h);
    if (!agi) {
        klog_printf("WuBuOS PANIC: agi_kernel_init failed\n");
        for (;;) { CLI(); HLT(); }
    }
    klog_printf("WuBuOS: AGI kernel booted (regions=%d)\n",
                wubu_agi_kernel_region_count(agi));

    /* A3 (docs/GAP_ROADMAP.md): the booted-image 9P proof -- the kernel
     * fetches /n/apps/agi-demo.bin over COM2 from the host 9P server and runs
     * it through the loader, printing RESULT: PASS. COM1 log only. */
    extern int wubu_n9_boot(void);
    wubu_n9_boot();

    /* Gap DA + L1: the boot FAT32 volume. L1: when a legacy virtio-blk
     * disk is present it backs the volume -- REAL persistence across
     * reboot (proven by tools/virtio_persist_gate.py). Absent virtio,
     * the AHCI sim disk fallback is EXACTLY the historical behaviour.
     * NOTE: the HBA is HEAP-allocated (a static one would add ~27KB to
     * the BSS and shift the image end past its 16-byte alignment --
     * the boot-time alignment assert's crash class). */
    {
        extern int ahci_hba_init(ahci_hba_t *);
        extern int ahci_enumerate_ports(ahci_hba_t *);
        extern int ahci_port_init(ahci_hba_t *, int);
        extern int ahci_sim_disk_create(ahci_hba_t *, int, int);
        extern int fat32_boot_attach(const fat32_blk_ops *);
        extern void *mem_alloc(size_t);
        extern void mem_free(void *);
        static int bvol_ok = 0;
        static fat32_blk_ops bops = {
            .read = NULL, .write = NULL, .ctx = NULL, .n_sectors = 0,
        };
        int d5 = -1;

        /* L1: probe the real persistent disk first. */
        wubu_vpci_modern_debug_probe();   /* read-only; binds no device */
        wubu_virtio_blk_t *vb = wubu_virtio_blk_probe();
        if (vb) {
            bops.ctx = vb;
            bops.read = wubu_virtio_blk_fat32_read;
            bops.write = wubu_virtio_blk_fat32_write;
            bops.n_sectors = wubu_virtio_blk_capacity(vb);
            d5 = fat32_boot_attach(&bops);
            if (d5 == 0) {
                bvol_ok = 1;
                wubu_virtio_persist_selftest(vb);
            }
            klog_printf("WuBuOS: boot FAT32 volume %s on virtio-blk "
                        "(sectors=%u a=%d)\n",
                        bvol_ok ? "mounted" : "unavailable",
                        (unsigned)bops.n_sectors, d5);
        } else {
            ahci_hba_t *bhba = (ahci_hba_t *)mem_alloc(sizeof(ahci_hba_t));
            int d1 = -1, d2 = -1, d3 = -1, d4 = -1;
            if (bhba) {
                /* the heap memory is not zeroed: the AHCI init expects a
                 * clean hba (the port states are checked as EMPTY) */
                memset(bhba, 0, sizeof(*bhba));
                d1 = ahci_hba_init(bhba);
            }
            if (d1 == 0) d2 = ahci_enumerate_ports(bhba);
            if (d2 > 0) d3 = ahci_port_init(bhba, 0);
            if (d3 == 0) d4 = ahci_sim_disk_create(bhba, 0, 8);
            if (d4 == 0) {
                bops.ctx = bhba;
                bops.read = wubu_bootvol_read;
                bops.write = wubu_bootvol_write;
                bops.n_sectors = 8 * 1024 * 1024 / 512;
                d5 = fat32_boot_attach(&bops);
                if (d5 == 0) bvol_ok = 1;
            }
            klog_printf("WuBuOS: boot FAT32 volume %s (hba=%d en=%d p=%d d=%d a=%d)\n",
                        bvol_ok ? "mounted" : "unavailable",
                        d1, d2, d3, d4, d5);
        }
    }

    /* Wave 3: the smallest ring-0 AGI execution seam. */
    {
        extern int wubu_metal_model_global_init(void);
        (void)wubu_metal_model_global_init();
    }

    /* Wave 3: KV cache is a namespace in ring 0. A small /kv/world
     * region is mounted over the static tensor; console `kv` commands
     * persist a compact state file on the boot volume. */
    {
        /* The tensor is backed by the vmm's 2 MB slab arena: one physically
         * contiguous, 2 MB-aligned, PS=1-mapped span (DMA/GPU visible) rather
         * than heap pages. kvfs zeroes and probes whatever the provider hands
         * back and falls back to the heap if the arena refuses. */
        wubu_kvfs_set_slab_provider(kv_slab_acquire, kv_slab_release);
        if (wubu_kvfs_kernel_init(256u, 4096u) == 0 && g_wubu_kvfs) {
            (void)wubu_kvfs_mount(g_wubu_kvfs, "/kv/world", 0u, 256u);
        }
    }

    /* Gap F10: pick up any crash record left by a previous boot. This
     * must run AFTER the FAT32 boot volume is attached; the record is a
     * file on that volume now, not a stale AHCI sim-disk sector. */
    extern int wubu_crash_pickup(void);
    wubu_crash_pickup();

    /* L5: bare-metal network. When a legacy virtio-net function is
     * present, bring up the NIC + the minimal stack and run the
     * end-to-end selftest (ARP for the slirp gateway, ICMP ping,
     * UDP round-trip against the gate's host echo server -- proven by
     * tools/virtio_net_gate.py). Absent device: probe returns NULL and
     * this whole section is a silent no-op (default boot unchanged). */
    {
        wubu_virtio_net_t *nic = wubu_virtio_net_probe();
        if (nic && wubu_netstack_init(nic) == 0)
            wubu_net_selftest();
    }

    /* Gap G6: crash recovery -- restore the continuity checkpoint if a
     * previous boot left one (AGI.CKP on the FAT32 volume). */
    {
        extern int wubu_agi_kernel_restore(wubu_agi_kernel_t *,
                                           const wubu_agi_ckp_t *);
        extern fat32_volume *fat32_boot_volume(void);
        extern int fat32_find(fat32_volume *, uint32_t, const char *,
                              fat32_file_info *);
        extern int fat32_open(fat32_volume *, uint32_t, const char *,
                              const char *, fat32_file *);
        extern size_t fat32_read(fat32_file *, void *, size_t);
        extern void fat32_close(fat32_file *);
        fat32_volume *vol = fat32_boot_volume();
        fat32_file_info fi;
        fat32_file f;
        wubu_agi_ckp_t ck;
        if (fat32_find(vol, 0, "AGI.CKP", &fi) == 0 &&
            fat32_open(vol, 0, "AGI.CKP", "r", &f) == 0 &&
            fat32_read(&f, &ck, sizeof(ck)) == sizeof(ck)) {
            fat32_close(&f);
            if (wubu_agi_kernel_restore(agi, &ck) == 0)
                klog_printf("WuBuOS: AGI checkpoint restored (promoted=%d)\n",
                            wubu_agi_kernel_promoted_total(agi));
        }
    }

    /* Boot wall clock (gap A17): the RTC is read once at boot; the
     * 'date' console command reads it live. */
    {
        extern int wubu_rtc_read(void *);
        struct { uint8_t s, m, h, d, mo; uint16_t y; } bt;
        if (wubu_rtc_read(&bt) == 0)
            klog_printf("WuBuOS: boot clock %u-%u-%u %u:%u:%u\n",
                        (unsigned)bt.y, (unsigned)bt.mo, (unsigned)bt.d,
                        (unsigned)bt.h, (unsigned)bt.m, (unsigned)bt.s);
    }

    /* ACPI (gap A18): read the real firmware tables -- RSDP -> XSDT ->
     * FADT -- instead of assuming the memory map. */
    {
        extern int wubu_acpi_init(void *);
        struct {
            uint64_t dsdt_addr, x_facs_addr;
            uint8_t  sci_irq, acpi_enable, acpi_disable, pm_tmr_len,
                     revision, minor;
            int      found;
        } ac;
        if (wubu_acpi_init(&ac) == 0 && ac.found) {
            klog_printf("WuBuOS: ACPI FADT rev=%u minor=%u sci=%u pmtmr=%u dsdt=%x\n",
                        (unsigned)ac.revision, (unsigned)ac.minor,
                        (unsigned)ac.sci_irq, (unsigned)ac.pm_tmr_len,
                        (unsigned)ac.dsdt_addr);
        } else {
            klog_printf("WuBuOS: ACPI tables not found\n");
        }
    }

    /* I3: SMBIOS/DMI -- the firmware's machine description (BIOS +
     * system strings). */
    {
        extern int wubu_smbios_probe(void *);
        struct {
            uint8_t  bios_major, bios_minor;
            uint16_t bios_vendor_len, system_manufacturer_len,
                     system_product_len, system_version_len,
                     system_serial_len;
            uint32_t tables;
            int      found;
        } sm;
        if (wubu_smbios_probe(&sm) == 0 && sm.found) {
            klog_printf("WuBuOS: SMBIOS %u tables (bios %u.%u mfr=%u prod=%u serial=%u)\n",
                        (unsigned)sm.tables,
                        (unsigned)sm.bios_major, (unsigned)sm.bios_minor,
                        (unsigned)sm.system_manufacturer_len,
                        (unsigned)sm.system_product_len,
                        (unsigned)sm.system_serial_len);
        } else {
            klog_printf("WuBuOS: no SMBIOS tables\n");
        }
    }

    /* I2: SMP -- the AP bring-up is a console command (the `smp`
     * command runs the INIT-SIPI-SIPI sequence + reports the alive APs;
     * the boot keeps the APIC untouched to stay QEMU-single-CPU-safe). */

    /* E5: the IOMMU/VT-d plane -- the DMAR discovery + capability read
     * live behind the `iommu` console command (the MMIO capability
     * reads are machine-specific and the boot stays quiet on them). */

    /* A19: the HPET -- the high-precision time source (its MMIO base
     * comes from the ACPI HPET table; the counter is enabled + read). */
    {
        extern uint64_t wubu_hpet_probe(uint64_t *);
        extern void     wubu_hpet_enable(uint64_t);
        extern uint64_t wubu_hpet_ns(uint64_t, uint64_t);
        uint64_t hpet_fs = 0;
        uint64_t hpet = wubu_hpet_probe(&hpet_fs);
        if (hpet) {
            wubu_hpet_enable(hpet);
            klog_printf("WuBuOS: HPET @ %x period=%u fs cnt=%u ns\n",
                        (unsigned)hpet, (unsigned)hpet_fs,
                        (unsigned)wubu_hpet_ns(hpet, hpet_fs));
        } else {
            klog_printf("WuBuOS: no HPET (PIT/LAPIC remain)\n");
        }
    }

    /* 9b. Wire the INDEPENDENT verifier (DA-3): this ACTIVATES the
     *     self-improve loop -- without a verifier the cycle refuses to
     *     promote (dormant by design). The verifier is a fixed,
     *     kernel-resident scorer (well-formedness + emitter trust +
     *     semantic budget); the test-suite-as-verifier doctrine grows it. */
    extern void wubu_verifier_install(void);
    wubu_verifier_install();
    klog_printf("WuBuOS: independent verifier installed (promote loop live)\n");

    /* 9c. Gap G5: the metal's long-term memory -- a C11 hive fed by the
     * AGI's memory hook (every promoted span is retained). Rate-limited
     * to the same cadence as the console echo (the flood would burn the
     * heap); the hive is the seed of the persisted store. */
    extern void metal_lm_setup(void *);
    metal_lm_setup(agi);

    /* 10. Enter the cooperative supervisor run loop (spawns agent task,
     *     yields to the PIT-ticked scheduler). Never returns. */
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'3', %%al\n outb %%al, %%dx\n movb $'6', %%al\n outb %%al, %%dx" ::: "dx","al");
    wubu_agi_kernel_run(agi);  /* Never returns */

    /* Unreachable: clean isa-debug-exit so the VM halts instead of looping. */
    __asm__ __volatile__("movw $0x3F8, %%dx\n movb $'3', %%al\n outb %%al, %%dx\n movb $'7', %%al\n outb %%al, %%dx\n"
                         "movb $0, %%al\n movw $0xf4, %%dx\n outb %%al, %%dx" ::: "dx","al");

    /* Unreachable */
    for (;;) { CLI(); HLT(); }
}

/* Shell task entry point -- retained as the AGI operator's host surface.
 * On bare metal the supervisor (wubu_agi_kernel_run) is the live loop; this
 * remains available as a co-resident task if the operator spawns it. */
void wubu_shell_run(void *arg) {
    (void)arg;
    for (;;) {
        task_yield();
    }
}

/* GAAD initialization -- real work: decompose the active framebuffer into
 * golden-ratio regions so the WM/agent viewport is φ-structured from boot. */
void wubu_gaad_init(void) {
    int w = 1920, h = 1080;
    if (g_limine_ok && limine_framebuffer_request.response) {
        struct limine_framebuffer *fb = limine_framebuffer_request.response;
        w = (int)fb->width;
        h = (int)fb->height;
    }
    static WubuGaadDecomp g_gaad_boot;   /* persists for WM snapping */
    wubu_gaad_decompose(w, h, WUBU_GAAD_MAX_DEPTH, &g_gaad_boot);
    if (klog_printf)
        klog_printf("WuBuOS: GAAD viewport decomposed (%dx%d, %d regions)\n",
                    w, h, g_gaad_boot.n_regions);
}

/* ==================================================================
 * Panic Handler
 */
void kernel_panic(const char *msg) {
    (void)msg;
    CLI();
    /* Would draw msg to framebuffer */
    for (;;) { HLT(); }
}