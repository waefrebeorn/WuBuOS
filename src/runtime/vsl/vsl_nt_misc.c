/*
 * vsl_nt_misc.c -- WuBuOS NT transliteration: miscellaneous syscalls (blitz).
 * Implements remaining ReactOS NT syscalls as real Linux/VSL work.
 * C11, opaque structs, minimal includes -- shares vsl_nt_internal.h surface.
 * Ordinals from reactos-study/reactos/ntoskrnl/sysfuncs.lst (line = 1-based).
 */
#include "../../egojar.h"
#include <linux/futex.h>
#include <pthread.h>   /* used in this TU, so declared here */
#include <signal.h>   /* SIGUSR1 handler for APC delivery */
#include <sys/xattr.h>   /* setxattr/getxattr/listxattr for NtSetEaFile storage */
#include <sys/inotify.h> /* NtNotifyChangeDirectoryFile backing */
#include <poll.h>        /* zero-timeout drain poll for notification batches */
#include "../../egojar_net.h"
#include "vsl_nt_internal.h"
#include "wubu_ntsync.h"

extern int wubu_fs_rm_rf(const char *path);

static void nt_boot_dir(char *buf, size_t sz) {
    snprintf(buf, sz, "/tmp/wubu_nt_boot_%d", (int)getpid()); mkdir(buf, 0755);
}
static void nt_driver_dir(char *buf, size_t sz) {
    snprintf(buf, sz, "/tmp/wubu_nt_driver_%d", (int)getpid()); mkdir(buf, 0755);
}

/* 10: NtAddBootEntry (2) */
int64_t vsl_nt_add_boot_entry(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f;
    char dir[256]; nt_boot_dir(dir,sizeof(dir));
    uint32_t id=1; char p[512];
    for(;;){snprintf(p,sizeof(p),"%s/%u",dir,id); if(access(p,F_OK)!=0) break; id++;}
    int fd=open(p,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd<0) return vsl_errno_to_nt_status(errno);
    if(b) write(fd,(const void*)(uintptr_t)b,64); close(fd);
    if(a) *(uint32_t*)a=id; return NT_STATUS_SUCCESS;
}
/* 11: NtAddDriverEntry (2) */
int64_t vsl_nt_add_driver_entry(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f;
    char dir[256]; nt_driver_dir(dir,sizeof(dir));
    uint32_t id=1; char p[512];
    for(;;){snprintf(p,sizeof(p),"%s/%u",dir,id); if(access(p,F_OK)!=0) break; id++;}
    int fd=open(p,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd<0) return vsl_errno_to_nt_status(errno);
    if(b) write(fd,(const void*)(uintptr_t)b,64); close(fd);
    if(a) *(uint32_t*)a=id; return NT_STATUS_SUCCESS;
}
/* 64: NtDeleteBootEntry (1) */
int64_t vsl_nt_delete_boot_entry(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    char dir[256]; nt_boot_dir(dir,sizeof(dir));
    char p[512]; snprintf(p,sizeof(p),"%s/%u",dir,(uint32_t)a);
    if(unlink(p)!=0) return vsl_errno_to_nt_status(errno);
    return NT_STATUS_SUCCESS;
}
/* 65: NtDeleteDriverEntry (1) */
int64_t vsl_nt_delete_driver_entry(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    char dir[256]; nt_driver_dir(dir,sizeof(dir));
    char p[512]; snprintf(p,sizeof(p),"%s/%u",dir,(uint32_t)a);
    if(unlink(p)!=0) return vsl_errno_to_nt_status(errno);
    return NT_STATUS_SUCCESS;
}
/* 115: NtModifyBootEntry (1) */
int64_t vsl_nt_modify_boot_entry(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    if(!a) return NT_STATUS_INVALID_PARAMETER;
    const uint8_t *en=(const uint8_t*)(uintptr_t)a; uint32_t id=*(const uint32_t*)en;
    char dir[256]; nt_boot_dir(dir,sizeof(dir)); char p[512]; snprintf(p,sizeof(p),"%s/%u",dir,id);
    int fd=open(p,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd<0) return vsl_errno_to_nt_status(errno);
    write(fd,en+4,60); close(fd); return NT_STATUS_SUCCESS;
}
/* 116: NtModifyDriverEntry (1) */
int64_t vsl_nt_modify_driver_entry(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    if(!a) return NT_STATUS_INVALID_PARAMETER;
    const uint8_t *en=(const uint8_t*)(uintptr_t)a; uint32_t id=*(const uint32_t*)en;
    char dir[256]; nt_driver_dir(dir,sizeof(dir)); char p[512]; snprintf(p,sizeof(p),"%s/%u",dir,id);
    int fd=open(p,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd<0) return vsl_errno_to_nt_status(errno);
    write(fd,en+4,60); close(fd); return NT_STATUS_SUCCESS;
}
/* 74: NtEnumerateBootEntries (2) */
int64_t vsl_nt_enumerate_boot_entries(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f;
    char dir[256]; nt_boot_dir(dir,sizeof(dir)); DIR *dp=opendir(dir);
    if(!dp) return vsl_errno_to_nt_status(errno);
    uint32_t *out=(uint32_t*)(uintptr_t)a; size_t mx=b/4,cnt=0; struct dirent *de;
    while((de=readdir(dp))!=NULL){ if(de->d_name[0]=='.') continue; if(out&&cnt<mx) out[cnt]=atoi(de->d_name); cnt++; }
    closedir(dp); return (int64_t)(cnt*4);
}
/* 75: NtEnumerateDriverEntries (2) */
int64_t vsl_nt_enumerate_driver_entries(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f;
    char dir[256]; nt_driver_dir(dir,sizeof(dir)); DIR *dp=opendir(dir);
    if(!dp) return vsl_errno_to_nt_status(errno);
    uint32_t *out=(uint32_t*)(uintptr_t)a; size_t mx=b/4,cnt=0; struct dirent *de;
    while((de=readdir(dp))!=NULL){ if(de->d_name[0]=='.') continue; if(out&&cnt<mx) out[cnt]=atoi(de->d_name); cnt++; }
    closedir(dp); return (int64_t)(cnt*4);
}
static int nt_read_order_file(const char *dir, uint32_t *out, size_t mx, size_t *cnt);
static int nt_write_order_file(const char *dir, const uint32_t *ids, size_t cnt);

/* 147: NtQueryBootEntryOrder (2) */
int64_t vsl_nt_query_boot_entry_order(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f;
    char dir[256]; nt_boot_dir(dir,sizeof(dir));
    {
        size_t cnt = 0;
        if (nt_read_order_file(dir, (uint32_t*)(uintptr_t)a, b, &cnt) == 0)
            return (int64_t)cnt;
    }
    DIR *dp=opendir(dir);
    if(!dp) return vsl_errno_to_nt_status(errno);
    uint32_t *out=(uint32_t*)(uintptr_t)a; size_t mx=b,cnt=0; struct dirent *de;
    while((de=readdir(dp))!=NULL&&cnt<mx){ if(de->d_name[0]=='.') continue; if(out) out[cnt]=atoi(de->d_name); cnt++; }
    closedir(dp); return (int64_t)cnt;
}
/* 148: NtQueryBootOptions (2): read back what NtSetBootOptions
 * persisted to <bootdir>/options; canned defaults only when unset
 * (was: always canned, ignoring every Set). */
int64_t vsl_nt_query_boot_options(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    if(!a) return NT_STATUS_INVALID_PARAMETER;
    uint32_t *o=(uint32_t*)(uintptr_t)a;
    o[0]=1; o[1]=30; o[2]=0;  /* defaults: version 1, timeout 30s, flags 0 */
    char dir[256]; nt_boot_dir(dir,sizeof(dir)); char p[512];
    snprintf(p,sizeof(p),"%s/options",dir);
    int fd=open(p,O_RDONLY);
    if(fd>=0){
        uint32_t v[3] = {0,0,0};
        ssize_t n = read(fd, v, sizeof(v));
        close(fd);
        if(n == (ssize_t)sizeof(v)) { o[0]=v[0]; o[1]=v[1]; o[2]=v[2]; }
    }
    return NT_STATUS_SUCCESS;
}
/* 220: NtSetBootEntryOrder (2): a=ids*, b=count -- persist (was fake SUCCESS) */
int64_t vsl_nt_set_boot_entry_order(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f;
    if (!a && b) return NT_STATUS_INVALID_PARAMETER;
    char dir[256]; nt_boot_dir(dir,sizeof(dir));
    return nt_write_order_file(dir, (const uint32_t*)(uintptr_t)a, (size_t)b) == 0
         ? NT_STATUS_SUCCESS : NT_STATUS_UNSUCCESSFUL;
}
/* 221: NtSetBootOptions (2) */
int64_t vsl_nt_set_boot_options(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    if(!a) return NT_STATUS_INVALID_PARAMETER;
    char dir[256]; nt_boot_dir(dir,sizeof(dir)); char p[512]; snprintf(p,sizeof(p),"%s/options",dir);
    int fd=open(p,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd<0) return vsl_errno_to_nt_status(errno);
    write(fd,(const void*)(uintptr_t)a,12); close(fd); return NT_STATUS_SUCCESS;
}
/* Shared order-file persistence for boot/driver entry order:
 * <dir>/entry_order holds the raw uint32 id array Set wrote.
 * Queries prefer it over the directory scan. */
static int nt_read_order_file(const char *dir, uint32_t *out, size_t mx, size_t *cnt) {
    char p[512];
    snprintf(p, sizeof(p), "%s/entry_order", dir);
    int fd = open(p, O_RDONLY);
    if (fd < 0) return -1;
    size_t n = 0;
    uint32_t v;
    while (n < mx && read(fd, &v, sizeof(v)) == (ssize_t)sizeof(v)) {
        if (out) out[n] = v;
        n++;
    }
    close(fd);
    *cnt = n;
    return 0;
}
static int nt_write_order_file(const char *dir, const uint32_t *ids, size_t cnt) {
    char p[512];
    snprintf(p, sizeof(p), "%s/entry_order", dir);
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return -1;
    size_t off = 0;
    while (off < cnt) {
        ssize_t w = write(fd, ids + off, (cnt - off) * sizeof(uint32_t));
        if (w < 0) { if (errno == EINTR) continue; close(fd); return -1; }
        off += (size_t)w / sizeof(uint32_t);
    }
    close(fd);
    return 0;
}

