/* wubu_media_ffmpeg.c -- a real libavcodec import: any format ffmpeg can decode becomes float PCM here.
 *
 * This is the library path, not a subprocess. The dev headers are installed on this host (libavcodec-dev
 * 60.31.102, libavformat 60.16.100, libswresample 4.12.100) and the build links them via pkg-config, so
 * "import ffmpeg" means what it says.
 *
 * Division of labour, stated because it decides what our own decoders are for: ffmpeg owns demuxing and
 * codec internals; this module owns the contract (interleaved float in [-1, 1], rate, channels) so callers
 * never see an AVPacket. Our own MP3/WAV/JPEG/GIF decoders remain the no-dependency path -- this import is
 * what a player uses when the format is not one we wrote yet, and the second opinion when one of ours is
 * suspected of being wrong.
 */
#include "wubu_media_ffmpeg.h"

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int wubu_media_available(void)
{
    /* Linked at build time: if the binary runs at all, the import is present. */
    return 1;
}

const char *wubu_media_reason(int err)
{
    switch (err) {
    case WUBU_MEDIA_OK:           return "ok";
    case WUBU_MEDIA_ARGS:         return "bad argument";
    case WUBU_MEDIA_TOOL_MISSING: return "libavcodec was not linked (build problem, not a runtime one)";
    case WUBU_MEDIA_TOOL_FAILED:  return "ffmpeg could not open or decode the input";
    case WUBU_MEDIA_WAV:          return "no audio stream, or the decoder produced no frames";
    case WUBU_MEDIA_NOMEM:        return "out of memory";
    case WUBU_MEDIA_TOO_BIG:      return "decoded output exceeded the size cap";
    default:                      return "unknown";
    }
}

void wubu_media_free(float **out)
{
    if (out && *out) {
        free(*out);
        *out = NULL;
    }
}

/* Grow-and-append helper for interleaved floats. Returns 0 on success. */
static int append_samples(float **buf, size_t *cap, size_t *len, const float *src, size_t n)
{
    if (*len + n > *cap) {
        size_t ncap = *cap ? *cap : 65536;
        while (ncap < *len + n)
            ncap *= 2;
        if (ncap * sizeof(float) > WUBU_MEDIA_MAX_BYTES) {
            ncap = WUBU_MEDIA_MAX_BYTES / sizeof(float);
            if (*len + n > ncap)
                return -1;
        }
        float *nb = realloc(*buf, ncap * sizeof(float));
        if (!nb)
            return -1;
        *buf = nb;
        *cap = ncap;
    }
    memcpy(*buf + *len, src, n * sizeof(float));
    *len += n;
    return 0;
}

