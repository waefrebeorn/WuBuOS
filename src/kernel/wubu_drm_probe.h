/* wubu_drm_probe.h -- the one owner of the hosted DRM sysfs/device paths.
 *
 * 47 kernel probe drivers each used to spell "/sys/class/drm/card0/device/..."
 * (89 access() sites) and "/dev/dri/card0" themselves -- the card index and
 * the sysfs layout stated dozens of times, free to drift apart. The probe
 * helpers below state them once; the card index is overridable (WUBU_DRM_CARD)
 * for multi-GPU hosts. Hosted-only facilities: bare-metal builds return 0. */
#ifndef WUBU_DRM_PROBE_H
#define WUBU_DRM_PROBE_H

#include <stddef.h>

/* True when /sys/class/drm/card<N><suffix> is readable. Suffix is "" (the card
 * root), "/status", "/device/uevent", "-Writeback-1" (connector), etc. */
int wubu_drm_sysfs_ok(const char *suffix);

/* True when /dev/dri/card<N> exists. */
int wubu_dri_ok(void);

/* Write "/dev/dri/card<N>" into buf (truncated safely). */
void wubu_dri_path(char *buf, size_t n);

#endif