/* 154: NtQueryDriverEntryOrder (2) */
int64_t vsl_nt_query_driver_entry_order(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f;
    char dir[256]; nt_driver_dir(dir,sizeof(dir));
    {
        size_t cnt = 0;
        if (nt_read_order_file(dir, (uint32_t*)(uintptr_t)a, b, &cnt) == 0)
            return (int64_t)cnt;
    }
    DIR *dp=opendir(dir);
    if(!dp) return vsl_errno_to_nt_status(errno);
    uint32_t *out=(uint32_t*)(uintptr_t)a; size_t mx=b,cnt=0; struct dirent *de;
    while((de=readdir(dp))!=NULL&&cnt<mx){ if(de->d_name[0]=='.') continue; if(out) out[cnt]=atoi(de->d_name); cnt++; }
    closedir(dp); return (int64_t)cnt;
}
/* 227: NtSetDriverEntryOrder (2): a=ids*, b=count -- persist (was fake SUCCESS) */
int64_t vsl_nt_set_driver_entry_order(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f;
    if (!a && b) return NT_STATUS_INVALID_PARAMETER;
    char dir[256]; nt_driver_dir(dir,sizeof(dir));
    return nt_write_order_file(dir, (const uint32_t*)(uintptr_t)a, (size_t)b) == 0
         ? NT_STATUS_SUCCESS : NT_STATUS_UNSUCCESSFUL;
}
/* 102: NtLoadDriver (1) */
int64_t vsl_nt_load_driver(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    if(!a) return NT_STATUS_INVALID_PARAMETER;
    char kp[512]; snprintf(kp,sizeof(kp),"%s/loaded_drivers",g_nt_reg_root); mkdir(kp,0755);
    const char *dr=(const char*)(uintptr_t)a; const char *bn=strrchr(dr,'\\');
    if(!bn) bn=strrchr(dr,'/'); if(bn) bn++; else bn=dr;
    char full[640]; snprintf(full,sizeof(full),"%s/%s",kp,bn);
    int fd=open(full,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd<0) return vsl_errno_to_nt_status(errno);
    write(fd,dr,strlen(dr)); close(fd); return NT_STATUS_SUCCESS;
}
/* 272: NtUnloadDriver (1) */
int64_t vsl_nt_unload_driver(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    if(!a) return NT_STATUS_INVALID_PARAMETER;
    const char *dr=(const char*)(uintptr_t)a; const char *bn=strrchr(dr,'\\');
    if(!bn) bn=strrchr(dr,'/'); if(bn) bn++; else bn=dr;
    char full[640]; snprintf(full,sizeof(full),"%s/loaded_drivers/%s",g_nt_reg_root,bn);
    if(unlink(full)!=0) return vsl_errno_to_nt_status(errno);
    return NT_STATUS_SUCCESS;
}
/* 104: NtLoadKey2 (2) */
int64_t vsl_nt_load_key2(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f;
    char dst[640]; snprintf(dst,sizeof(dst),"%s/hive_%s",g_nt_reg_root,(const char*)(uintptr_t)a); mkdir(dst,0755);
    int sfd=open((const char*)(uintptr_t)b,O_RDONLY);
    if(sfd<0) return vsl_errno_to_nt_status(errno);
    char hf[768]; snprintf(hf,sizeof(hf),"%s/__hive__",dst);
    int dfd=open(hf,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(dfd<0){close(sfd); return vsl_errno_to_nt_status(errno);}
    char buf[4096]; ssize_t n;
    while((n=read(sfd,buf,sizeof(buf)))>0) write(dfd,buf,n);
    close(sfd); close(dfd); return NT_STATUS_SUCCESS;
}
/* 105: NtLoadKeyEx (2) */
int64_t vsl_nt_load_key_ex(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f; return vsl_nt_load_key2(a,b,0,0,0,0);
}
/* 274: NtUnloadKey2 (2) */
int64_t vsl_nt_unload_key2(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    char dst[640]; snprintf(dst,sizeof(dst),"%s/hive_%s",g_nt_reg_root,(const char*)(uintptr_t)a);
    if(wubu_fs_rm_rf(dst)!=0) return NT_STATUS_UNSUCCESSFUL;
    return NT_STATUS_SUCCESS;
}
/* 275: NtUnloadKeyEx (2) */
int64_t vsl_nt_unload_key_ex(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f; return vsl_nt_unload_key2(a,b,0,0,0,0);
}
/* 217: NtSaveKeyEx (3) */
int64_t vsl_nt_save_key_ex(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f;
    uint64_t data=0;
    if(vsl_nt_handle_to_data(g_nt_ctx,(uint32_t)a,&data)!=0) return NT_STATUS_INVALID_HANDLE;
    int fd=open((const char*)(uintptr_t)b,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd<0) return vsl_errno_to_nt_status(errno);
    DIR *dp=opendir((const char*)(uintptr_t)data);
    if(dp){struct dirent *de; while((de=readdir(dp))!=NULL){ if(de->d_name[0]=='.')continue; dprintf(fd,"%s\n",de->d_name);} closedir(dp);}
    close(fd); return NT_STATUS_SUCCESS;
}
/* 218: NtSaveMergedKeys (3) */
int64_t vsl_nt_save_merged_keys(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)d;(void)e;(void)f;
    int fd=open((const char*)(uintptr_t)c,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd<0) return vsl_errno_to_nt_status(errno);
    uint64_t d1=0,d2=0;
    if(vsl_nt_handle_to_data(g_nt_ctx,(uint32_t)a,&d1)==0){
        DIR *dp=opendir((const char*)(uintptr_t)d1); if(dp){struct dirent *de; while((de=readdir(dp))!=NULL){if(de->d_name[0]=='.')continue; dprintf(fd,"%s\n",de->d_name);} closedir(dp);}}
    if(vsl_nt_handle_to_data(g_nt_ctx,(uint32_t)b,&d2)==0){
        DIR *dp=opendir((const char*)(uintptr_t)d2); if(dp){struct dirent *de; while((de=readdir(dp))!=NULL){if(de->d_name[0]=='.')continue; dprintf(fd,"%s\n",de->d_name);} closedir(dp);}}
    close(fd); return NT_STATUS_SUCCESS;
}
/* 201: NtRenameKey (3) */
int64_t vsl_nt_rename_key(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f;
    uint64_t data=0;
    if(vsl_nt_handle_to_data(g_nt_ctx,(uint32_t)a,&data)!=0) return NT_STATUS_INVALID_HANDLE;
    const char *op=(const char*)(uintptr_t)data; const char *nn=(const char*)(uintptr_t)b;
    char np[640]; const char *sl=strrchr(op,'/');
    if(sl){size_t p=sl-op+1; memcpy(np,op,p); strncpy(np+p,nn,sizeof(np)-p-1); np[sizeof(np)-1]=0;}
    else{strncpy(np,nn,sizeof(np)-1); np[sizeof(np)-1]=0;}
    if(rename(op,np)!=0) return vsl_errno_to_nt_status(errno);
    for(int i=0;i<4096;i++) if(g_nt_ctx->handle_table[i].valid&&g_nt_ctx->handle_table[i].nt_handle==(uint32_t)a){
        free((void*)(uintptr_t)g_nt_ctx->handle_table[i].data); g_nt_ctx->handle_table[i].data=(uint64_t)(uintptr_t)strdup(np); break;}
    return NT_STATUS_SUCCESS;
}
/* 108: NtLockRegistryKey (1) */
int64_t vsl_nt_lock_registry_key(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    uint64_t data=0;
    if(vsl_nt_handle_to_data(g_nt_ctx,(uint32_t)a,&data)!=0) return NT_STATUS_INVALID_HANDLE;
    char lf[640]; snprintf(lf,sizeof(lf),"%s/.lock",(const char*)(uintptr_t)data);
    int fd=open(lf,O_WRONLY|O_CREAT,0644);
    if(fd<0) return vsl_errno_to_nt_status(errno);
    close(fd); return NT_STATUS_SUCCESS;
}
/* 107: NtLockProductActivationKeys (2) -- HONEST: no product-
 * activation subsystem in this bridge (was fake SUCCESS). */
int64_t vsl_nt_lock_product_activation_keys(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f; return NT_STATUS_NOT_IMPLEMENTED;
}
/* 33: NtCompressKey (1): mark the key compressed -- bridge keys are
 * directories, so persistence is a .compressed marker file inside
 * the key dir (observable state, was: validate-then-SUCCESS no-op). */
int64_t vsl_nt_compress_key(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    uint64_t data=0;
    if(vsl_nt_handle_to_data(g_nt_ctx,(uint32_t)a,&data)!=0 || !data) return NT_STATUS_INVALID_HANDLE;
    char p[640];
    snprintf(p,sizeof(p),"%s/.compressed",(const char*)(uintptr_t)data);
    int fd=open(p,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd<0) return vsl_errno_to_nt_status(errno);
    close(fd);
    return NT_STATUS_SUCCESS;
}
/* 110: NtMakePermanentObject (1) -- HONEST: handle permanence is
 * not modeled; validate the handle, then say so (was SUCCESS). */
int64_t vsl_nt_make_permanent_object(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    int vsl_fd;
    if(vsl_nt_handle_to_vsl_fd(g_nt_ctx,(uint32_t)a,&vsl_fd)!=0) return NT_STATUS_INVALID_HANDLE;
    return NT_STATUS_NOT_IMPLEMENTED;
}
/* 173: NtQueryOpenSubKeysEx (4) */
int64_t vsl_nt_query_open_sub_keys_ex(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)e;(void)f;
    uint64_t data=0;
    if(vsl_nt_handle_to_data(g_nt_ctx,(uint32_t)a,&data)!=0) return NT_STATUS_INVALID_HANDLE;
    DIR *dp=opendir((const char*)(uintptr_t)data); if(!dp) return vsl_errno_to_nt_status(errno);
    uint32_t cnt=0; struct dirent *de;
    while((de=readdir(dp))!=NULL){ if(de->d_name[0]=='.') continue;
        char sp[768]; snprintf(sp,sizeof(sp),"%s/%s",(const char*)(uintptr_t)data,de->d_name);
        struct stat st; if(stat(sp,&st)==0&&S_ISDIR(st.st_mode)) cnt++; }
    closedir(dp);
    if(b&&c>=4) *(uint32_t*)b=cnt; if(d) *(uint32_t*)d=4;
    return NT_STATUS_SUCCESS;
}
/* 36: NtCreateDebugObject (4) */
int64_t vsl_nt_create_debug_object(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    if(!a) return NT_STATUS_INVALID_PARAMETER;
    int efd=eventfd(0,EFD_NONBLOCK);
    if(efd<0) return vsl_errno_to_nt_status(errno);
    uint32_t h=vsl_nt_allocate_handle(g_nt_ctx,efd,0,NT_OBJECT_TYPE_DEBUG_OBJECT);
    if(h==0){close(efd); return NT_STATUS_UNSUCCESSFUL;}
    *(uint32_t*)a=h; return NT_STATUS_SUCCESS;
}
/* 60: NtDebugActiveProcess (2) */
int64_t vsl_nt_debug_active_process(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f;
    pid_t pid=vsl_nt_proc_pid((uint32_t)b);
    if(pid<0) return NT_STATUS_INVALID_HANDLE;
    if(ptrace(PTRACE_ATTACH,pid,NULL,NULL)!=0) return vsl_errno_to_nt_status(errno);
    int st; waitpid(pid,&st,0);
    for(int i=0;i<4096;i++) if(g_nt_ctx->handle_table[i].valid&&g_nt_ctx->handle_table[i].nt_handle==(uint32_t)a){
        g_nt_ctx->handle_table[i].data=(uint64_t)pid; break;}
    return NT_STATUS_SUCCESS;
}
/* 61: NtDebugContinue (3) */
int64_t vsl_nt_debug_continue(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    uint64_t data=0;
    if(vsl_nt_handle_to_data(g_nt_ctx,(uint32_t)a,&data)!=0) return NT_STATUS_INVALID_HANDLE;
    if(ptrace(PTRACE_CONT,(pid_t)data,NULL,NULL)!=0) return vsl_errno_to_nt_status(errno);
    return NT_STATUS_SUCCESS;
}
/* 200: NtRemoveProcessDebug (2) */
int64_t vsl_nt_remove_process_debug(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    uint64_t data=0;
    if(vsl_nt_handle_to_data(g_nt_ctx,(uint32_t)a,&data)!=0) return NT_STATUS_INVALID_HANDLE;
    if(ptrace(PTRACE_DETACH,(pid_t)data,NULL,NULL)!=0) return vsl_errno_to_nt_status(errno);
    return NT_STATUS_SUCCESS;
}
/* 280: NtWaitForDebugEvent (4) */
int64_t vsl_nt_wait_for_debug_event(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)e;(void)f;
    uint64_t data=0;
    if(vsl_nt_handle_to_data(g_nt_ctx,(uint32_t)a,&data)!=0) return NT_STATUS_INVALID_HANDLE;
    if(!d) return NT_STATUS_INVALID_PARAMETER;
    /* Poll-once bridge semantics (documented): report only events
     * the host actually produced -- child exit (EXIT_PROCESS=5) and
     * SIGTRAP stops (EXCEPTION=1, STATUS_BREAKPOINT). Other stops
     * (attach SIGSTOP etc.) are consumed by waitpid without
     * fabricating a DEBUG_EVENT. Was: any waitpid hit memset 16
     * bytes + code 1, including plain terminations. */
    int st;
    pid_t w = waitpid((pid_t)data,&st,WNOHANG|WUNTRACED);
    if(w != (pid_t)data) return NT_STATUS_TIMEOUT;
    if (WIFEXITED(st) || WIFSIGNALED(st)) {
        uint8_t *ev = (uint8_t*)(uintptr_t)d;
        memset(ev,0,168);  /* sizeof(DEBUG_EVENT) on x64 */
        *(uint32_t*)(ev+0) = 5;  /* EXIT_PROCESS_DEBUG_EVENT */
        *(uint32_t*)(ev+4) = (uint32_t)data;
        *(uint32_t*)(ev+16) = WIFEXITED(st) ? (uint32_t)WEXITSTATUS(st)
                                            : (uint32_t)WTERMSIG(st);
        return NT_STATUS_SUCCESS;
    }
    if(WIFSTOPPED(st) && WSTOPSIG(st) == SIGTRAP) {
        uint8_t *ev = (uint8_t*)(uintptr_t)d;
        memset(ev,0,168);
        *(uint32_t*)(ev+0) = 1;  /* EXCEPTION_DEBUG_EVENT */
        *(uint32_t*)(ev+4) = (uint32_t)data;
        *(uint32_t*)(ev+12) = 0x80000003;  /* ExceptionCode: STATUS_BREAKPOINT */
        return NT_STATUS_SUCCESS;
    }
    return NT_STATUS_TIMEOUT;
}
/* 233: NtSetInformationDebugObject (5) -- HONEST: debug-object
 * information classes (breakpoint counts etc.) are not modeled;
 * validate the handle, then say so (was fake SUCCESS). */
int64_t vsl_nt_set_information_debug_object(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    uint64_t data=0;
    if(vsl_nt_handle_to_data(g_nt_ctx,(uint32_t)a,&data)!=0) return NT_STATUS_INVALID_HANDLE;
    return NT_STATUS_NOT_IMPLEMENTED;
}
/* 149/223: debug filter state masks -- REAL storage.
 * NtQueryDebugFilterState(ComponentId, Level) returns NTSTATUS
 * TRUE(1)/FALSE(0): does this component+level pass the filter
 * (ReactOS kdapi.c: Level<32 -> bit 1<<Level, invalid component ->
 * STATUS_INVALID_PARAMETER_1). NtSetDebugFilterState(ComponentId,
 * Level, State) sets/clears the bit. Was: query echoed arg a, set
 * discarded everything. */
static uint32_t g_nt_dbg_filter[256];
static int nt_dbg_level_bit(uint64_t level, uint32_t *bit) {
    if (level < 32) { *bit = 1u << (uint32_t)level; return 0; }
    *bit = (uint32_t)level;
    return *bit != 0 ? 0 : -1;
}
int64_t vsl_nt_query_debug_filter_state(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f;
    if (a >= 256) return NT_STATUS_INVALID_PARAMETER_1;
    uint32_t bit;
    if (nt_dbg_level_bit(b, &bit) != 0) return NT_STATUS_INVALID_PARAMETER_2;
    return (g_nt_dbg_filter[a] & bit) ? 1 : 0;
}
int64_t vsl_nt_set_debug_filter_state(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)d;(void)e;(void)f;
    if (a >= 256) return NT_STATUS_INVALID_PARAMETER_1;
    uint32_t bit;
    if (nt_dbg_level_bit(b, &bit) != 0) return NT_STATUS_INVALID_PARAMETER_2;
    if (c) g_nt_dbg_filter[a] |= bit;
    else   g_nt_dbg_filter[a] &= ~bit;
    return NT_STATUS_SUCCESS;
}
/* 265: NtSystemDebugControl (6) */
int64_t vsl_nt_system_debug_control(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f; return NT_STATUS_NOT_IMPLEMENTED;
}
/* Stored locale state (ReactOS NtQuery/SetDefaultLocale persist to
 * the registry; the bridge keeps the same observable contract in
 * memory: set-then-query round-trips). Defaults: en-US 0x0409. */
static uint32_t g_nt_default_lcid = 0x0409;
static uint16_t g_nt_default_ui_lang = 0x0409;
static uint16_t g_nt_install_ui_lang = 0x0409;

