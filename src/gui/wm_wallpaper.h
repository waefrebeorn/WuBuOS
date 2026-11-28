/* wm_wallpaper.h -- the composed wallpaper layer, cached.
 *
 * Composing the wallpaper (image crop + theme background) cost ~3.1 ms of a 3.24 ms frame at
 * 1024x768 because the FILL/STRETCH paths ran two integer divisions and a vbe_set_pixel per pixel.
 * The layer only changes when the user changes it, so it is cached and blitted; every input that can
 * alter the layer is part of the key.
 */
#ifndef WM_WALLPAPER_H
#define WM_WALLPAPER_H

#include <stdint.h>

/* True when the cache matches the current wallpaper, size, taskbar height, mode and theme colour
 * AND no partial clip is active (a snapshot must be of the whole layer). */
int  wm_wallpaper_cache_hit(int fb_w, int fb_h, int task_h);

/* Blit the cached layer onto the current render target. Honours the clip: only the clipped span is
 * copied, because rewriting the whole layer is how a scissored repaint corrupts the frame. */
void wm_wallpaper_cache_blit(int fb_w, int fb_h);

/* Capture the current render target as the cached layer (no-op under a partial clip). */
void wm_wallpaper_cache_store(int fb_w, int fb_h, int task_h);

#endif
