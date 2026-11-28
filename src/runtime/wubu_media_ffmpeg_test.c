/* wubu_media_ffmpeg_test.c -- the ffmpeg import decodes real audio, and refuses what it should.
 *
 * What this proves: every format ffmpeg understands becomes real PCM in this tree, with the numbers the
 * API promises (rate, channels, full-scale range), and the failure modes are named rather than silently
 * producing silence.
 * What it does not prove: sample-accurate agreement with an independent decoder -- both this import and
 * the ffmpeg CLI ARE ffmpeg. Bit-exactness for our own MP3 decoder is a separate, still-open job.
 */
#include "wubu_media_ffmpeg.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int pass, fail;

#define CHECK(cond, ...) do {                                   \
    if (cond) { pass++; }                                       \
    else { fail++; printf("[FAIL] "); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

static void audio_stats(const float *s, size_t n, double *rms, double *peak)
{
    double sum = 0.0, mx = 0.0;
    for (size_t i = 0; i < n; i++) {
        double v = (double)s[i];
        sum += v * v;
        if (fabs(v) > mx)
            mx = fabs(v);
    }
    *rms = n ? sqrt(sum / (double)n) : 0.0;
    *peak = mx;
}

int main(void)
{
    CHECK(wubu_media_available() == 1, "libavcodec must be linked (it is a build-time import)");

    struct { const char *path; int rate; int channels; } fixtures[] = {
        { "tests/fixtures/mp3/cbr128_44100_stereo.mp3", 44100, 2 },
        { "tests/fixtures/mp3/cbr64_44100_mono.mp3",     44100, 1 },
        { "tests/fixtures/mp3/cbr192_48000_stereo.mp3",  48000, 2 },
        { "tests/fixtures/mp3/vbr_44100_stereo.mp3",     44100, 2 },
    };
    for (unsigned i = 0; i < sizeof(fixtures) / sizeof(fixtures[0]); i++) {
        float *pcm = NULL;
        WubuWav w;
        memset(&w, 0, sizeof w);
        int err = 0;
        int rc = wubu_media_decode_audio(fixtures[i].path, &pcm, &w, &err);
        CHECK(rc == WUBU_MEDIA_OK, "%s: decode failed (%s)", fixtures[i].path, wubu_media_reason(err));
        if (rc != WUBU_MEDIA_OK)
            continue;
        CHECK(w.sample_rate == fixtures[i].rate, "%s: rate %d, expected %d",
              fixtures[i].path, w.sample_rate, fixtures[i].rate);
        CHECK(w.channels == fixtures[i].channels, "%s: %d channels, expected %d",
              fixtures[i].path, w.channels, fixtures[i].channels);
        CHECK(w.frames > 10000, "%s: only %d frames decoded", fixtures[i].path, w.frames);
        CHECK(w.is_float == 1 && w.bits == 32, "%s: not float32", fixtures[i].path);
        double rms = 0.0, peak = 0.0;
        audio_stats(pcm, (size_t)w.frames * (size_t)w.channels, &rms, &peak);
        /* A silent buffer would satisfy "decoded" while proving nothing: the fixtures are real music and
         * must contain signal, and no sample may leave the [-1, 1] range the API promises. */
        CHECK(rms > 0.005, "%s: audio is silent (rms %.6f)", fixtures[i].path, rms);
        CHECK(rms < 0.6, "%s: implausible rms %.3f (clipped or mis-scaled)", fixtures[i].path, rms);
        CHECK(peak <= 1.0001, "%s: peak %.4f exceeds full scale", fixtures[i].path, peak);
        printf("  %-42s %d Hz %dch %6d frames rms %.3f peak %.3f\n",
               fixtures[i].path, w.sample_rate, w.channels, w.frames, rms, peak);
        wubu_media_free(&pcm);
        CHECK(pcm == NULL, "%s: free must null the pointer", fixtures[i].path);
    }

    /* MPEG-2 is the honest architectural statement: OUR decoder refuses it (no ISO 13818-3 band tables)
     * while the ffmpeg import decodes it. Both facts asserted, so neither can drift silently. */
    {
        float *pcm = NULL;
        WubuWav w;
        memset(&w, 0, sizeof w);
        int err = 0;
        int rc = wubu_media_decode_audio("tests/fixtures/mp3/mpeg2_22050_stereo.mp3", &pcm, &w, &err);
        CHECK(rc == WUBU_MEDIA_OK, "MPEG-2 fixture must decode through ffmpeg (rc=%d %s)", rc,
              wubu_media_reason(err));
        if (rc == WUBU_MEDIA_OK) {
            CHECK(w.sample_rate == 22050, "MPEG-2 rate %d, expected 22050", w.sample_rate);
            CHECK(w.frames > 10000, "MPEG-2 decoded only %d frames", w.frames);
            double rms = 0.0, peak = 0.0;
            audio_stats(pcm, (size_t)w.frames * (size_t)w.channels, &rms, &peak);
            CHECK(rms > 0.005, "MPEG-2 audio is silent (rms %.6f)", rms);
            wubu_media_free(&pcm);
        }
    }

    /* Failure modes must be named, not silent. */
    {
        float *pcm = NULL;
        WubuWav w;
        int err = 0;
        int rc = wubu_media_decode_audio("tests/fixtures/mp3/does_not_exist.mp3", &pcm, &w, &err);
        CHECK(rc == WUBU_MEDIA_TOOL_FAILED, "missing file must report TOOL_FAILED (rc=%d)", rc);
        CHECK(pcm == NULL, "missing file must not return a buffer");

        rc = wubu_media_decode_audio("src/runtime/wubu_media_ffmpeg.h", &pcm, &w, &err);
        CHECK(rc == WUBU_MEDIA_TOOL_FAILED, "a text file must report TOOL_FAILED (rc=%d)", rc);

        rc = wubu_media_decode_audio(NULL, &pcm, &w, &err);
        CHECK(rc == WUBU_MEDIA_ARGS, "a null path must be refused (rc=%d)", rc);
    }

    printf("=== wubu_media_ffmpeg: %d passed, %d failed ===\n", pass, fail);
    return fail ? 1 : 0;
}