/* 150: NtQueryDefaultLocale (2) */
int64_t vsl_nt_query_default_locale(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)c;(void)d;(void)e;(void)f;
    if(b) *(uint32_t*)b=g_nt_default_lcid; return NT_STATUS_SUCCESS;
}
/* 225: NtSetDefaultLocale (2): a=UserProfile, b=LCID value */
int64_t vsl_nt_set_default_locale(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)c;(void)d;(void)e;(void)f;
    g_nt_default_lcid = (uint32_t)b;
    return NT_STATUS_SUCCESS;
}
/* 151: NtQueryDefaultUILanguage (2) */
int64_t vsl_nt_query_default_ui_language(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)c;(void)d;(void)e;(void)f;
    if(b) *(uint16_t*)b=g_nt_default_ui_lang; return NT_STATUS_SUCCESS;
}
/* 226: NtSetDefaultUILanguage (2): a=LANGID value */
int64_t vsl_nt_set_default_ui_language(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    g_nt_default_ui_lang = (uint16_t)a;
    return NT_STATUS_SUCCESS;
}
/* 165: NtQueryInstallUILanguage (1) */
int64_t vsl_nt_query_install_ui_language(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    if(a) *(uint16_t*)a=g_nt_install_ui_lang; return NT_STATUS_SUCCESS;
}
/* 180: NtQuerySystemEnvironmentValue (3) */
int64_t vsl_nt_query_system_environment_value(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f;
    /* Validate the NAME before handing it to getenv: getenv(NULL) is
     * undefined and glibc dereferences it, so an all-zero argument list used
     * to take the process down. */
    if (!a) return NT_STATUS_INVALID_PARAMETER;
    const char *val=getenv((const char*)(uintptr_t)a);
    if(!val) return NT_STATUS_OBJECT_NAME_NOT_FOUND;
    if(b) {
        /* Honour the caller's buffer length instead of assuming 256. */
        size_t cap = (c && c < 256) ? (size_t)c : 256;
        strncpy((char*)(uintptr_t)b, val, cap - 1);
        ((char*)(uintptr_t)b)[cap - 1] = 0;
    }
    return NT_STATUS_SUCCESS;
}
/* 181: NtQuerySystemEnvironmentValueEx (3) */
int64_t vsl_nt_query_system_environment_value_ex(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f; return vsl_nt_query_system_environment_value(a,b,0,0,0,0);
}
/* 248: NtSetSystemEnvironmentValue (2) */
int64_t vsl_nt_set_system_environment_value(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f;
    if(!a) return NT_STATUS_INVALID_PARAMETER;
    if(setenv((const char*)(uintptr_t)a,(const char*)(uintptr_t)b,1)!=0) return vsl_errno_to_nt_status(errno);
    return NT_STATUS_SUCCESS;
}
/* 249: NtSetSystemEnvironmentValueEx (3) */
int64_t vsl_nt_set_system_environment_value_ex(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f; return vsl_nt_set_system_environment_value(a,b,0,0,0,0);
}
/* 77: NtEnumerateSystemEnvironmentValuesEx (3) -- HONEST: buffer
 * format belongs to firmware-variable enumeration this bridge does
 * not model; was fake SUCCESS writing nothing. */
int64_t vsl_nt_enumerate_system_environment_values_ex(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f; return NT_STATUS_NOT_IMPLEMENTED;
}
/* 250: NtSetSystemInformation (4) -- HONEST: information classes are
 * not modeled; was fake SUCCESS. */
int64_t vsl_nt_set_system_information(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f; return NT_STATUS_NOT_IMPLEMENTED;
}
/* 252: NtSetSystemTime (2) -- settimeofday */
int64_t vsl_nt_set_system_time(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    if(!a) return NT_STATUS_INVALID_PARAMETER;
    /* a = LARGE_INTEGER (100ns ticks since 1601) */
    uint64_t ticks = *(uint64_t*)(uintptr_t)a;
    /* Convert to unix time: subtract 11644473600 seconds, divide by 10000000 */
    time_t secs = (time_t)((ticks / 10000000ULL) - 11644473600ULL);
    struct timeval tv = { secs, 0 };
    if(settimeofday(&tv, NULL) != 0) return vsl_errno_to_nt_status(errno);
    return NT_STATUS_SUCCESS;
}
/* 259: NtShutdownSystem (1) -- HONEST: this bridge must never claim
 * a shutdown/reboot that did not happen (was fake SUCCESS). */
int64_t vsl_nt_shutdown_system(uint64_t a_action, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a_action;(void)b;(void)c;(void)d;(void)e;(void)f;
    return NT_STATUS_NOT_IMPLEMENTED;
}
/* 251: NtSetSystemPowerState (3) -- HONEST: no suspend/resume path
 * in this bridge (was fake SUCCESS). */
int64_t vsl_nt_set_system_power_state(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f; return NT_STATUS_NOT_IMPLEMENTED;
}
/* 98: NtInitiatePowerAction (4) -- HONEST: no power-action path
 * (was fake SUCCESS). */
int64_t vsl_nt_initiate_power_action(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f; return NT_STATUS_NOT_IMPLEMENTED;
}
/* 140: NtPowerInformation (5): class 0 SystemPowerInformation,
 * class 1 SystemBatteryState -- fields read from the REAL
 * /sys/class/power_supply devices when present (AC online flag,
 * battery capacity/status); unknown classes are INVALID_PARAMETER
 * (was: fake SUCCESS with invented AcOnLine=1). */
static int nt_ps_read_long(const char *path, long *out) {
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char buf[64];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    if (n == 0) return -1;
    buf[n] = '\0';
    *out = strtol(buf, NULL, 10);
    return 0;
}
int64_t vsl_nt_power_information(uint64_t a_class, uint64_t b_in, uint64_t c_in_len,
                                  uint64_t d_out, uint64_t e_out_len, uint64_t f) {
    (void)b_in;(void)c_in_len;(void)f;
    if(!d_out) return NT_STATUS_INVALID_PARAMETER;
    uint32_t *o = (uint32_t *)(uintptr_t)d_out;
    long v;
    if(a_class == 0) { /* SystemPowerInformation (24 bytes) */
        if (e_out_len < 24) return NT_STATUS_INFO_LENGTH_MISMATCH;
        memset(o, 0, 24);
        /* AcOnLine: first AC supply online flag; absent -> 1. */
        o[0] = 1;
        DIR *dp = opendir("/sys/class/power_supply");
        if (dp) {
            struct dirent *de;
            while ((de = readdir(dp)) != NULL) {
                if (de->d_name[0] == '.') continue;
                char p[256];
                snprintf(p, sizeof(p), "/sys/class/power_supply/%s/online", de->d_name);
                if (nt_ps_read_long(p, &v) == 0) { o[0] = v ? 1 : 0; break; }
            }
            closedir(dp);
        }
        return NT_STATUS_SUCCESS;
    }
    if(a_class == 1) { /* SystemBatteryState (12+ bytes) */
        if (e_out_len < 12) return NT_STATUS_INFO_LENGTH_MISMATCH;
        memset(o, 0, 12);
        DIR *dp = opendir("/sys/class/power_supply");
        if (dp) {
            struct dirent *de;
            while ((de = readdir(dp)) != NULL) {
                if (strncmp(de->d_name, "BAT", 3) != 0) continue;
                char p[256];
                o[1] = 1;  /* BatteryPresent */
                snprintf(p, sizeof(p), "/sys/class/power_supply/%s/capacity", de->d_name);
                if (nt_ps_read_long(p, &v) == 0) o[2] = (uint32_t)(v < 0 ? 0 : v);
                snprintf(p, sizeof(p), "/sys/class/power_supply/%s/status", de->d_name);
                FILE *sf = fopen(p, "r");
                if (sf) {
                    char sb[32] = {0};
                    if (fread(sb, 1, sizeof(sb) - 1, sf) > 0) {
                        if (strstr(sb, "Charging")) o[0] = 1;
                        if (strstr(sb, "Discharging") || strstr(sb, "Not charging")) o[3] = 1;
                    }
                    fclose(sf);
                }
                break;
            }
            closedir(dp);
        }
        return NT_STATUS_SUCCESS;
    }
    return NT_STATUS_INVALID_PARAMETER;
}
/* 91: NtGetDevicePowerState (2) -- always return D0 (full power) */
int64_t vsl_nt_get_device_power_state(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)c;(void)d;(void)e;(void)f;
    /* Bridge devices have no per-device power states; all emulated
     * devices are in D0. The output pointer is still required. */
    if (!b) return NT_STATUS_INVALID_PARAMETER;
    *(uint32_t*)b = 1; /* PowerDeviceD0 */
    return NT_STATUS_SUCCESS;
}
/* Wakeup-request registry (NtRequest/CancelDeviceWakeupRequest,
 * NtRequestWakeupLatency, NtIsSystemResumeAutomatic): REAL stored
 * state -- a device handle joins/leaves the armed set; latency is
 * remembered; "resume automatic" is TRUE iff the set is non-empty
 * or a latency was requested. Was: all fake SUCCESS discards. */
static uint32_t g_nt_wakeup_devs[64];
static int g_nt_wakeup_n = 0;
static uint64_t g_nt_wakeup_latency = 0;
/* 24: NtCancelDeviceWakeupRequest (1) */
int64_t vsl_nt_cancel_device_wakeup_request(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    for (int i = 0; i < g_nt_wakeup_n; i++) {
        if (g_nt_wakeup_devs[i] == (uint32_t)a) {
            g_nt_wakeup_devs[i] = g_nt_wakeup_devs[--g_nt_wakeup_n];
            break;
        }
    }
    return NT_STATUS_SUCCESS;
}
/* 207: NtRequestDeviceWakeup (1) */
int64_t vsl_nt_request_device_wakeup(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    if (a == 0) return NT_STATUS_INVALID_PARAMETER;
    for (int i = 0; i < g_nt_wakeup_n; i++)
        if (g_nt_wakeup_devs[i] == (uint32_t)a) return NT_STATUS_SUCCESS;
    if (g_nt_wakeup_n >= 64) return NT_STATUS_NO_MEMORY;
    g_nt_wakeup_devs[g_nt_wakeup_n++] = (uint32_t)a;
    return NT_STATUS_SUCCESS;
}
/* 210: NtRequestWakeupLatency (1) */
int64_t vsl_nt_request_wakeup_latency(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    g_nt_wakeup_latency = a;
    return NT_STATUS_SUCCESS;
}
/* 100: NtIsSystemResumeAutomatic (0): BOOLEAN in status slot */
int64_t vsl_nt_is_system_resume_automatic(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;
    return (g_nt_wakeup_n > 0 || g_nt_wakeup_latency != 0) ? 1 : 0;
}
/* 139: NtPlugPlayControl (2): classes 0..22 (PLUGPLAY_CONTROL_CLASS,
 * MaxPlugPlayControl=23). No device tree is modeled in this bridge,
 * so valid classes are honest NOT_IMPLEMENTED and out-of-range
 * classes INVALID_PARAMETER (was: zero the buffer, fake SUCCESS
 * for every class including invalid ones). */
int64_t vsl_nt_plug_play_control(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f;
    if (a >= 23) return NT_STATUS_INVALID_PARAMETER;
    if (!b) return NT_STATUS_INVALID_PARAMETER;
    return NT_STATUS_NOT_IMPLEMENTED;
}
/* 92: NtGetPlugPlayEvent (4): the bridge PnP event queue is always
 * empty, so TIMEOUT is the honest poll outcome (unchanged). */
int64_t vsl_nt_get_plug_play_event(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f; return NT_STATUS_TIMEOUT;
}
/* 48: NtCreatePagingFile (4) -- create a real swap file */
int64_t vsl_nt_create_paging_file(uint64_t a_name, uint64_t b_size, uint64_t c_min, uint64_t d_max, uint64_t e, uint64_t f) {
    (void)c_min;(void)d_max;(void)e;(void)f;
    if(!a_name || !b_size) return NT_STATUS_INVALID_PARAMETER;
    const char *name = (const char*)(uintptr_t)a_name;
    size_t sz = *(size_t*)(uintptr_t)b_size;
    /* Create a real file of the requested size */
    int fd = open(name, O_WRONLY|O_CREAT|O_TRUNC, 0600);
    if(fd < 0) return vsl_errno_to_nt_status(errno);
    if(ftruncate(fd, sz * 4096) != 0) { close(fd); return vsl_errno_to_nt_status(errno); }
    close(fd);
    return NT_STATUS_SUCCESS;
}
/* 20: NtApphelpCacheControl (2) -- HONEST: shim cache not modeled
 * (was fake SUCCESS). */
int64_t vsl_nt_apphelp_cache_control(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f; return NT_STATUS_NOT_IMPLEMENTED;
}
/* 23: NtCallbackReturn (3) -- HONEST: no kernel-callback stack in
 * this bridge to return through (was fake SUCCESS). */
int64_t vsl_nt_callback_return(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f; return NT_STATUS_NOT_IMPLEMENTED;
}
/* 35: NtContinue (2) -- HONEST: no CONTEXT-resume machinery in this
 * bridge (real NtContinue resumes the interrupted context; claiming
 * SUCCESS without resuming anything is a lie). Was fake SUCCESS. */
int64_t vsl_nt_continue(uint64_t a_ctx, uint64_t b_alertable, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a_ctx;(void)b_alertable;(void)c;(void)d;(void)e;(void)f;
    return NT_STATUS_NOT_IMPLEMENTED;
}
/* 52: NtCreateProfile (9) -- profiling object; we accept-and-succeed */
int64_t vsl_nt_create_profile(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    if(!a) return NT_STATUS_INVALID_PARAMETER;
    uint32_t h = vsl_nt_allocate_handle(g_nt_ctx, -1, 0, NT_OBJECT_TYPE_PROFILE);
    if(h == 0) return NT_STATUS_UNSUCCESSFUL;
    *(uint32_t*)a = h;
    return NT_STATUS_SUCCESS;
}
/* Profile state machine (ReactOS ex/profile.c): a started profile
 * cannot be started again (STATUS_PROFILING_NOT_STOPPED), a stopped
 * one cannot be stopped (STATUS_PROFILING_NOT_STARTED). Sampling
 * itself has no kernel timer here; the OBSERVABLE state contract is
 * real and enforced. Interval profile stores per-source values
 * (100-ns units; default 10ms = 100000). Was: validate-then-SUCCESS
 * no-ops in every state, query always wrote a flat 10. */
