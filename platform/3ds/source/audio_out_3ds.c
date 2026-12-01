/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * NDSP audio output — 3DS implementation of the audio_port.h interface
 * (the original JVPPBPort used the SDL queue; here it is the DSP via NDSP).
 *
 * Model: a RING of buffers on LINEAR HEAP (the DSP reads physical memory — a
 * trap already paid on the GX side with the .bss, see presenter_3ds.c:
 * we NEVER give the DSP a codebin pointer). Each push COPIES the
 * audio into it (the audio.c mixer reuses its buffer every tick).
 *
 * The mixer runs at the engine's NATIVE rate (~gSoundInfo.pcmFreq, ~13379 Hz;
 * one game tick produces gSoundInfo.pcmSamplesPerVBlank samples). The channel
 * playback rate is set to that rate and nudged by drift correction (±0.25%
 * per refill, ±1% total — see CorrectDrift), so the NDSP resamples the
 * native-rate stream to 48 kHz. Queue depth target is 3 buffers (2-3).
 */
#include <3ds.h>
#include <string.h>

#include "audio_port.h"
#include "gba/m4a_internal.h"

extern struct SoundInfo gSoundInfo;

#define RING 8            /* > queue target (3) + drift headroom */
#define SLOT_FRAMES 1024   /* > native frames per tick (pcmSamplesPerVBlank) */
#define CHN 0

/* Drift correction constants (emerald-3ds pattern): one buffer of error is
 * a quarter of a percent, capped at ±1% total. */
#define CTR_AUDIO_TRIM      0.0025f
#define CTR_AUDIO_TRIM_MAX  0.0100f
#define CTR_AUDIO_TARGET_DEPTH 3

static ndspWaveBuf sWb[RING];
static s16 *sPcm;           /* linearAlloc: RING × SLOT stereo s16 */
static unsigned sPushed;    /* frames pushed since init */
static float sRate;        /* engine native sample rate (pcmFreq) */
static int sReady;
static bool gAudioOutInit;  /* init succeeded (ndspInit, hardware present) */

static int SlotFree(const ndspWaveBuf *b)
{
    return b->status == NDSP_WBUF_FREE || b->status == NDSP_WBUF_DONE;
}

bool PortAudioOutput_Init(void)
{
    gAudioOutInit = false;
    if (R_FAILED(ndspInit()))
        return false;  /* hardware absent: the game keeps running silent */
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspSetMasterVol(1.0f);
    ndspChnReset(CHN);
    ndspChnSetFormat(CHN, NDSP_FORMAT_STEREO_PCM16);
    ndspChnSetRate(CHN, (float)gSoundInfo.pcmFreq);
    ndspChnSetInterp(CHN, NDSP_INTERP_POLYPHASE);
    /* Defensive parity with the reference: front-channel mix is unity. */
    ndspChnSetMix(CHN, (float[12]){1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f,
                                         0.0f, 0.0f, 0.0f, 0.0f, 0.0f});
    sPcm = (s16 *)linearAlloc(RING * SLOT_FRAMES * 2 * sizeof(s16));
    if (!sPcm)
        return false;
    memset(sWb, 0, sizeof(sWb));
    sRate = (float)gSoundInfo.pcmFreq;
    sReady = 1;
    gAudioOutInit = true;
    return true;
}

bool PortAudioOutput_Ready(void)
{
    return gAudioOutInit && sReady;
}

void PortAudioOutput_Exit(void)
{
    if (!PortAudioOutput_Ready())
        return;
    /* emerald-3ds parity: stop DSP DMA on the channel before ndspExit(). */
    ndspChnWaveBufClear(CHN);
    ndspExit();
    if (sPcm)
        linearFree(sPcm); /* was leaked (only NULLed) on every exit */
    sPcm = NULL;
    sReady = 0;
    gAudioOutInit = false;
}

int PortAudioOutput_QueuedFrames(void)
{
    if (!sReady)
        return 0;
    return (int)(sPushed - ndspChnGetSamplePos(CHN));
}

/* Pull the playback rate towards the queue depth we want. One refill of the
 * queue is a quarter of a percent, which is about four cents of pitch: below
 * what anyone can hear, and enough to absorb the refresh-rate mismatch.
 */
static void CorrectDrift(void)
{
    float trim = ((float)PortAudioOutput_QueuedFrames() -
                  (float)CTR_AUDIO_TARGET_DEPTH) * CTR_AUDIO_TRIM;

    if (trim > CTR_AUDIO_TRIM_MAX)
        trim = CTR_AUDIO_TRIM_MAX;
    else if (trim < -CTR_AUDIO_TRIM_MAX)
        trim = -CTR_AUDIO_TRIM_MAX;

    float rate = (float)gSoundInfo.pcmFreq * (1.0f + trim);
    if (rate != sRate)
    {
        sRate = rate;
        ndspChnSetRate(CHN, rate);
    }
}

void PortAudioOutput_Push(const s16 *pcm, int frames)
{
    static int next;
    int guard = 0;

    if (!sReady || frames <= 0 || !pcm)
        return;
    while (frames > 0)
    {
        int chunk = frames < SLOT_FRAMES ? frames : SLOT_FRAMES;
        ndspWaveBuf *b = &sWb[next];

        if (!SlotFree(b))
        {
            /* Ring full: the device is very late — we drop this frame
             * (audio.c no longer pads; the device drains it). */
            next = (next + 1) % RING;
            if (++guard >= RING)
                return;
            continue;
        }
        memcpy(&sPcm[next * SLOT_FRAMES * 2], pcm,
               (size_t)chunk * 2 * sizeof(s16));
        memset(b, 0, sizeof(*b));
        b->data_pcm16 = &sPcm[next * SLOT_FRAMES * 2];
        b->nsamples = (u32)chunk; /* NDSP PCM16: nsamples = FRAMES (stereo), matches data_pcm16 */
        DSP_FlushDataCache(b->data_pcm16, (u32)(chunk * 2 * sizeof(s16)));
        ndspChnWaveBufAdd(CHN, b);
        sPushed += (unsigned)chunk;
        next = (next + 1) % RING;
        pcm += chunk * 2;
        frames -= chunk;

        /* Correct drift once the new buffer is queued/playing. */
        CorrectDrift();
    }
}

void PortAudioOutput_Pad(int frames)
{
    static const s16 zeros[SLOT_FRAMES * 2]; /* .rodata zeros, read by the CPU */

    while (frames > 0)
    {
        int chunk = frames < SLOT_FRAMES ? frames : SLOT_FRAMES;

        PortAudioOutput_Push(zeros, chunk);
        frames -= chunk;
    }
}
