/* wubu_drm_probe.c -- see wubu_drm_probe.h. */
#include "../egojar.h"
#include "wubu_drm_probe.h"

#ifdef WUBU_HOSTED
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static int wubu_drm_card(void)
{
    static int card = -1;
    if (card < 0) {
        const char *e = getenv("WUBU_DRM_CARD");
        card = e ? atoi(e) : 0;
        if (card < 0) card = 0;
    }
    return card;
}

int wubu_drm_sysfs_ok(const char *suffix)
{
    char p[160];
    snprintf(p, sizeof p, "/sys/class/drm/card%d%s", wubu_drm_card(), suffix ? suffix : "");
    return access(p, R_OK) == 0;
}

int wubu_dri_ok(void)
{
    char p[64];
    snprintf(p, sizeof p, "/dev/dri/card%d", wubu_drm_card());
    return access(p, R_OK) == 0;
}

void wubu_dri_path(char *buf, size_t n)
{
    if (buf && n) snprintf(buf, n, "/dev/dri/card%d", wubu_drm_card());
}
#else
int wubu_drm_sysfs_ok(const char *suffix) { (void) suffix; return 0; }
int wubu_dri_ok(void) { return 0; }
void wubu_dri_path(char *buf, size_t n) { if (buf && n) buf[0] = 0; }
#endif