static uint32_t g_nt_started_profiles[64];
static int g_nt_started_profiles_n = 0;
static uint32_t g_nt_profile_interval[4] = { 100000, 100000, 100000, 100000 };
static int nt_profile_handle_valid(uint32_t h) {
    for (int i = 0; i < 4096; i++)
        if (g_nt_ctx->handle_table[i].valid &&
            g_nt_ctx->handle_table[i].nt_handle == h &&
            g_nt_ctx->handle_table[i].type == NT_OBJECT_TYPE_PROFILE)
            return 1;
    return 0;
}
static int nt_profile_is_started(uint32_t h) {
    for (int i = 0; i < g_nt_started_profiles_n; i++)
        if (g_nt_started_profiles[i] == h) return 1;
    return 0;
}
/* 261: NtStartProfile (1) */
int64_t vsl_nt_start_profile(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    if (!nt_profile_handle_valid((uint32_t)a)) return NT_STATUS_INVALID_HANDLE;
    if (nt_profile_is_started((uint32_t)a)) return NT_STATUS_PROFILING_NOT_STOPPED;
    if (g_nt_started_profiles_n >= 64) return NT_STATUS_NO_MEMORY;
    g_nt_started_profiles[g_nt_started_profiles_n++] = (uint32_t)a;
    return NT_STATUS_SUCCESS;
}
/* 262: NtStopProfile (1) */
int64_t vsl_nt_stop_profile(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    if (!nt_profile_handle_valid((uint32_t)a)) return NT_STATUS_INVALID_HANDLE;
    for (int i = 0; i < g_nt_started_profiles_n; i++) {
        if (g_nt_started_profiles[i] == (uint32_t)a) {
            g_nt_started_profiles[i] = g_nt_started_profiles[--g_nt_started_profiles_n];
            return NT_STATUS_SUCCESS;
        }
    }
    return NT_STATUS_PROFILING_NOT_STARTED;
}
/* 166: NtQueryIntervalProfile (2): a=source, b=out* (100-ns units) */
int64_t vsl_nt_query_interval_profile(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f;
    if (a >= 4) return NT_STATUS_INVALID_PARAMETER;
    if (b) *(uint32_t*)b = g_nt_profile_interval[a];
    return NT_STATUS_SUCCESS;
}
/* 241: NtSetIntervalProfile (2): a=interval, b=source */
int64_t vsl_nt_set_interval_profile(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f;
    if (b >= 4) return NT_STATUS_INVALID_PARAMETER_2;
    g_nt_profile_interval[b] = (uint32_t)a;
    return NT_STATUS_SUCCESS;
}
/* 269: NtTestAlert (0) -- check APC queue (always empty in our model) */
typedef struct { pthread_t tid; int pending; int alerted; int used; } nt_apc_state_t;
static nt_apc_state_t *nt_apc_state_for(pthread_t tid, int create);
int64_t vsl_nt_test_alert(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;
    /* ReactOS NtTestAlert (ps/state.c): KeTestAlertThread ? STATUS_ALERTED
     * : STATUS_SUCCESS. Queue non-empty sets UserApcPending (= our
     * alerted flag) without clearing the queue (delivery consumes). */
    nt_apc_state_t *st = nt_apc_state_for(pthread_self(), 0);
    if (st && st->alerted) { st->alerted = 0; return NT_STATUS_ALERTED; }
    if (st && st->pending > 0) st->alerted = 1;
    return NT_STATUS_SUCCESS;
}
/* 270: NtTraceEvent (4) -- no ETW loggers exist in this bridge, so per the
 * documented contract (Geoff Chappell: TraceHandle is a 16-bit logger ID;
 * "If the TraceHandle does not select a running logger, the function returns
 * STATUS_INVALID_HANDLE") every well-formed call fails INVALID_HANDLE.
 * Fields==NULL or FieldSize==0 is INVALID_PARAMETER. Was: blanket
 * NOT_IMPLEMENTED (wrong status for a conformant no-logger system). */
int64_t vsl_nt_trace_event(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b; (void)e; (void)f;
    if (!d || !c) return NT_STATUS_INVALID_PARAMETER;   /* Fields / FieldSize required */
    (void)a;   /* TraceHandle: no logger registered under any ID */
    return NT_STATUS_INVALID_HANDLE;
}
/* 271: NtTranslateFilePath (4) -- translate NT path to DOS path */
int64_t vsl_nt_translate_file_path(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)d;(void)e;(void)f;
    /* ReactOS ntoskrnl/io/efi.c NtTranslateFilePath is itself
     * UNIMPLEMENTED -> STATUS_NOT_IMPLEMENTED. Validate the two
     * FILE_PATH pointers, then match upstream honestly. Was:
     * discard everything behind SUCCESS. */
    if (!a || !c) return NT_STATUS_INVALID_PARAMETER;
    return NT_STATUS_NOT_IMPLEMENTED;
}
/* 90: NtGetContextThread (2) -- get thread context (we zero-fill) */
/* Shared ptrace plumbing for NtGetContextThread/NtSetContextThread: the
 * target's kernel tid comes from the handle's styx_fid (pthread_t). Attach
 * stops the thread (ReactOS requires a suspended thread; attach is our
 * stop), GETREGS/SETREGS map onto the AMD64 CONTEXT layout (winnt.h):
 * ContextFlags@48 SegCs@56..EFlags@68 Dr0@72..Dr7@112 Rax@120..Rip@248.
 * Self-context is honest NOT_IMPLEMENTED (a thread cannot ptrace itself;
 * ReactOS edits its own trap frame instead). FP/XMM state is not moved v1. */
static int nt_ctx_kernel_tid(uint64_t thr_handle, pid_t *out_tid) {
    for (int i = 0; i < 4096; i++)
        if (g_nt_ctx->handle_table[i].valid &&
            g_nt_ctx->handle_table[i].nt_handle == (uint32_t)thr_handle &&
            g_nt_ctx->handle_table[i].ktid) {
            *out_tid = (pid_t) g_nt_ctx->handle_table[i].ktid;
            return 0;
        }
    return -1;
}
/* Cooperative context exchange (ptrace is EPERM-blocked by yama scope=1 for
 * sibling threads on this box): the trampoline parks suspended threads with a
 * ucontext snapshot; NtGet/SetContextThread service that snapshot under the
 * gate mutex. Self-context declines (a thread cannot service its own snapshot
 * while running the handler). FP/DEBUG register areas are not moved in v1. */
static int nt_ctx_lock_parked(vsl_nt_thread_params_t *tp) {
    pthread_mutex_lock(&tp->gate_mtx);
    while (!tp->parked) {
        if (tp->go) { pthread_mutex_unlock(&tp->gate_mtx); return -1; }
        pthread_cond_wait(&tp->gate_cv, &tp->gate_mtx);
    }
    return 0;   /* gate_mtx held */
}
static void nt_ctx_from_gregs(const greg_t *g, uint8_t *ctx) {
    memset(ctx, 0, 1232);
    *(uint32_t *)(ctx + 48) = 0x100001u | 0x100002u | 0x100004u | 0x100008u | 0x100010u;
    *(uint16_t *)(ctx + 56) = (uint16_t) (g[REG_CSGSFS] & 0xFFFF);   /* SegCs (best effort) */
    *(uint32_t *)(ctx + 68) = (uint32_t) g[REG_EFL];
    *(uint64_t *)(ctx + 120) = (uint64_t) g[REG_RAX];
    *(uint64_t *)(ctx + 128) = (uint64_t) g[REG_RCX];
    *(uint64_t *)(ctx + 136) = (uint64_t) g[REG_RDX];
    *(uint64_t *)(ctx + 144) = (uint64_t) g[REG_RBX];
    *(uint64_t *)(ctx + 152) = (uint64_t) g[REG_RSP];
    *(uint64_t *)(ctx + 160) = (uint64_t) g[REG_RBP];
    *(uint64_t *)(ctx + 168) = (uint64_t) g[REG_RSI];
    *(uint64_t *)(ctx + 176) = (uint64_t) g[REG_RDI];
    *(uint64_t *)(ctx + 184) = (uint64_t) g[REG_R8];
    *(uint64_t *)(ctx + 192) = (uint64_t) g[REG_R9];
    *(uint64_t *)(ctx + 200) = (uint64_t) g[REG_R10];
    *(uint64_t *)(ctx + 208) = (uint64_t) g[REG_R11];
    *(uint64_t *)(ctx + 216) = (uint64_t) g[REG_R12];
    *(uint64_t *)(ctx + 224) = (uint64_t) g[REG_R13];
    *(uint64_t *)(ctx + 232) = (uint64_t) g[REG_R14];
    *(uint64_t *)(ctx + 240) = (uint64_t) g[REG_R15];
    *(uint64_t *)(ctx + 248) = (uint64_t) g[REG_RIP];
}
static void nt_ctx_to_gregs(const uint8_t *ctx, uint32_t flags, greg_t *g) {
    if (flags & 0x100001u) {   /* CONTROL */
        g[REG_RIP] = (greg_t) *(const uint64_t *)(ctx + 248);
        g[REG_RSP] = (greg_t) *(const uint64_t *)(ctx + 152);
        g[REG_RBP] = (greg_t) *(const uint64_t *)(ctx + 160);
        g[REG_EFL] = (greg_t) *(const uint32_t *)(ctx + 68);
        g[REG_CSGSFS] = (g[REG_CSGSFS] & ~0xFFFFLL) | *(const uint16_t *)(ctx + 56);
    }
    if (flags & 0x100002u) {   /* INTEGER */
        g[REG_RAX] = (greg_t) *(const uint64_t *)(ctx + 120);
        g[REG_RCX] = (greg_t) *(const uint64_t *)(ctx + 128);
        g[REG_RDX] = (greg_t) *(const uint64_t *)(ctx + 136);
        g[REG_RBX] = (greg_t) *(const uint64_t *)(ctx + 144);
        g[REG_RSI] = (greg_t) *(const uint64_t *)(ctx + 168);
        g[REG_RDI] = (greg_t) *(const uint64_t *)(ctx + 176);
        g[REG_R8]  = (greg_t) *(const uint64_t *)(ctx + 184);
        g[REG_R9]  = (greg_t) *(const uint64_t *)(ctx + 192);
        g[REG_R10] = (greg_t) *(const uint64_t *)(ctx + 200);
        g[REG_R11] = (greg_t) *(const uint64_t *)(ctx + 208);
        g[REG_R12] = (greg_t) *(const uint64_t *)(ctx + 216);
        g[REG_R13] = (greg_t) *(const uint64_t *)(ctx + 224);
        g[REG_R14] = (greg_t) *(const uint64_t *)(ctx + 232);
        g[REG_R15] = (greg_t) *(const uint64_t *)(ctx + 240);
    }
    /* SEGMENTS beyond Cs, FLOATING_POINT, DEBUG: not moved in v1 (documented). */
}
static int nt_ctx_resolve(uint64_t thr, vsl_nt_thread_params_t **out_tp) {
    pid_t ktid;
    if (nt_ctx_kernel_tid(thr, &ktid) != 0) return NT_STATUS_INVALID_HANDLE;
    if (ktid == (pid_t) syscall(SYS_gettid)) return NT_STATUS_NOT_IMPLEMENTED;   /* self */
    if (kill(ktid, 0) != 0 && errno == ESRCH) return NT_STATUS_INVALID_HANDLE;   /* terminated */
    uint64_t data = 0;
    if (vsl_nt_handle_to_data(g_nt_ctx, (uint32_t)thr, &data) != 0 || !data) return NT_STATUS_INVALID_HANDLE;
    *out_tp = (vsl_nt_thread_params_t *)(uintptr_t) data;
    return 0;
}
int64_t vsl_nt_get_context_thread(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f;
    if (!b) return NT_STATUS_INVALID_PARAMETER;
    vsl_nt_thread_params_t *tp;
    const int rr = nt_ctx_resolve(a, &tp);
    if (rr) return rr;
    if (nt_ctx_lock_parked(tp) != 0) return NT_STATUS_INVALID_HANDLE;   /* not parked (running) */
    nt_ctx_from_gregs(tp->ctx.uc_mcontext.gregs, (uint8_t *)(uintptr_t)b);
    pthread_mutex_unlock(&tp->gate_mtx);
    return NT_STATUS_SUCCESS;
}
/* 222: NtSetContextThread (2) -- ptrace-backed register load (attach stops the
 * target, honoring the suspended-thread contract; detached after SETREGS).
 * CONTEXT_FLOATING_POINT fields are not moved in v1 (no GETREGSET path yet). */
int64_t vsl_nt_set_context_thread(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)d;(void)e;(void)f;
    if (!b) return NT_STATUS_INVALID_PARAMETER;
    const uint8_t *ctx = (const uint8_t *)(uintptr_t)b;
    const uint32_t flags = *(const uint32_t *)(ctx + 48);
    vsl_nt_thread_params_t *tp;
    const int rr = nt_ctx_resolve(a, &tp);
    if (rr) return rr;
    if (nt_ctx_lock_parked(tp) != 0) return NT_STATUS_INVALID_HANDLE;   /* not parked (running) */
    nt_ctx_to_gregs(ctx, flags, tp->ctx.uc_mcontext.gregs);
    tp->ctx_dirty = 1;
    pthread_cond_broadcast(&tp->gate_cv);
    pthread_mutex_unlock(&tp->gate_mtx);
    return NT_STATUS_SUCCESS;
}
/* 190: NtRaiseException (3)
 *
 * Does NOT raise a host signal.  The previous body called raise(SIGTRAP)
 * unconditionally, which works by killing whatever process made the call --
 * here that is WuBuOS itself, so a Windows program triggering an exception
 * took the desktop down with it.  Delivering a real Win32 exception requires
 * SEH support (Gap C in docs/NT_STACK_SLERM_PLAN.md); until that exists the
 * honest answer is a status, not a funeral. */
int64_t vsl_nt_raise_exception(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;
    return NT_STATUS_NOT_IMPLEMENTED;
}
/* 191: NtRaiseHardError (6) -- no hard-error subsystem (no default
 * port consumer) exists here; honest NOT_IMPLEMENTED. Was: discard
 * + fake SUCCESS ("log and succeed" logged nothing). */
