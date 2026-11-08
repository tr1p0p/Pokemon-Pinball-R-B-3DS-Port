/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Sortie audio NDSP — implémentation 3DS de l'interface audio_port.h
 * (l'origine JVPPBPort utilisait la file SDL ; ici c'est le DSP via NDSP).
 *
 * Modèle : anneau de RING tampons en HEAP LINÉAIRE (le DSP lit de la
 * mémoire physique — piège payé côté GX avec le .bss, cf. presenter_3ds.c :
 * on ne donne JAMAIS un pointeur codebin au DSP). Chaque poussée COPIE
 * l'audio dedans (le mixeur de audio.c réutilise son buffer chaque frame).
 *
 * Pourcentage de file : PortAudioOutput_QueuedFrames() = poussé − joué
 * (ndspChnGetSamplePos), ce qui recalcule en frames la logique de pacing
 * de audio.c (cible 4 frames, pad anti-underrun, drop en cas de retard).
 */
#include <3ds.h>
#include <string.h>

#include "audio_port.h"

#define RING 6             /* > cible de file (4 frames) + marge */
#define SLOT_FRAMES 1024    /* > n max par frame (~808 avec l'adjust 0,5 %) */
#define CHN 0

static ndspWaveBuf sWb[RING];
static s16 *sPcm;           /* linearAlloc : RING × SLOT stéréo s16 */
static unsigned sPushed;     /* frames poussées depuis l'init */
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
            /* Ring plein : le device est très en retard — on laisse ce
             * frame de côté (la logique de drop de audio.c fait le reste). */
            next = (next + 1) % RING;
            if (++guard >= RING)
                return;
            continue;
        }
        memcpy(&sPcm[next * SLOT_FRAMES * 2], pcm,
               (size_t)chunk * 2 * sizeof(s16));
        memset(b, 0, sizeof(*b));
        b->data_pcm16 = &sPcm[next * SLOT_FRAMES * 2];
        b->nsamples = (u32)chunk * 2; /* PCM16 : nsamples = demi-mots */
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
    static const s16 zeros[SLOT_FRAMES * 2]; /* .rodata zéro, lue par le CPU */

    while (frames > 0)
    {
        int chunk = frames < SLOT_FRAMES ? frames : SLOT_FRAMES;

        PortAudioOutput_Push(zeros, chunk);
        frames -= chunk;
    }
}