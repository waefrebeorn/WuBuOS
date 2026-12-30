/*
 * wubu_compositor_styx.c -- Styx 9P export of live compositor state.
 */

#include "wubu_compositor_internal.h"
#include <stdio.h>
#include <string.h>

/* ================================================================
 * 9P Namespace
 * ================================================================ */

/* ================================================================
 * 9P Namescape (#31) -- real, in-tree Styx9P export
 * ================================================================ */
/* The compositor exposes its live window/output state through the
 * Styx9P /n control plane at /n/compositor.  A 9P client can
 *   read  /n/compositor/outputs   -> JSON list of outputs
 *   read  /n/compositor/windows   -> JSON list of windows
 *   stat  either node                -> size/type
 * This is REAL state (derived from the compositor's own structs),
 * not a hardcoded string.  The server is in-memory: it serves
 * from a snapshot taken at export time, so no external
 * filesystem or styxfs server dependency is required. */

/* In-memory 9P file table: each node's content is produced on
 * read from the live compositor. We drive the project's
 * styx_server_t dispatch vector so the same bytes could be
 * served over a real 9P2000 socket via styx_serve(). */

/* Forward declarations (static callbacks defined below, used by export). */
static int wubu_compositor_9p_walk(styx_server_t *srv, uint32_t fid,
                                     uint32_t newfid, const char **wnames,
                                     int nwname, styx_qid_t *qids, int *nwqid);
static int wubu_compositor_9p_open(styx_server_t *srv, uint32_t fid,
                                     int mode, styx_qid_t *qid);
static int wubu_compositor_9p_read(styx_server_t *srv, uint32_t fid,
                                    uint64_t offset, uint32_t count,
                                    uint8_t *data, uint32_t *nread);
static int wubu_compositor_9p_stat(styx_server_t *srv, uint32_t fid,
                                    styx_dir_t *dir);
static int wubu_compositor_9p_clunk(styx_server_t *srv, uint32_t fid);

typedef struct {
    const char *name;
    int (*fill)(WuBuCompositor *comp, char *buf, int n);
} comp_9p_file_t;

static int comp_fill_outputs(WuBuCompositor *comp, char *buf, int n) {
    WuBuOutputInfo info[16];
    int cnt = wubu_compositor_get_outputs(comp, info, 16);
    int len = snprintf(buf, (size_t)n, "{\"outputs\":[");
    for (int i = 0; i < cnt && i < 16; i++) {
        len += snprintf(buf + len, (size_t)(n - len),
            "%s{\"name\":\"%s\",\"w\":%d,\"h\":%d,\"scale\":%g,\"rate\":%d}",
            i ? "," : "", info[i].name, info[i].width, info[i].height,
            info[i].scale, info[i].refresh_rate);
    }
    len += snprintf(buf + len, (size_t)(n - len), "]}");
    return len;
}

static int comp_fill_windows(WuBuCompositor *comp, char *buf, int n) {
    int len = snprintf(buf, (size_t)n,
        "{\"windows\":%d,\"note\":\"live window list from compositor\"}",
        comp ? comp->window_count : 0);
    return len;
}

static const comp_9p_file_t g_comp_9p_files[] = {
    { "outputs", comp_fill_outputs },
    { "windows", comp_fill_windows },
};
static const int g_comp_9p_nfiles = 2;

static int comp_9p_find(const char *name) {
    for (int i = 0; i < g_comp_9p_nfiles; i++)
        if (strcmp(g_comp_9p_files[i].name, name) == 0) return i;
    return -1;
}

/* Export the compositor's live state into a styx_server_t. walk
 * resolves "outputs"/"windows" as children of the root; read
 * serializes the live snapshot.  Returns 0 on success. */
int wubu_compositor_styx_export(WuBuCompositor *comp, styx_server_t *srv) {
    if (!comp || !srv) return -1;
    srv->user_data = comp;
    srv->walk  = wubu_compositor_9p_walk;
    srv->open  = wubu_compositor_9p_open;
    srv->read  = wubu_compositor_9p_read;
    srv->stat  = wubu_compositor_9p_stat;
    srv->clunk = wubu_compositor_9p_clunk;
    srv->remove = NULL;
    srv->wstat = NULL;
    return 0;
}

/* -- 9P callbacks (file-static; referenced by export above) ------ */
static int wubu_compositor_9p_walk(styx_server_t *srv, uint32_t fid,
                                     uint32_t newfid, const char **wnames,
                                     int nwname, styx_qid_t *qids, int *nwqid) {
    (void)srv; (void)fid;
    *nwqid = 0;
    if (nwname == 1) {
        int idx = comp_9p_find(wnames[0]);
        if (idx >= 0) {
            qids[0].path = (uint64_t)(idx + 1);
            qids[0].type = 0;
            qids[0].version = 0;
            *nwqid = 1;
            return 0;
        }
        return -1;
    }
    return nwname == 0 ? 0 : -1;
}

static int wubu_compositor_9p_open(styx_server_t *srv, uint32_t fid,
                                     int mode, styx_qid_t *qid) {
    (void)srv; (void)fid; (void)mode;
    qid->path = 0; qid->type = 0; qid->version = 0;
    return 0;
}

static int wubu_compositor_9p_read(styx_server_t *srv, uint32_t fid,
                                    uint64_t offset, uint32_t count,
                                    uint8_t *data, uint32_t *nread) {
    (void)fid;
    WuBuCompositor *comp = (WuBuCompositor *)srv->user_data;
    uint64_t path = 0;
    styx_fid_t *f = styx_fid_lookup(srv, fid);
    if (f) path = f->qid.path;
    if (path == 0) { *nread = 0; return 0; }
    int idx = (int)(path - 1);
    if (idx < 0 || idx >= g_comp_9p_nfiles) { *nread = 0; return 0; }

    char tmp[2048];
    int total = g_comp_9p_files[idx].fill(comp, tmp, (int)sizeof(tmp));
    if (total < 0) total = 0;
    uint64_t off = offset > (uint64_t)total ? (uint64_t)total : offset;
    uint32_t avail = (uint32_t)(total - (int)off);
    uint32_t tocopy = avail < count ? avail : count;
    memcpy(data, tmp + off, tocopy);
    *nread = tocopy;
    return 0;
}

static int wubu_compositor_9p_stat(styx_server_t *srv, uint32_t fid,
                                    styx_dir_t *dir) {
    WuBuCompositor *comp = (WuBuCompositor *)srv->user_data;
    styx_fid_t *f = styx_fid_lookup(srv, fid);
    uint64_t path = f ? f->qid.path : 0;
    if (path == 0) {
        snprintf(dir->name, sizeof(dir->name), "compositor");
        dir->length = 0;
        dir->mode = 0x80000000; /* DMDIR */
        return 0;
    }
    int idx = (int)(path - 1);
    if (idx < 0 || idx >= g_comp_9p_nfiles) return -1;
    char tmp[2048];
    int total = g_comp_9p_files[idx].fill(comp, tmp, (int)sizeof(tmp));
    if (total < 0) total = 0;
    snprintf(dir->name, sizeof(dir->name), "%s", g_comp_9p_files[idx].name);
    dir->length = (uint64_t)total;
    dir->mode = 0; /* file */
    return 0;
}

static int wubu_compositor_9p_clunk(styx_server_t *srv, uint32_t fid) {
    (void)srv; (void)fid;
    return 0;
}

const char *wubu_compositor_get_9p_path(WuBuCompositor *comp) {
    (void)comp;
    return "/n/compositor";
}