int64_t vsl_nt_raise_hard_error(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;
    return NT_STATUS_NOT_IMPLEMENTED;
}
/* 224: NtSetDefaultHardErrorPort (1) -- validate the handle, then
 * honest NOT_IMPLEMENTED (RaiseHardError has no consumer). */
int64_t vsl_nt_set_default_hard_error_port(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    uint64_t data = 0;
    if (vsl_nt_handle_to_data(g_nt_ctx, (uint32_t)a, &data) != 0)
        return NT_STATUS_INVALID_HANDLE;
    return NT_STATUS_NOT_IMPLEMENTED;
}
/* 230: NtSetEventBoostPriority (1) -- set event + boost (same as SetEvent) */
int64_t vsl_nt_set_event_boost_priority(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    /* Like ReactOS KeSetEventBoostPriority: signal the event (the
     * priority boost of an awakened waiter has no counterpart in
     * this bridge's schedulers). Validate the handle is an EVENT
     * first -- never write to an arbitrary fd. */
    int vsl_fd = -1;
    for (int i = 0; i < 4096; i++) {
        if (g_nt_ctx->handle_table[i].valid &&
            g_nt_ctx->handle_table[i].nt_handle == (uint32_t)a &&
            g_nt_ctx->handle_table[i].type == NT_OBJECT_TYPE_EVENT) {
            vsl_fd = (int)g_nt_ctx->handle_table[i].vsl_fd;
            break;
        }
    }
    if (vsl_fd < 0) return NT_STATUS_INVALID_HANDLE;
    uint64_t one = 1;
    if (write(vsl_fd, &one, sizeof(one)) != (ssize_t)sizeof(one))
        return vsl_errno_to_nt_status(errno);
    return NT_STATUS_SUCCESS;
}
/* 260: NtSignalAndWaitForSingleObject (4): signal a, then wait on b
 * with the normal wait contract (timeout/alertable honored, real
 * STATUS_TIMEOUT/USER_APC propagation). The old body read() the
 * wait eventfd (blocking forever on unsignaled) and always
 * returned SUCCESS. Args: a=signal handle, b=wait handle,
 * c=alertable, d=timeout (bridge ns; -1 poll, 0 infinite). */
int64_t vsl_nt_signal_and_wait_for_single_object(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)e; (void)f;
    int fd_a;
    if (vsl_nt_handle_to_vsl_fd(g_nt_ctx, (uint32_t)a, &fd_a) != 0 || fd_a < 0)
        return NT_STATUS_INVALID_HANDLE;
    uint64_t one = 1;
    if (write(fd_a, &one, sizeof(one)) != (ssize_t)sizeof(one))
        return NT_STATUS_UNSUCCESSFUL;
    return vsl_nt_wait_for_single_object(b, c, d, 0, 0, 0);
}
/* 295: NtGetCurrentProcessorNumber (0) -- sched_getcpu */
int64_t vsl_nt_get_current_processor_number(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;
    return (int64_t)sched_getcpu();
}
/* 294: NtQueryPortInformationProcess (0) */
int64_t vsl_nt_query_port_information_process(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f; return 0;
}
/* 296: NtWaitForMultipleObjects32 (5): delegates to the shared core.
 * Arg order differs from the 64-bit variant: c = WAIT_TYPE enum
 * (real NT: WaitAll=0, WaitAny=1), d = timeout (bridge ns:
 * -1 poll, 0 infinite), e = alertable. Was: fd-poll that ignored
 * wait_type, returned bare SUCCESS with no WaitAny index, and
 * treated any nonzero timeout as infinite. */
int64_t vsl_nt_wait_for_multiple_objects32(uint64_t a_count, uint64_t b_handles, uint64_t c_wait_type,
                                            uint64_t d_timeout, uint64_t e_alertable, uint64_t f) {
    (void)f;
    return vsl_nt_wait_multi_core(a_count, b_handles, c_wait_type == 0,
                                  e_alertable != 0, d_timeout);
}
/* 189: NtQueueApcThread (5) -- queue an APC (we use pthread_kill) */
/* User APC pending/alerted state (ReactOS KeTestAlertThread model,
 * thrdobj.c): QueueApcThread increments the target thread's pending
 * count and sets its Alerted flag; NtTestAlert returns
 * STATUS_ALERTED once when Alerted was set (clearing it), else sets
 * UserApcPending if APCs are queued and returns SUCCESS; alertable
 * waits interrupted by the APC signal consume one pending APC and
 * return STATUS_USER_APC (0xC0). The guest APC routine itself is
 * not executed (no guest trap frame); delivery observable contract
 * (Statuses + wakeup) is real. SIGUSR1 gets a no-op handler
 * (SA_RESTART clear) so pthread_kill interrupts waits with EINTR
 * instead of terminating the process by default action. */
static nt_apc_state_t g_nt_apc_states[64];

static nt_apc_state_t *nt_apc_state_for(pthread_t tid, int create) {
    nt_apc_state_t *free_slot = NULL;
    for (int i = 0; i < 64; i++) {
        if (g_nt_apc_states[i].used && pthread_equal(g_nt_apc_states[i].tid, tid))
            return &g_nt_apc_states[i];
        if (!g_nt_apc_states[i].used && !free_slot) free_slot = &g_nt_apc_states[i];
    }
    if (create && free_slot) {
        free_slot->tid = tid;
        free_slot->pending = 0;
        free_slot->alerted = 0;
        free_slot->used = 1;
        return free_slot;
    }
    return NULL;
}
void nt_apc_consume_self(void) {
    nt_apc_state_t *st = nt_apc_state_for(pthread_self(), 0);
    if (st && st->pending > 0) {
        st->pending--;
        if (!st->pending) st->alerted = 0;
    }
}
static void nt_apc_sigusr1_noop(int sig) { (void)sig; }
static void nt_apc_install_handler(void) {
    static int installed = 0;
    if (installed) return;
    installed = 1;
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = nt_apc_sigusr1_noop;
    sa.sa_flags = 0;  /* no SA_RESTART: syscalls return EINTR */
    sigemptyset(&sa.sa_mask);
    sigaction(SIGUSR1, &sa, NULL);
}

int64_t vsl_nt_queue_apc_thread(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    /* Thread handles carry tid in styx_fid (data holds thread params). */
    pthread_t tid = 0;
    int found = 0;
    for (int i = 0; i < 4096; i++) {
        if (g_nt_ctx->handle_table[i].valid &&
            g_nt_ctx->handle_table[i].nt_handle == (uint32_t)a &&
            g_nt_ctx->handle_table[i].type == NT_OBJECT_TYPE_THREAD) {
            tid = (pthread_t)(uintptr_t)g_nt_ctx->handle_table[i].styx_fid;
            found = tid != 0;
            break;
        }
    }
    if (!found) return NT_STATUS_INVALID_HANDLE;
    nt_apc_install_handler();
    nt_apc_state_t *st = nt_apc_state_for(tid, 1);
    if (st) { st->pending++; st->alerted = 1; }
    (void)pthread_kill(tid, SIGUSR1);
    return NT_STATUS_SUCCESS;
}
/* 196: NtRegisterThreadTerminatePort (1) -- validate, then honest
 * NOT_IMPLEMENTED (no thread-terminate LPC delivery modeled). */
int64_t vsl_nt_register_thread_terminate_port(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    uint64_t data = 0;
    if (vsl_nt_handle_to_data(g_nt_ctx, (uint32_t)a, &data) != 0)
        return NT_STATUS_INVALID_HANDLE;
    return NT_STATUS_NOT_IMPLEMENTED;
}
/* 93/212: NtGetWriteWatch / NtResetWriteWatch.
 * NT contract (phnt ntmmapi.h): GetWriteWatch(ProcessHandle, Flags,
 * BaseAddress, RegionSize, UserAddressArray, EntriesInOut,
 * Granularity) returns written-page addresses for a region allocated
 * MEM_WRITE_WATCH; WRITE_WATCH_FLAG_RESET (1) also resets tracking.
 * ResetWriteWatch(ProcessHandle, BaseAddress, RegionSize) clears
 * tracking state. Bridge arg layout (6-arg truncation): Get uses
 * a=proc, b=flags, c=base, d=size, e=array, f=EntriesInOut*
 * (Granularity is the 7th NT arg, unreachable here). This bridge's
 * VirtualAlloc discards AllocationType and tracks dirty pages for
 * NO region (vsl_nt_vmem.c), so every well-formed call targets an
 * untracked region and the NT-correct answer is
 * STATUS_INVALID_ADDRESS -- not a fabricated empty page list.
 * Was: Get wrote *d through the RegionSize VALUE as a pointer
 * (crash) and both returned SUCCESS discarding everything. */
static int nt_write_watch_proc_valid(uint64_t proc) {
    if (proc == (uint64_t)-1) return 1;  /* current-process pseudo-handle */
    uint64_t data = 0;
    return vsl_nt_handle_to_data(g_nt_ctx, (uint32_t)proc, &data) == 0;
}
int64_t vsl_nt_get_write_watch(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)e;
    if (!nt_write_watch_proc_valid(a)) return NT_STATUS_INVALID_HANDLE;
    if (b & ~1u) return NT_STATUS_INVALID_PARAMETER;  /* only WRITE_WATCH_FLAG_RESET */
    if (!c || !d) return NT_STATUS_INVALID_PARAMETER;
    if (!f) return NT_STATUS_INVALID_PARAMETER;
    return NT_STATUS_INVALID_ADDRESS;
}
/* 212: NtResetWriteWatch (2) */
int64_t vsl_nt_reset_write_watch(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)d;(void)e;(void)f;
    if (!nt_write_watch_proc_valid(a)) return NT_STATUS_INVALID_HANDLE;
    if (!b || !c) return NT_STATUS_INVALID_PARAMETER;
    return NT_STATUS_INVALID_ADDRESS;
}
/* 112: NtMapUserPhysicalPages (3) -- mmap-based */
int64_t vsl_nt_map_user_physical_pages(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)c;(void)d;(void)e;(void)f;
    if(!b) return NT_STATUS_INVALID_PARAMETER;
    void *p = mmap(NULL, *(size_t*)(uintptr_t)b * 4096, PROT_READ|PROT_WRITE,
                   MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
    if(p == MAP_FAILED) return vsl_errno_to_nt_status(errno);
    return (int64_t)(uintptr_t)p;
}
/* 113: NtMapUserPhysicalPagesScatter (3) */
int64_t vsl_nt_map_user_physical_pages_scatter(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)c;(void)d;(void)e;(void)f;
    if(!b) return NT_STATUS_INVALID_PARAMETER;
    void *p = mmap(NULL, *(size_t*)(uintptr_t)b * 4096, PROT_READ|PROT_WRITE,
                   MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
    if(p == MAP_FAILED) return vsl_errno_to_nt_status(errno);
    return (int64_t)(uintptr_t)p;
}
/* 243: NtSetLdtEntries (4) -- x86 LDT descriptors; this bridge is
 * x86-64/pthread and has no LDT to program. Honest NOT_IMPLEMENTED.
 * Was: discard + SUCCESS. */
int64_t vsl_nt_set_ldt_entries(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;
    return NT_STATUS_NOT_IMPLEMENTED;
}
/* 231: NtSetHighEventPair (1) */
/* Event-pair model: handle vsl_fd = high eventfd, handle data = low
 * eventfd (creator preserves both). Bad handle -> INVALID_HANDLE.
 * Was: fallthrough SUCCESS on any handle, and SetLow/WaitLow hit
 * the HIGH fd because the creator had overwritten data with it. */
static int nt_event_pair_fd(uint64_t h, int low, int *fd_out) {
    for (int i = 0; i < 4096; i++) {
        if (g_nt_ctx->handle_table[i].valid &&
            g_nt_ctx->handle_table[i].nt_handle == (uint32_t)h &&
            g_nt_ctx->handle_table[i].type == NT_OBJECT_TYPE_EVENT_PAIR) {
            int fd = low ? (int)(intptr_t)g_nt_ctx->handle_table[i].data
                         : g_nt_ctx->handle_table[i].vsl_fd;
            if (fd < 0) return 0;
            *fd_out = fd;
            return 1;
        }
    }
    return 0;
}
static int64_t nt_event_pair_signal(uint64_t h, int low) {
    int fd;
    if (!nt_event_pair_fd(h, low, &fd)) return NT_STATUS_INVALID_HANDLE;
    uint64_t one = 1;
    if (write(fd, &one, 8) != 8) return vsl_errno_to_nt_status(errno);
    return NT_STATUS_SUCCESS;
}
int64_t vsl_nt_set_high_event_pair(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    return nt_event_pair_signal(a, 0);
}
/* 244: NtSetLowEventPair (1) */
int64_t vsl_nt_set_low_event_pair(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    return nt_event_pair_signal(a, 1);
}
/* 232: NtSetHighWaitLowEventPair (1) */
int64_t vsl_nt_set_high_wait_low_event_pair(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    return vsl_nt_set_high_event_pair(a,0,0,0,0,0);
}
/* 245: NtSetLowWaitHighEventPair (1) */
int64_t vsl_nt_set_low_wait_high_event_pair(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    return vsl_nt_set_low_event_pair(a,0,0,0,0,0);
}
/* 284: NtWaitLowEventPair (1) */
int64_t vsl_nt_wait_low_event_pair(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    int fd;
    if (!nt_event_pair_fd(a, 1, &fd)) return NT_STATUS_INVALID_HANDLE;
    struct pollfd pfd = { .fd = fd, .events = POLLIN };
    int pr;
    do { pr = poll(&pfd, 1, -1); } while (pr < 0 && errno == EINTR);
    if (pr <= 0) return vsl_errno_to_nt_status(errno);
    uint64_t v = 0;
    if (read(fd, &v, 8) != 8) return vsl_errno_to_nt_status(errno);
    return NT_STATUS_SUCCESS;
}
/* 155: NtQueryEaFile (5) -- extended attributes query */
/* Extended attributes: NT EAs persist as Linux user xattrs named
 * "user.nt.ea.<NAME>" on the file itself, so they survive across
 * handles and processes. FILE_FULL_EA_INFORMATION entry layout:
 * { u32 NextEntryOffset; u8 Flags; u8 EaNameLength; u16 EaValueLength;
 *   char EaName[EaNameLength+1]; u8 EaValue[EaValueLength]; } (4-aligned).
 * Bridge arg mapping for NtQueryEaFile: a=handle, b=iosb*, c=buffer,
 * d=length, e=ReturnSingleEntry, f=EaIndex* (NULL = start at 0). */
