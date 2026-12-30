#include "vsl_nt_sync_internal.h"

/* vsl_nt_sync.c -- NT transliteration Batch 6 registration facade.
 * Handlers live in per-concern leaves: vsl_nt_sync_wait.c,
 * vsl_nt_sync_object.c, vsl_nt_sync_thread.c, vsl_nt_sync_sys.c. */

void vsl_nt_sync_register(vsl_syscall_fn_t *tbl, int size) {
    (void)size;
    tbl[46-1] = vsl_nt_create_mutant;
    tbl[54-1] = vsl_nt_create_semaphore;
    tbl[72-1] = vsl_nt_duplicate_object;
    tbl[120-1] = vsl_nt_open_directory_object;
    tbl[127-1] = vsl_nt_open_mutant;
    tbl[133-1] = vsl_nt_open_semaphore;
    tbl[135-1] = vsl_nt_open_thread;
    tbl[162-1] = vsl_nt_query_information_process;
    tbl[179-1] = vsl_nt_query_symbolic_link_object;
    tbl[197-1] = vsl_nt_release_mutant;
    tbl[198-1] = vsl_nt_release_semaphore;
    tbl[215-1] = vsl_nt_resume_thread;
    tbl[281-1] = vsl_nt_wait_for_multiple_objects;
    tbl[282-1] = vsl_nt_wait_for_single_object;
    /* Batch 10: sync queries + execution-state hints */
    tbl[156-1] = vsl_nt_query_event;
    tbl[170-1] = vsl_nt_query_mutant;
    tbl[178-1] = vsl_nt_query_semaphore;
    tbl[237-1] = vsl_nt_set_information_object;
    tbl[253-1] = vsl_nt_set_thread_execution_state;
    tbl[255-1] = vsl_nt_set_timer_resolution;
}
