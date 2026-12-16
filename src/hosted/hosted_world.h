/*
 * hosted_world.h -- the HOSTED world provider (what a hosted session knows
 * about the display it presents).
 *
 * The bare-metal kernel fills the world snapshot from its drivers (PCI MMIO,
 * ACPI, DRM/KMS). A hosted session has no bus: it runs as a process on a host
 * display, and the only display facts it TRULY knows are the surface it draws
 * into and the host screen's geometry. This module is the provider that
 * installs those facts into wubu_world_snapshot() at startup -- and reports
 * "not reported" (0) for everything else, because a hosted session does not
 * know them and must not invent them.
 *
 * C11.
 */
#ifndef HOSTED_WORLD_H
#define HOSTED_WORLD_H

/* Install the hosted world provider at session startup: initialise + sample
 * the world bridge, then publish the display the session ACTUALLY presents --
 * the draw surface (row stride + height from vbe_draw_surface), falling back
 * to the X11/desktop size when there is no surface yet. Connector, VRAM and
 * refresh are not exposed by a hosted session and stay 0 ("not reported").
 * Never fabricates a value. */
void hosted_world_install(void);

/* Re-publish after the surface changes (resize, render-target retarget):
 * re-reads vbe_draw_surface and updates the snapshot. Same no-fabrication
 * contract as hosted_world_install(). */
void hosted_world_refresh(void);

#endif /* HOSTED_WORLD_H */