#define NT_EA_PREFIX "user.nt.ea."
#define NT_EA_PREFIX_LEN 11
static uint32_t nt_ea_align4(uint32_t n) { return (n + 3) & ~3u; }
static void nt_ea_wr16(uint8_t *p, uint16_t v) { memcpy(p, &v, 2); }
static void nt_ea_wr32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static uint16_t nt_ea_rd16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static uint32_t nt_ea_rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }

int64_t vsl_nt_query_ea_file(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    if (!a || !c) return NT_STATUS_INVALID_PARAMETER;
    int fd;
    if (vsl_nt_handle_to_vsl_fd(g_nt_ctx, (uint32_t)a, &fd) != 0)
        return NT_STATUS_INVALID_HANDLE;
    char path[64];
    snprintf(path, sizeof(path), "/proc/self/fd/%d", fd);
    char *list = malloc(8192);
    if (!list) return NT_STATUS_NO_MEMORY;
    ssize_t ll = listxattr(path, list, 8192);
    if (ll < 0) { int s = errno; free(list); return vsl_errno_to_nt_status(s); }
    char names[64][256];
    int count = 0;
    for (ssize_t off = 0; off < ll && count < 64; ) {
        const char *nm = list + off;
        size_t nl = strlen(nm);
        if (nl > NT_EA_PREFIX_LEN && strncmp(nm, NT_EA_PREFIX, NT_EA_PREFIX_LEN) == 0 &&
            nl - NT_EA_PREFIX_LEN < sizeof(names[0])) {
            memcpy(names[count], nm + NT_EA_PREFIX_LEN, nl - NT_EA_PREFIX_LEN + 1);
            count++;
        }
        off += (ssize_t)nl + 1;
    }
    free(list);
    for (int i = 0; i < count; i++)
        for (int j = i + 1; j < count; j++)
            if (strcmp(names[j], names[i]) < 0) {
                char tmp[256]; memcpy(tmp, names[i], sizeof(tmp));
                memcpy(names[i], names[j], sizeof(tmp)); memcpy(names[j], tmp, sizeof(tmp));
            }
    uint32_t idx = f ? *(uint32_t *)(uintptr_t)f : 0;
    if ((int)idx >= count) return NT_STATUS_NO_MORE_FILES;
    uint8_t *buf = (uint8_t *)(uintptr_t)c;
    uint64_t written = 0;
    uint64_t last_off = 0;
    for (int i = (int)idx; i < count; i++) {
        char xname[288];
        snprintf(xname, sizeof(xname), "%s%s", NT_EA_PREFIX, names[i]);
        ssize_t vlen = getxattr(path, xname, NULL, 0);
        if (vlen < 0) continue;
        uint32_t nlen = (uint32_t)strlen(names[i]);
        uint32_t esize = nt_ea_align4(8 + nlen + 1 + (uint32_t)vlen);
        if (written + esize > d) {
            if (!written) return NT_STATUS_BUFFER_TOO_SMALL;
            break;
        }
        uint8_t *ent = buf + written;
        memset(ent, 0, esize);
        nt_ea_wr32(ent, esize);  /* Next (patched to 0 for last below) */
        ent[4] = 0;              /* Flags */
        ent[5] = (uint8_t)nlen;
        nt_ea_wr16(ent + 6, (uint16_t)vlen);
        memcpy(ent + 8, names[i], nlen + 1);
        if (getxattr(path, xname, ent + 8 + nlen + 1, (size_t)vlen) < 0) continue;
        last_off = written;
        written += esize;
        if (e) break;  /* ReturnSingleEntry */
    }
    if (written) nt_ea_wr32(buf + last_off, 0);
    if (b) ((uint64_t *)(uintptr_t)b)[1] = written;
    return NT_STATUS_SUCCESS;
}
/* 228: NtSetEaFile (4) -- persist each EA entry as a user xattr;
 * zero-length value deletes the attribute (NT semantics). */
int64_t vsl_nt_set_ea_file(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)e;(void)f;
    if (!a || !c || !d) return NT_STATUS_INVALID_PARAMETER;
    int fd;
    if (vsl_nt_handle_to_vsl_fd(g_nt_ctx, (uint32_t)a, &fd) != 0)
        return NT_STATUS_INVALID_HANDLE;
    char path[64];
    snprintf(path, sizeof(path), "/proc/self/fd/%d", fd);
    const uint8_t *buf = (const uint8_t *)(uintptr_t)c;
    uint64_t len = d, off = 0;
    while (off + 8 <= len) {
        const uint8_t *ent = buf + off;
        uint32_t next = nt_ea_rd32(ent);
        uint32_t nlen = ent[5];
        uint32_t vlen = nt_ea_rd16(ent + 6);
        if (off + 8 + nlen + 1 + vlen > len) return NT_STATUS_INVALID_PARAMETER;
        char xname[288];
        if (NT_EA_PREFIX_LEN + nlen + 1 > sizeof(xname)) return NT_STATUS_INVALID_PARAMETER;
        memcpy(xname, NT_EA_PREFIX, NT_EA_PREFIX_LEN);
        memcpy(xname + NT_EA_PREFIX_LEN, ent + 8, nlen);
        xname[NT_EA_PREFIX_LEN + nlen] = 0;
        const void *val = ent + 8 + nlen + 1;
        int rc;
        if (vlen == 0) {
            rc = removexattr(path, xname);
            if (rc != 0 && errno == ENODATA) rc = 0;
        } else {
            rc = setxattr(path, xname, val, vlen, 0);
        }
        if (rc != 0) return vsl_errno_to_nt_status(errno);
        if (!next) break;
        if (next < 8) return NT_STATUS_INVALID_PARAMETER;
        off += next;
    }
    return NT_STATUS_SUCCESS;
}
/* 175: NtQueryQuotaInformationFile (5) */
int64_t vsl_nt_query_quota_information_file(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    int fd;
    if (vsl_nt_handle_to_vsl_fd(g_nt_ctx, (uint32_t)a, &fd) != 0)
        return NT_STATUS_INVALID_HANDLE;
    return NT_STATUS_NO_MORE_FILES; /* no quota tracking modeled: honestly empty */
}
/* 246: NtSetQuotaInformationFile (4) -- HONEST: no quota subsystem in
 * this bridge; was fake SUCCESS doing nothing. */
int64_t vsl_nt_set_quota_information_file(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f; return NT_STATUS_NOT_IMPLEMENTED;
}
/* 193: NtReadFileScatter (9) -- REAL scatter via preadv.
 * Real contract (MSDN/NtInternals): SegmentArray is FILE_SEGMENT_ELEMENT[]
 * (union { PVOID Buffer; }) -- one page-sized buffer per element,
 * NULL-terminated; Length = total bytes; each element receives one
 * page. Bridge ABI: a=handle, b=segment array, c=total length,
 * d=offset ((uint64_t)-1 = sequential). The old body read into a
 * stack buffer and DISCARDED the data. */
int64_t vsl_nt_read_file_scatter(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)e;(void)f;
    int vsl_fd;
    if(vsl_nt_handle_to_vsl_fd(g_nt_ctx,(uint32_t)a,&vsl_fd)!=0 || vsl_fd < 0)
        return NT_STATUS_INVALID_HANDLE;
    void **segs = (void **)(uintptr_t)b;
    uint64_t total = c;
    if (!segs || total == 0) return NT_STATUS_INVALID_PARAMETER;
    long ps = sysconf(_SC_PAGESIZE);
    size_t page = ps > 0 ? (size_t)ps : 4096;
    uint64_t done = 0;
    int seg = 0;
    while (done < total) {
        if (!segs[seg]) return NT_STATUS_INVALID_PARAMETER;  /* short segment array */
        size_t want = (size_t)(total - done);
        if (want > page) want = page;
        struct iovec iov = { .iov_base = segs[seg], .iov_len = want };
        ssize_t n = preadv(vsl_fd, &iov, 1, (off_t)d);
        if (n < 0) {
            if (errno == EINTR) continue;
            return done ? (int64_t)done : vsl_errno_to_nt_status(errno);
        }
        if (n == 0) break;  /* EOF */
        done += (uint64_t)n;
        seg++;
        if (d != (uint64_t)-1) d += (uint64_t)n;
    }
    return (int64_t)done;
}
/* 286: NtWriteFileGather (9) -- REAL gather via pwritev (mirror of
 * scatter). The old body wrote ZEROS from a stack buffer -- silent
 * data corruption for any caller. */
int64_t vsl_nt_write_file_gather(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)e;(void)f;
    int vsl_fd;
    if(vsl_nt_handle_to_vsl_fd(g_nt_ctx,(uint32_t)a,&vsl_fd)!=0 || vsl_fd < 0)
        return NT_STATUS_INVALID_HANDLE;
    void **segs = (void **)(uintptr_t)b;
    uint64_t total = c;
    if (!segs || total == 0) return NT_STATUS_INVALID_PARAMETER;
    long ps = sysconf(_SC_PAGESIZE);
    size_t page = ps > 0 ? (size_t)ps : 4096;
    uint64_t done = 0;
    int seg = 0;
    while (done < total) {
        if (!segs[seg]) return NT_STATUS_INVALID_PARAMETER;
        size_t want = (size_t)(total - done);
        if (want > page) want = page;
        struct iovec iov = { .iov_base = segs[seg], .iov_len = want };
        ssize_t n = pwritev(vsl_fd, &iov, 1, (off_t)d);
        if (n < 0) {
            if (errno == EINTR) continue;
            return done ? (int64_t)done : vsl_errno_to_nt_status(errno);
        }
        if (n == 0) break;
        done += (uint64_t)n;
        seg++;
        if (d != (uint64_t)-1) d += (uint64_t)n;
    }
    return (int64_t)done;
}
/* 161: NtQueryInformationPort (5) -- HONEST: LPC port objects are not
 * modeled in this bridge; was fake SUCCESS writing no output. */
int64_t vsl_nt_query_information_port(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;
    return NT_STATUS_NOT_IMPLEMENTED;
}
/* 204: NtReplyWaitReceivePort (4) */
int64_t vsl_nt_reply_wait_receive_port(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f; return NT_STATUS_TIMEOUT;
}
/* 205: NtReplyWaitReceivePortEx (5) */
int64_t vsl_nt_reply_wait_receive_port_ex(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e; (void)f; return NT_STATUS_TIMEOUT;
}
/* 206: NtReplyWaitReplyPort (2) */
int64_t vsl_nt_reply_wait_reply_port(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f; return NT_STATUS_TIMEOUT;
}
/* 208: NtRequestPort (2) */
/* Legacy LPC ports: no message machinery modeled (ALPC ports at
 * 301+ are the real surface). All four validate then answer
 * honestly. Was: SUCCESS / bare 0 discards. */
int64_t vsl_nt_request_port(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    if (!a) return NT_STATUS_INVALID_PARAMETER;
    return NT_STATUS_NOT_IMPLEMENTED;
}
/* 194: NtReadRequestData (6) */
int64_t vsl_nt_read_request_data(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;
    return NT_STATUS_NOT_IMPLEMENTED;
}
/* 287: NtWriteRequestData (6) */
int64_t vsl_nt_write_request_data(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;
    return NT_STATUS_NOT_IMPLEMENTED;
}
/* 219: NtSecureConnectPort (8) */
int64_t vsl_nt_secure_connect_port(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;
    return NT_STATUS_NOT_IMPLEMENTED;
}
/* 117: NtNotifyChangeDirectoryFile -- SYNCHRONOUS form backed by inotify.
 * NT signature is 9 args; the 6-register bridge delivers (handle, event,
 * apc, apc_ctx, iosb, buffer) and dispatch stashes (bufsize, filter,
 * watchtree) for vsl_nt_syscall_ext_arg. Event/APC (pending) forms and
 * WatchTree are honest NOT_IMPLEMENTED in v1. Buffer-too-small completes
 * STATUS_NOTIFY_ENUM_DIR (0x10C, MS-ERREF) per NtDoc. FILE_NOTIFY_* filter
 * bits map to inotify masks; name events outside the filter are dropped. */
