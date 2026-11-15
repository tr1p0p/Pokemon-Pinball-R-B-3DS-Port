/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * NDSP audio output — 3DS implementation of the audio_port.h interface
 * (the original JVPPBPort used the SDL queue; here it is the DSP via NDSP).
 *
 * Model: a RING of buffers on LINEAR HEAP (the DSP reads physical
 * memory — a trap already paid on the GX side with the .bss, see presenter_3ds.c:
 * we NEVER give the DSP a codebin pointer). Each push COPIES the
 * audio into it (the audio.c mixer reuses its buffer every frame).
 *
 * Queue percentage: PortAudioOutput_QueuedFrames() = pushed − played
 * (ndspChnGetSamplePos), which recomputes in frames the pacing logic of
 * audio.c (4-frame target, anti-underrun pad, drop on lag).
 */
#include <3ds.h>
#include <string.h>

#include "audio_port.h"

#define RING 6             /* > queue target (4 frames) + margin */
#define SLOT_FRAMES 1024    /* > n max per frame (~808 with the 0.5% adjust) */
#define CHN 0

static ndspWaveBuf sWb[RING];
static s16 *sPcm;           /* linearAlloc: RING × SLOT stereo s16 */
static unsigned sPushed;     /* frames pushed since init */
static int sReady;

static int SlotFree(const ndspWaveBuf *b)
{
    return b->status == NDSP_WBUF_FREE || b->status == NDSP_WBUF_DONE;
}

int PortAudioOutput_Init(void)
{
    if (R_FAILED(ndspInit()))
        return 0;
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspSetMasterVol(1.0f);
    ndspChnReset(CHN);
    ndspChnSetFormat(CHN, NDSP_FORMAT_STEREO_PCM16);
    ndspChnSetRate(CHN, (float)PORT_AUDIO_RATE);
    ndspChnSetInterp(CHN, NDSP_INTERP_POLYPHASE);
    sPcm = (s16 *)linearAlloc(RING * SLOT_FRAMES * 2 * sizeof(s16));
    if (!sPcm)
        return 0;
    memset(sWb, 0, sizeof(sWb));
    sReady = 1;
    return 1;
}

int PortAudioOutput_QueuedFrames(void)
{
    if (!sReady)
        return 0;
    return (int)(sPushed - ndspChnGetSamplePos(CHN));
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
            /* Ring full: the device is very late — we drop this
             * frame (audio.c's drop logic does the rest). */
            next = (next + 1) % RING;
            if (++guard >= RING)
                return;
            continue;
        }
        memcpy(&sPcm[next * SLOT_FRAMES * 2], pcm,
               (size_t)chunk * 2 * sizeof(s16));
        memset(b, 0, sizeof(*b));
        b->data_pcm16 = &sPcm[next * SLOT_FRAMES * 2];
        b->nsamples = (u32)chunk * 2; /* PCM16: nsamples = halfwords */
        DSP_FlushDataCache(b->data_pcm16, (u32)(chunk * 2 * sizeof(s16)));
        ndspChnWaveBufAdd(CHN, b);
        sPushed += (unsigned)chunk;
        next = (next + 1) % RING;
        pcm += chunk * 2;
        frames -= chunk;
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