int wubu_media_decode_audio(const char *path, float **out, WubuWav *info, int *err)
{
    if (err)
        *err = WUBU_MEDIA_OK;
    if (!path || !*path || !out || !info) {
        if (err)
            *err = WUBU_MEDIA_ARGS;
        return WUBU_MEDIA_ARGS;
    }
    *out = NULL;

    AVFormatContext *fmt = NULL;
    if (avformat_open_input(&fmt, path, NULL, NULL) < 0) {
        if (err)
            *err = WUBU_MEDIA_TOOL_FAILED;
        return WUBU_MEDIA_TOOL_FAILED;
    }
    if (avformat_find_stream_info(fmt, NULL) < 0) {
        avformat_close_input(&fmt);
        if (err)
            *err = WUBU_MEDIA_TOOL_FAILED;
        return WUBU_MEDIA_TOOL_FAILED;
    }

    int rc = WUBU_MEDIA_OK;
    float *pcm = NULL;
    size_t cap = 0, len = 0;
    AVCodecContext *ctx = NULL;
    SwrContext *swr = NULL;
    AVPacket *pkt = NULL;
    AVFrame *frame = NULL;

    int sidx = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);
    if (sidx < 0) {
        rc = WUBU_MEDIA_WAV;                   /* no audio stream: a real answer, not a crash */
        goto done;
    }

    AVCodecParameters *par = fmt->streams[sidx]->codecpar;
    const AVCodec *dec = avcodec_find_decoder(par->codec_id);
    if (!dec) {
        rc = WUBU_MEDIA_TOOL_FAILED;
        goto done;
    }
    ctx = avcodec_alloc_context3(dec);
    if (!ctx || avcodec_parameters_to_context(ctx, par) < 0 || avcodec_open2(ctx, dec, NULL) < 0) {
        rc = WUBU_MEDIA_TOOL_FAILED;
        goto done;
    }

    /* Resample to what this API promises: interleaved 32-bit float, at the source rate and layout. */
    AVChannelLayout in_layout, out_layout;
    if (par->ch_layout.nb_channels <= 0) {
        rc = WUBU_MEDIA_TOOL_FAILED;
        goto done;
    }
    av_channel_layout_copy(&in_layout, &par->ch_layout);
    av_channel_layout_copy(&out_layout, &par->ch_layout);
    int src_rate = ctx->sample_rate > 0 ? ctx->sample_rate : par->sample_rate;
    if (src_rate <= 0) {
        av_channel_layout_uninit(&in_layout);
        av_channel_layout_uninit(&out_layout);
        rc = WUBU_MEDIA_TOOL_FAILED;
        goto done;
    }
    int sret = swr_alloc_set_opts2(&swr, &out_layout, AV_SAMPLE_FMT_FLT, src_rate,
                                   &in_layout, ctx->sample_fmt, src_rate, 0, NULL);
    av_channel_layout_uninit(&in_layout);
    av_channel_layout_uninit(&out_layout);
    if (sret < 0 || !swr || swr_init(swr) < 0) {
        rc = WUBU_MEDIA_TOOL_FAILED;
        goto done;
    }

    pkt = av_packet_alloc();
    frame = av_frame_alloc();
    if (!pkt || !frame) {
        rc = WUBU_MEDIA_NOMEM;
        goto done;
    }

    int channels = par->ch_layout.nb_channels;
    for (;;) {
        int r = av_read_frame(fmt, pkt);
        if (r < 0)
            break;                             /* EOF (or a damaged tail): keep what decoded */
        if (pkt->stream_index != sidx) {
            av_packet_unref(pkt);
            continue;
        }
        if (avcodec_send_packet(ctx, pkt) < 0) {
            av_packet_unref(pkt);
            break;
        }
        av_packet_unref(pkt);
        for (;;) {
            int fr = avcodec_receive_frame(ctx, frame);
            if (fr == AVERROR(EAGAIN) || fr == AVERROR_EOF)
                break;
            if (fr < 0) {
                rc = WUBU_MEDIA_TOOL_FAILED;
                goto done;
            }
            float tmp[4096 * 8];
            uint8_t *dst = (uint8_t *)tmp;
            int got = swr_convert(swr, &dst, 4096, (const uint8_t **)frame->extended_data,
                                  frame->nb_samples);
            if (got < 0) {
                rc = WUBU_MEDIA_TOOL_FAILED;
                goto done;
            }
            if (got > 0 && append_samples(&pcm, &cap, &len, tmp, (size_t)got * (size_t)channels) != 0) {
                rc = WUBU_MEDIA_TOO_BIG;
                goto done;
            }
            av_frame_unref(frame);
        }
    }

    /* Flush the resampler: a few samples can still be buffered. */
    for (;;) {
        float tmp[4096 * 8];
        uint8_t *dst = (uint8_t *)tmp;
        int got = swr_convert(swr, &dst, 4096, NULL, 0);
        if (got <= 0)
            break;
        if (append_samples(&pcm, &cap, &len, tmp, (size_t)got * (size_t)channels) != 0) {
            rc = WUBU_MEDIA_TOO_BIG;
            goto done;
        }
    }

    if (len == 0) {
        rc = WUBU_MEDIA_WAV;                   /* decoded to nothing: an honest failure, not silence */
        goto done;
    }
    info->channels = channels;
    info->sample_rate = src_rate;
    info->bits = 32;
    info->is_float = 1;
    info->frames = (int)(len / (size_t)channels);
    *out = pcm;
    pcm = NULL;

done:
    if (pcm)
        free(pcm);
    if (frame)
        av_frame_free(&frame);
    if (pkt)
        av_packet_free(&pkt);
    if (swr)
        swr_free(&swr);
    if (ctx)
        avcodec_free_context(&ctx);
    avformat_close_input(&fmt);
    if (rc != WUBU_MEDIA_OK && err)
        *err = rc;
    return rc;
}