#define NT_NOTIFY_ENUM_DIR 0x0000010CL
extern uint64_t vsl_nt_syscall_ext_arg(int idx);
int64_t vsl_nt_notify_change_directory_file(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)d;
    int vsl_fd;
    if(vsl_nt_handle_to_vsl_fd(g_nt_ctx,(uint32_t)a,&vsl_fd)!=0) return NT_STATUS_INVALID_HANDLE;
    if (b || c) return NT_STATUS_NOT_IMPLEMENTED;   /* Event/APC pending form not modeled (honest) */
    uint64_t *iosb = (uint64_t *)(uintptr_t)e;
    if (!iosb) return NT_STATUS_INVALID_PARAMETER;
    const uint32_t bufsize = (uint32_t) vsl_nt_syscall_ext_arg(0);
    const uint32_t filter = (uint32_t) vsl_nt_syscall_ext_arg(1);
    if (vsl_nt_syscall_ext_arg(2)) return NT_STATUS_NOT_IMPLEMENTED;   /* WatchTree not modeled */
    const int host_fd = vsl_fd;   /* handle table stores the host fd directly (allocate_handle callers pass open() results) */
    if (host_fd < 0) return NT_STATUS_INVALID_HANDLE;
    struct stat st;
    if (fstat(host_fd, &st) != 0 || !S_ISDIR(st.st_mode)) return NT_STATUS_INVALID_HANDLE;
    uint32_t mask = 0;
    if (filter & 0x1u) mask |= IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO;    /* FILE_NAME */
    if (filter & 0x2u) mask |= IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO;    /* DIR_NAME (ISDIR-gated at pack) */
    if (filter & 0x4u) mask |= IN_ATTRIB;                                              /* ATTRIBUTES */
    if (filter & 0x8u) mask |= IN_MODIFY;                                              /* SIZE */
    if (filter & 0x10u) mask |= IN_MODIFY | IN_CLOSE_WRITE;                            /* LAST_WRITE */
    if (filter & 0x20u) mask |= IN_ACCESS;                                             /* LAST_ACCESS */
    if (filter & 0x40u) mask |= IN_CREATE;                                             /* CREATION */
    if (!mask) return NT_STATUS_NOT_IMPLEMENTED;   /* EA/SECURITY/STREAM/READ_DATA have no inotify equiv */
    char procfd[64];
    snprintf(procfd, sizeof(procfd), "/proc/self/fd/%d", host_fd);
    const int ifd = inotify_init1(IN_CLOEXEC);
    if (ifd < 0) return NT_STATUS_UNSUCCESSFUL;
    if (inotify_add_watch(ifd, procfd, mask) < 0) { close(ifd); return NT_STATUS_UNSUCCESSFUL; }
    uint8_t *out = (uint8_t *)(uintptr_t)f;
    uint32_t written = 0;
    int64_t result = NT_STATUS_SUCCESS;
    int done = 0;
    while (!done) {
        struct pollfd pfd = { ifd, POLLIN, 0 };
        if (poll(&pfd, 1, written ? 0 : -1) < 0 && errno == EINTR) continue;
        if (written && !(pfd.revents & POLLIN)) break;   /* drain complete */
        uint8_t evbuf[4096];
        const ssize_t nrd = read(ifd, evbuf, sizeof(evbuf));
        if (nrd < 0) { if (errno == EINTR) continue; result = NT_STATUS_UNSUCCESSFUL; break; }
        for (ssize_t off = 0; off + (ssize_t)sizeof(struct inotify_event) <= nrd; ) {
            const struct inotify_event *ev = (const struct inotify_event *)(evbuf + off);
            off += (ssize_t)sizeof(struct inotify_event) + (ssize_t)ev->len;
            if (ev->mask & IN_IGNORED) {   /* watch removed: directory went away */
                iosb[0] = 0x0000010BL; iosb[1] = written;   /* STATUS_NOTIFY_CLEANUP */
                result = (int64_t) 0x0000010BL; done = 1; break;
            }
            if (ev->len == 0) continue;   /* self events carry no name: skipped v1 */
            const int isdir = (ev->mask & IN_ISDIR) != 0;
            if (isdir && !(filter & 0x2u) && (filter & 0x1u) && !(ev->mask & (IN_ATTRIB | IN_MODIFY | IN_CLOSE_WRITE))) continue;
            if (!isdir && !(filter & 0x1u) && (ev->mask & (IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO)) && !(ev->mask & (IN_ATTRIB | IN_MODIFY | IN_CLOSE_WRITE))) continue;
            uint32_t action;
            if (ev->mask & IN_CREATE) action = isdir ? 6 : 1;
            else if (ev->mask & IN_DELETE) action = isdir ? 7 : 2;
            else if (ev->mask & IN_MOVED_FROM) action = 4;
            else if (ev->mask & IN_MOVED_TO) action = 5;
            else if (ev->mask & IN_ATTRIB) action = isdir ? 8 : 3;
            else action = 3;   /* MODIFY / CLOSE_WRITE / ACCESS */
            const uint32_t name_bytes = (uint32_t) strlen(ev->name);
            const uint32_t reclen = (12u + name_bytes * 2u + 3u) & ~3u;
            if (!out || written + reclen > bufsize) {
                iosb[0] = NT_NOTIFY_ENUM_DIR; iosb[1] = 0;
                result = (int64_t) NT_NOTIFY_ENUM_DIR; done = 1; break;
            }
            uint8_t *dst = out + written;
            const uint32_t next = written + reclen;
            uint32_t nextoff = 0;   /* patched after: 0 = last (fixed up below) */
            memcpy(dst, &nextoff, 4);
            memcpy(dst + 4, &action, 4);
            const uint32_t nlen = name_bytes * 2u;
            memcpy(dst + 8, &nlen, 4);
            for (uint32_t k = 0; k < name_bytes; ++k) {
                const uint16_t wc = (uint8_t) ev->name[k];
                dst[12 + k * 2] = (uint8_t) wc; dst[13 + k * 2] = (uint8_t) (wc >> 8);
            }
            for (uint32_t k = 12 + nlen; k < reclen; ++k) dst[k] = 0;
            if (nextoff == 0 && written > 0) { /* nothing: previous entry patched at loop end */ }
            written = next; (void) nextoff;
            if (written == bufsize) { done = 1; break; }
        }
        if (written == 0) continue;          /* batch had only skipped events: keep waiting */
        /* fix NextEntryOffset chain: entries are contiguous; last stays 0 */
        uint32_t pos = 0;
        while (pos < written) {
            const uint32_t nl = *(const uint32_t *)(out + pos + 8);
            const uint32_t rl = (12u + nl + 3u) & ~3u;
            const uint32_t nx = (pos + rl < written) ? rl : 0;
            memcpy(out + pos, &nx, 4);
            pos += rl;
        }
        iosb[0] = NT_STATUS_SUCCESS; iosb[1] = written;
        result = NT_STATUS_SUCCESS; done = 1;
    }
    close(ifd);
    if (result == NT_STATUS_SUCCESS) { iosb[0] = NT_STATUS_SUCCESS; iosb[1] = written; }
    return result;
}
/* 118: NtNotifyChangeKey -- SYNCHRONOUS form backed by inotify on the key dir.
 * Args: a=KeyHandle b=Event c=ApcRoutine d=ApcContext e=IoStatusBlock
 * f=CompletionFilter; ext[0]=Asynchronous ext[1]=ChangeBuffer ext[2]=Length
 * (WatchSubtree is arg 10: unreachable via the 6+3 bridge stash -- subtree
 * watches are not modeled, direct key-dir changes only). Async (TRUE) form
 * is honest NOT_IMPLEMENTED (pending form not modeled). NtDoc nuance: a
 * LAST_SET-only watch with NULL/empty buffer completes STATUS_NOTIFY_ENUM_DIR. */
extern uint64_t vsl_nt_syscall_ext_arg(int idx);
int64_t vsl_nt_notify_change_key(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b; (void)c; (void)d;
    uint64_t data = 0;
    if (vsl_nt_handle_to_data(g_nt_ctx, (uint32_t)a, &data) != 0)
        return NT_STATUS_INVALID_HANDLE;
    const char *dir = (const char *)(uintptr_t)data;
    if (!dir) return NT_STATUS_INVALID_HANDLE;
    uint64_t *iosb = (uint64_t *)(uintptr_t)e;
    if (!iosb) return NT_STATUS_INVALID_PARAMETER;
    if (vsl_nt_syscall_ext_arg(0)) return NT_STATUS_NOT_IMPLEMENTED;   /* Asynchronous=TRUE: pending form */
    const uint32_t filter = (uint32_t)f;
    uint32_t mask = 0;
    if (filter & 0x1u) mask |= IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO;   /* NAME */
    if (filter & 0x2u) mask |= IN_ATTRIB;                                             /* ATTRIBUTES */
    if (filter & 0x4u) mask |= IN_MODIFY | IN_CLOSE_WRITE;                            /* LAST_SET */
    if (filter & 0x8u) mask |= IN_ATTRIB;                                             /* SECURITY (approx) */
    if (!mask) return NT_STATUS_NOT_IMPLEMENTED;
    const int ifd = inotify_init1(IN_CLOEXEC);
    if (ifd < 0) return NT_STATUS_UNSUCCESSFUL;
    if (inotify_add_watch(ifd, dir, mask) < 0) { close(ifd); return NT_STATUS_UNSUCCESSFUL; }
    char evbuf[4096];
    ssize_t nrd;
    do { nrd = read(ifd, evbuf, sizeof(evbuf)); } while (nrd < 0 && errno == EINTR);
    close(ifd);
    if (nrd < 0) return NT_STATUS_UNSUCCESSFUL;
    const int enum_dir = (filter == 0x4u) && (!vsl_nt_syscall_ext_arg(1) || vsl_nt_syscall_ext_arg(2) == 0);
    iosb[0] = enum_dir ? 0x0000010CL : NT_STATUS_SUCCESS;
    iosb[1] = 0;
    return (int64_t) iosb[0];
}

/* NtNotifyChangeMultipleKeys (119) -- SYNCHRONOUS form, multi-watch inotify.
 * Bridge mapping: a=MasterKey b=Count c=SubordinateObjects[] d=Event
 * e=ApcRoutine f=ApcContext; ext[0]=IoStatusBlock ext[1]=CompletionFilter
 * ext[2]=WatchTree. Buffer/BufferSize/Asynchronous (args 10-12) are beyond
 * the bridge stash: sync completion is assumed (Event/APC ignored per spec
 * for Asynchronous=FALSE), buffer treated as NULL (LAST_SET-only watches
 * therefore complete STATUS_NOTIFY_ENUM_DIR per the NtDoc owned-watch rule).
 * OBJECT_ATTRIBUTES parsed at the real x64 layout (Length, RootDirectory,
 * ObjectName{Length,MaximumLength,Buffer}); relative names resolve under
 * the root handle's key dir. WatchTree!=0: NOT_IMPLEMENTED (not modeled). */
int64_t vsl_nt_notify_change_multiple_keys(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)d; (void)e; (void)f;   /* Event/ApcRoutine/ApcContext: ignored in sync form */
    uint64_t *iosb = (uint64_t *)(uintptr_t) vsl_nt_syscall_ext_arg(0);
    if (!iosb) return NT_STATUS_INVALID_PARAMETER;
    const uint32_t filter = (uint32_t) vsl_nt_syscall_ext_arg(1);
    if (vsl_nt_syscall_ext_arg(2)) return NT_STATUS_NOT_IMPLEMENTED;   /* WatchTree */
    uint32_t mask = 0;
    if (filter & 0x1u) mask |= IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO;
    if (filter & 0x2u) mask |= IN_ATTRIB;
    if (filter & 0x4u) mask |= IN_MODIFY | IN_CLOSE_WRITE;
    if (filter & 0x8u) mask |= IN_ATTRIB;
    if (!mask) return NT_STATUS_NOT_IMPLEMENTED;
    uint64_t mdata = 0;
    if (vsl_nt_handle_to_data(g_nt_ctx, (uint32_t)a, &mdata) != 0 || !mdata)
        return NT_STATUS_INVALID_HANDLE;
    const int ifd = inotify_init1(IN_CLOEXEC);
    if (ifd < 0) return NT_STATUS_UNSUCCESSFUL;
    char (*dirs)[512] = NULL;
    const uint32_t count = (uint32_t)b;
    dirs = (char (*)[512]) calloc(count + 1, sizeof(*dirs));
    if (!dirs) { close(ifd); return NT_STATUS_UNSUCCESSFUL; }
    snprintf(dirs[0], sizeof(dirs[0]), "%s", (const char *)(uintptr_t)mdata);
    int ndirs = 1, bad = 0;
    const uint8_t *subs = (const uint8_t *)(uintptr_t)c;
    for (uint32_t i = 0; i < count && !bad; ++i) {
        const uint8_t *oa = subs + (size_t) i * 48;   /* x64 OBJECT_ATTRIBUTES */
        const uint64_t root = *(const uint64_t *)(oa + 8);
        const uint64_t namep = *(const uint64_t *)(oa + 16);
        char base[512];
        base[0] = '\0';
        if (root) {
            uint64_t rd = 0;
            if (vsl_nt_handle_to_data(g_nt_ctx, (uint32_t)root, &rd) != 0 || !rd) { bad = 1; break; }
            snprintf(base, sizeof(base), "%s", (const char *)(uintptr_t)rd);
        }
        if (namep) {
            const uint16_t *us = (const uint16_t *)(uintptr_t)namep;   /* UNICODE_STRING */
            const uint16_t slen = us[0];
            const uint16_t *wbuf = *(const uint16_t *const *)(us + 4);   /* Buffer at +8 bytes */
            char rel[256];
            size_t rn = 0;
            if (wbuf) for (uint16_t k = 0; k + 1 < slen && rn + 1 < sizeof(rel); k += 2) {
                const uint16_t wc = wbuf[k / 2];
                rel[rn++] = (wc == '\\') ? '/' : (char) wc;
            }
            rel[rn] = '\0';
            if (base[0]) snprintf(dirs[ndirs], sizeof(dirs[0]), "%s/%s", base, rel);
            else snprintf(dirs[ndirs], sizeof(dirs[0]), "%s", rel);
        } else {
            snprintf(dirs[ndirs], sizeof(dirs[0]), "%s", base[0] ? base : (const char *)(uintptr_t)mdata);
        }
        ++ndirs;
    }
    for (int i = 0; i < ndirs && !bad; ++i)
        if (inotify_add_watch(ifd, dirs[i], mask) < 0) { bad = 1; if (getenv("IN2_NOTIFY_DBG")) fprintf(stderr, "NCMULTI add_watch fail dir=%s errno=%d\n", dirs[i], errno); }
    free(dirs);
    if (bad) { close(ifd); if (getenv("IN2_NOTIFY_DBG")) fprintf(stderr, "NCMULTI bad ndirs=%d count=%u\n", ndirs, count); return NT_STATUS_INVALID_HANDLE; }
    char evbuf[4096];
    ssize_t nrd;
    do { nrd = read(ifd, evbuf, sizeof(evbuf)); } while (nrd < 0 && errno == EINTR);
    close(ifd);
    if (nrd < 0) return NT_STATUS_UNSUCCESSFUL;
    const int enum_dir = (filter == 0x4u);   /* buffer unreachable via bridge: treated NULL/0 */
    iosb[0] = enum_dir ? 0x0000010CL : NT_STATUS_SUCCESS;
    iosb[1] = 0;
    return (int64_t) iosb[0];
}
/* 290: NtCreateKeyedEvent (4) -- real keyed event, backed by wubu_ntsync.
 * SteamOS's ntsync take: an exact key matches one release to one waiter on that
 * key (the old eventfd mapping ignored the key and was a bare counter). */
