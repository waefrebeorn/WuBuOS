/* wubu_media_ffmpeg.h -- decode any format ffmpeg understands, by linking libavcodec.
 *
 * WHY THIS EXISTS: WuBuOS has its own MP3 container/side-info/Huffman decoder (SLERM-2007, stages 1-2b)
 * but no requantisation, IMDCT or polyphase synthesis, so it produces no audio. Rather than pretend
 * otherwise, this module gives the tree a decode path that actually works for every format ffmpeg
 * supports, while our own decoders stay the no-dependency path and the second opinion.
 *
 * IT IS A LIBRARY IMPORT, NOT A SUBPROCESS: libavformat/libavcodec/libswresample are linked through
 * pkg-config (ffmpeg 6.1.1 / libavcodec 60.31.102 on this host). The contract below is deliberately
 * format-level -- samples, rate, channels -- so callers never see an AVPacket and the implementation
 * could be swapped without touching them.
 *
 * COST, STATED UP FRONT: linking ffmpeg makes the hosted binary depend on the system ffmpeg sonames.
 * That is fine for the hosted product and unacceptable for a bare-metal WuBuOS image; the bare-metal
 * path keeps using our own decoders. Keep that boundary where it is.
 */
#ifndef WUBU_MEDIA_FFMPEG_H
#define WUBU_MEDIA_FFMPEG_H

#include <stddef.h>
#include <stdint.h>

#include "wubu_wav.h"

enum {
    WUBU_MEDIA_OK           =  0,
    WUBU_MEDIA_ARGS         = -1,   /* null path/out/info */
    WUBU_MEDIA_TOOL_MISSING = -2,   /* libavcodec was not linked: a build problem, not a runtime one */
    WUBU_MEDIA_TOOL_FAILED  = -3,   /* could not open or decode the input */
    WUBU_MEDIA_WAV          = -4,   /* no audio stream, or the decode produced no frames */
    WUBU_MEDIA_NOMEM        = -5,
    WUBU_MEDIA_TOO_BIG      = -6    /* output exceeded the cap; refusing to buffer unbounded data */
};

#define WUBU_MEDIA_MAX_BYTES (256u * 1024u * 1024u)

/* Decode the first audio stream to interleaved floats in [-1, 1].
 * The returned buffer is malloc'd and owned by the caller; free it with wubu_media_free.
 * `info` describes rate, channels and frame count. */
int wubu_media_decode_audio(const char *path, float **out, WubuWav *info, int *err);

/* Free what wubu_media_decode_audio returned. Safe on a zeroed pointer. */
void wubu_media_free(float **out);

/* 1 when the import is available. With a linked library this is always 1; the function exists so a gate
 * can state the fact instead of assuming it. */
int wubu_media_available(void);

/* Human-readable reason for a WUBU_MEDIA_* code. */
const char *wubu_media_reason(int err);

#endif /* WUBU_MEDIA_FFMPEG_H */
