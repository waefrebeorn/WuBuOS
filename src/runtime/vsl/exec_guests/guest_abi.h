/* guest_abi.h -- x86-64 syscall numbers + mmap/prot flag values for the
 * freestanding exec guests, in ONE place (2026-12-06).
 *
 * Each guest is a single self-contained .c by build design (mk/tests.mk
 * compiles them -nostdlib -ffreestanding with no include paths beyond their
 * own directory), so the numbers used to be re-typed per guest -- 13 names
 * across 10 files, SYS_WRITE/SYS_EXIT even disagreeing in suffix. This header
 * sits beside them; quote-include finds it without build flags. */
#ifndef GUEST_ABI_H
#define GUEST_ABI_H

#define SYS_READ       0
#define SYS_WRITE      1
#define SYS_OPEN       2
#define SYS_CLOSE      3
#define SYS_MMAP       9
#define SYS_MUNMAP     11
#define SYS_BRK        12
#define SYS_EXIT       60
#define SYS_ARCH_PRCTL 158

#define MAP_PRIVATE_F  0x02u
#define MAP_FIXED_F    0x10u
#define MAP_ANON_F     0x20u

#define PROT_RW        0x03u

#endif