int64_t vsl_nt_create_keyed_event(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    if(!a) return NT_STATUS_INVALID_PARAMETER;
    wubu_ntsync_t *ke = wubu_ntsync_create();
    if(!ke) return NT_STATUS_NO_MEMORY;
    uint32_t h = vsl_nt_allocate_handle(g_nt_ctx, -1, 0, NT_OBJECT_TYPE_KEYED_EVENT);
    if(h == 0) { wubu_ntsync_destroy(ke); return NT_STATUS_UNSUCCESSFUL; }
    for(int i=0;i<4096;i++)
        if(g_nt_ctx->handle_table[i].valid && g_nt_ctx->handle_table[i].nt_handle == h) {
            g_nt_ctx->handle_table[i].data = (uint64_t)(uintptr_t)ke;
            break;
        }
    *(uint32_t*)a = h;
    return NT_STATUS_SUCCESS;
}
/* 291: NtOpenKeyedEvent (3) -- an independent keyed event for this world. */
int64_t vsl_nt_open_keyed_event(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)b;(void)c;(void)d;(void)e;(void)f;
    if(!a) return NT_STATUS_INVALID_PARAMETER;
    wubu_ntsync_t *ke = wubu_ntsync_create();
    if(!ke) return NT_STATUS_NO_MEMORY;
    uint32_t h = vsl_nt_allocate_handle(g_nt_ctx, -1, 0, NT_OBJECT_TYPE_KEYED_EVENT);
    if(h == 0) { wubu_ntsync_destroy(ke); return NT_STATUS_UNSUCCESSFUL; }
    for(int i=0;i<4096;i++)
        if(g_nt_ctx->handle_table[i].valid && g_nt_ctx->handle_table[i].nt_handle == h) {
            g_nt_ctx->handle_table[i].data = (uint64_t)(uintptr_t)ke;
            break;
        }
    *(uint32_t*)a = h;
    return NT_STATUS_SUCCESS;
}
/* NT relative timeout (100ns, 0 = infinite, -1 = poll) -> wubu_ntsync ms. */
static void vsl_nt_keyed_tmo(uint64_t ns, int64_t *out_ms) {
    if(ns == (uint64_t)-1) { *out_ms = 0; return; }   /* poll */
    if(ns == 0)            { *out_ms = -1; return; }  /* infinite */
    *out_ms = (int64_t)(ns / 1000000);
    if(*out_ms < 1) *out_ms = 1;
}
/* 292: NtReleaseKeyedEvent (4) -- signal exactly the waiters on `key` (b). */
int64_t vsl_nt_release_keyed_event(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)e;(void)f;
    uint64_t data = 0;
    if(vsl_nt_handle_to_data(g_nt_ctx, (uint32_t)a, &data) != 0) return NT_STATUS_INVALID_HANDLE;
    wubu_ntsync_t *ke = (wubu_ntsync_t*)(uintptr_t)data;
    if(!ke) return NT_STATUS_INVALID_HANDLE;
    int64_t ms; vsl_nt_keyed_tmo(d, &ms);
    int rc = wubu_ntsync_release(ke, b, c ? 1 : 0, ms);
    if(rc == WUBU_NTSYNC_OK) return NT_STATUS_SUCCESS;
    if(rc == WUBU_NTSYNC_TIMEOUT) return NT_STATUS_TIMEOUT;
    return NT_STATUS_UNSUCCESSFUL;
}
/* 293: NtWaitForKeyedEvent (4) -- consume a release held on `key` (b) or block. */
int64_t vsl_nt_wait_for_keyed_event(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)c;(void)e;(void)f;
    uint64_t data = 0;
    if(vsl_nt_handle_to_data(g_nt_ctx, (uint32_t)a, &data) != 0) return NT_STATUS_INVALID_HANDLE;
    wubu_ntsync_t *ke = (wubu_ntsync_t*)(uintptr_t)data;
    if(!ke) return NT_STATUS_INVALID_HANDLE;
    int64_t ms; vsl_nt_keyed_tmo(d, &ms);
    int rc = wubu_ntsync_wait(ke, b, ms);
    if(rc == WUBU_NTSYNC_OK) return NT_STATUS_SUCCESS;
    if(rc == WUBU_NTSYNC_TIMEOUT) return NT_STATUS_TIMEOUT;
    return NT_STATUS_UNSUCCESSFUL;
}


/* Register all misc handlers into the global dispatch table. */
/* 188 slot: same syscall as io.c's 184 (ReactOS 0-based SSN 187 ->
 * 1-based dispatch 188). Delegates to the one real implementation.
 * Was: a GNU nested-function stub inside the register function
 * below that discarded everything and returned SUCCESS. */
int64_t vsl_nt_query_volume_information_file(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t); /* io.c */
static int64_t vsl_nt_query_volume_information_file_188(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    return vsl_nt_query_volume_information_file(a, b, c, d, e, f);
}

/* 279: NtVdmControl -- NTVDM subsystem control; no DOS VM exists in
 * this bridge. Was: nested-function no-op returning SUCCESS. */
int64_t vsl_nt_vdm_control(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;
    return NT_STATUS_NOT_IMPLEMENTED;
}

void vsl_nt_misc_register(vsl_syscall_fn_t *tbl, int size) {
    (void)size;
    /* Boot/driver entries */
    tbl[10-1] = vsl_nt_add_boot_entry;
    tbl[11-1] = vsl_nt_add_driver_entry;
    tbl[64-1] = vsl_nt_delete_boot_entry;
    tbl[65-1] = vsl_nt_delete_driver_entry;
    tbl[115-1] = vsl_nt_modify_boot_entry;
    tbl[116-1] = vsl_nt_modify_driver_entry;
    tbl[74-1] = vsl_nt_enumerate_boot_entries;
    tbl[75-1] = vsl_nt_enumerate_driver_entries;
    tbl[147-1] = vsl_nt_query_boot_entry_order;
    tbl[148-1] = vsl_nt_query_boot_options;
    tbl[220-1] = vsl_nt_set_boot_entry_order;
    tbl[221-1] = vsl_nt_set_boot_options;
    tbl[154-1] = vsl_nt_query_driver_entry_order;
    tbl[227-1] = vsl_nt_set_driver_entry_order;
    /* Driver load/unload */
    tbl[102-1] = vsl_nt_load_driver;
    tbl[272-1] = vsl_nt_unload_driver;
    /* Registry hive load/unload/save/merge/rename/lock */
    tbl[104-1] = vsl_nt_load_key2;
    tbl[105-1] = vsl_nt_load_key_ex;
    tbl[274-1] = vsl_nt_unload_key2;
    tbl[275-1] = vsl_nt_unload_key_ex;
    tbl[217-1] = vsl_nt_save_key_ex;
    tbl[218-1] = vsl_nt_save_merged_keys;
    tbl[201-1] = vsl_nt_rename_key;
    tbl[108-1] = vsl_nt_lock_registry_key;
    tbl[107-1] = vsl_nt_lock_product_activation_keys;
    tbl[33-1] = vsl_nt_compress_key;
    /* Object manager */
    tbl[110-1] = vsl_nt_make_permanent_object;
    tbl[173-1] = vsl_nt_query_open_sub_keys_ex;
    /* Debug */
    tbl[36-1] = vsl_nt_create_debug_object;
    tbl[60-1] = vsl_nt_debug_active_process;
    tbl[61-1] = vsl_nt_debug_continue;
    tbl[200-1] = vsl_nt_remove_process_debug;
    tbl[280-1] = vsl_nt_wait_for_debug_event;
    tbl[233-1] = vsl_nt_set_information_debug_object;
    tbl[149-1] = vsl_nt_query_debug_filter_state;
    tbl[223-1] = vsl_nt_set_debug_filter_state;
    tbl[265-1] = vsl_nt_system_debug_control;
    /* Locale/language */
    tbl[150-1] = vsl_nt_query_default_locale;
    tbl[225-1] = vsl_nt_set_default_locale;
    tbl[151-1] = vsl_nt_query_default_ui_language;
    tbl[226-1] = vsl_nt_set_default_ui_language;
    tbl[165-1] = vsl_nt_query_install_ui_language;
    tbl[402-1] = vsl_nt_query_default_ui_language;   /* ghost high ordinal */
    tbl[403-1] = vsl_nt_query_install_ui_language;   /* ghost high ordinal */
    /* 408 is NtSetCachedSigningLevel (vsl_nt_misc_w11.c). A ghost alias here
     * overwrote it, so the signing-level cache was never populated and every
     * read-back answered "not cached". */
    /* System environment */
    tbl[180-1] = vsl_nt_query_system_environment_value;
    tbl[181-1] = vsl_nt_query_system_environment_value_ex;
    tbl[248-1] = vsl_nt_set_system_environment_value;
    tbl[249-1] = vsl_nt_set_system_environment_value_ex;
    tbl[77-1] = vsl_nt_enumerate_system_environment_values_ex;
    /* System info/time/power */
    tbl[250-1] = vsl_nt_set_system_information;
    tbl[252-1] = vsl_nt_set_system_time;
    tbl[259-1] = vsl_nt_shutdown_system;
    tbl[251-1] = vsl_nt_set_system_power_state;
    tbl[98-1] = vsl_nt_initiate_power_action;
    tbl[140-1] = vsl_nt_power_information;
    tbl[91-1] = vsl_nt_get_device_power_state;
    tbl[24-1] = vsl_nt_cancel_device_wakeup_request;
    tbl[207-1] = vsl_nt_request_device_wakeup;
    tbl[210-1] = vsl_nt_request_wakeup_latency;
    tbl[100-1] = vsl_nt_is_system_resume_automatic;
    tbl[139-1] = vsl_nt_plug_play_control;
    tbl[92-1] = vsl_nt_get_plug_play_event;
    tbl[48-1] = vsl_nt_create_paging_file;
    /* Misc accept-and-succeed with real semantics */
    tbl[20-1] = vsl_nt_apphelp_cache_control;
    tbl[23-1] = vsl_nt_callback_return;
    tbl[35-1] = vsl_nt_continue;
    tbl[52-1] = vsl_nt_create_profile;
    tbl[261-1] = vsl_nt_start_profile;
    tbl[262-1] = vsl_nt_stop_profile;
    tbl[166-1] = vsl_nt_query_interval_profile;
    tbl[241-1] = vsl_nt_set_interval_profile;
    tbl[269-1] = vsl_nt_test_alert;
    tbl[270-1] = vsl_nt_trace_event;
    tbl[271-1] = vsl_nt_translate_file_path;
    /* Thread context */
    tbl[90-1] = vsl_nt_get_context_thread;
    tbl[222-1] = vsl_nt_set_context_thread;
    tbl[190-1] = vsl_nt_raise_exception;
    tbl[191-1] = vsl_nt_raise_hard_error;
    tbl[224-1] = vsl_nt_set_default_hard_error_port;
    /* Event helpers */
    tbl[230-1] = vsl_nt_set_event_boost_priority;
    tbl[260-1] = vsl_nt_signal_and_wait_for_single_object;
    /* Misc */
    tbl[295-1] = vsl_nt_get_current_processor_number;
    tbl[294-1] = vsl_nt_query_port_information_process;
    tbl[296-1] = vsl_nt_wait_for_multiple_objects32;
    tbl[189-1] = vsl_nt_queue_apc_thread;
    tbl[196-1] = vsl_nt_register_thread_terminate_port;
    tbl[93-1] = vsl_nt_get_write_watch;
    tbl[212-1] = vsl_nt_reset_write_watch;
    tbl[112-1] = vsl_nt_map_user_physical_pages;
    tbl[113-1] = vsl_nt_map_user_physical_pages_scatter;
    tbl[243-1] = vsl_nt_set_ldt_entries;
    /* Event pairs */
    tbl[231-1] = vsl_nt_set_high_event_pair;
    tbl[244-1] = vsl_nt_set_low_event_pair;
    tbl[232-1] = vsl_nt_set_high_wait_low_event_pair;
    tbl[245-1] = vsl_nt_set_low_wait_high_event_pair;
    tbl[284-1] = vsl_nt_wait_low_event_pair;
    /* EA / quota */
    tbl[155-1] = vsl_nt_query_ea_file;
    tbl[228-1] = vsl_nt_set_ea_file;
    tbl[175-1] = vsl_nt_query_quota_information_file;
    tbl[246-1] = vsl_nt_set_quota_information_file;
    /* Scatter/gather IO */
    tbl[193-1] = vsl_nt_read_file_scatter;
    tbl[286-1] = vsl_nt_write_file_gather;
    /* Port/token info */
    tbl[161-1] = vsl_nt_query_information_port;
    /* LPC */
    tbl[204-1] = vsl_nt_reply_wait_receive_port;
    tbl[205-1] = vsl_nt_reply_wait_receive_port_ex;
    tbl[206-1] = vsl_nt_reply_wait_reply_port;
    /* 188: NtQueryVolumeInformationFile -- delegate defined above
     * (second slot; ReactOS SSN 187 -> dispatch 188). */

/* LPC (canonical ReactOS ordinals; registered once above at 204/205/206) */
tbl[208-1] = vsl_nt_request_port;
tbl[194-1] = vsl_nt_read_request_data;
tbl[287-1] = vsl_nt_write_request_data;
tbl[219-1] = vsl_nt_secure_connect_port;
/* Notify change */
tbl[117-1] = vsl_nt_notify_change_directory_file;
tbl[118-1] = vsl_nt_notify_change_key;
tbl[119-1] = vsl_nt_notify_change_multiple_keys;
/* Keyed events */
tbl[290-1] = vsl_nt_create_keyed_event;
tbl[291-1] = vsl_nt_open_keyed_event;
tbl[292-1] = vsl_nt_release_keyed_event;
tbl[293-1] = vsl_nt_wait_for_keyed_event;
/* Final two */
tbl[188-1] = vsl_nt_query_volume_information_file_188;
tbl[279-1] = vsl_nt_vdm_control;
}
