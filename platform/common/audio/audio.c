// Pokémon Pinball RS — 3DS/DS port (origin: JVPPBPort, CC0 — see LICENSE-CC0.txt)
//
// The GBA's sound hardware, emulated and sent to the platform's output
// (audio_port.h → NDSP on the 3DS; upstream used SDL).
//
// The GBA makes sound two ways, and the game uses both:
//   - DirectSound: two 8-bit sample streams (FIFO A and B), fed by DMA from a
//     buffer that the m4a mixer fills (m4a_port.c). On this port the mixer's
//     output is consumed at the mixer's NATIVE rate (~13379 Hz, one game
//     tick), not at the GBA's 48 kHz timer — see PortAudioFrame.
//   - The four Game Boy channels ("PSG": two square waves, a wave channel, and
//     noise). The m4a engine plays some instruments and sound effects on them
//     by writing their registers. Here they are emulated from those registers.
// Both are mixed the way the GBA mixes them (levels as in the mGBA emulator),
// clipped to the GBA's 10-bit output, passed through a DC-blocking filter like
// the GBA's output capacitor, and pushed at the native rate (NDSP resamples
// to 48 kHz).
//
// Once per game tick (~59.7-60 Hz), PortAudioFrame() consumes the engine's
// native-rate PCM FIFO (one pcmSamplesPerVBlank sample per tick) and the PSG
// channels, producing one native-rate frame of stereo s16. It is called by
// game_loop.c before the VBlank services (m4aSoundVSync may then restart the
// sound DMA, exactly as on the GBA).
//
// Register writes can't be watched as they happen, so the Game Boy channels
// read their registers once per frame (the m4a engine also only writes them
// once per frame, in m4aSoundMain). A write of 1 to bit 7 of NRx4 ("restart")
// is seen as that bit being set, and is cleared after being handled, as the
// hardware never lets the game read it back. Simplification: a channel's
// length counter is reloaded from its register on every restart. (This game's
// instruments never enable length counters.)
//
// Adaptations for this port (upstream = 64-bit PC + SDL):
//   - Registers live in gIoMem (the port's software I/O), not gPortIo.
//   - The FIFO DMA source comes from REG_DMA1SAD/DMA2SAD: on ARM32 the
//     pointer fits the GBA's 32-bit address register, so no hook in m4a.c
//     is needed (upstream had PortAudioSetDmaSource because PC pointers
//     don't fit).
//   - Output goes through PortAudioOutput_* instead of SDL's queue; the queue
//     pacing (target depth, underrun pad) lives in the platform output
//     (audio_out_3ds.c), not here.
//
// Debug switches (kept from upstream; env vars are empty on the 3DS, so
// they stay off unless set):
//   JVPPBPORT_MUTE=1          no sound device
//   JVPPBPORT_WAV=file.wav    also write everything played to a WAV file
//   JVPPBPORT_AUDIO_TRACE=1   print queue depth once a second
//   JVPPBPORT_PCMDUMP=file    each frame, write the frame number (4 bytes) and
//                             the m4a mixer's whole PCM buffer (3168 bytes), for
//                             comparing the mixer with a GBA emulator's; then
//                             the channels (see PortDumpSoundChannels)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "global.h"
#include "port/gba_mem.h"
#include "audio_port.h"
#include "gba/m4a_internal.h"

// The engine's sound state (defined in the game's m4a.c; its pcmFreq /
// pcmSamplesPerVBlank / divFreq describe the native rate this port consumes).
extern struct SoundInfo gSoundInfo;

#define CYCLES_PER_SECOND 16777216
#define OUTPUT_RATE 48000  // kept for the debug WAV header (JVPPBPORT_WAV)
#define SEQUENCER_CYCLES (CYCLES_PER_SECOND / 512)  // length, sweep and envelope clock

#define IO8(off)  (((u8 *)gIoMem)[(off)])
#define IO16(off) (((u16 *)gIoMem)[(off) >> 1])
#define IO32(off) (((u32 *)gIoMem)[(off) >> 2])

struct PsgChannel
{
    bool8 on;
    u8 volume;
    u8 envDir, envPeriod, envTimer;
    bool8 lengthOn;
    u16 length;
    u32 period;   // cycles per step
    s32 timer;    // cycles until the next step
    u32 pos;      // duty step (square) or sample (wave)
    // channel 1 sweep
    u8 sweepPeriod, sweepTimer, sweepShift, sweepDown;
    u16 sweepFreq;
    // channel 3 wave
    u8 wave[32];
    // channel 4 noise
    u16 lfsr;
    u8 noiseBit;
};

static const u8 sDuty[4][8] = {
    {0, 0, 0, 0, 0, 0, 0, 1},
    {1, 0, 0, 0, 0, 0, 0, 1},
    {1, 0, 0, 0, 0, 1, 1, 1},
    {0, 1, 1, 1, 1, 1, 1, 0},
};

static FILE *sWav;
static u32 sWavBytes;
static FILE *sPcmDump;
static u32 sFrames;

static struct PsgChannel sPsg[4];
static u32 sSequencerTimer = SEQUENCER_CYCLES;
static u32 sSequencerStep;
// FIFO sample position consumed since the sound DMA last restarted (one sample
// per engine sample per tick, wrapping at the 1584-sample FIFO).
static u32 sDmaCycles;
static float sDcLeft, sDcRight, sDcInLeft, sDcInRight;

// ---------------------------------------------------------------------------
// Game Boy channels

static u16 SquareFreq(int ch)
{
    int base = ch == 0 ? REG_OFFSET_NR13 : REG_OFFSET_NR23;
    return IO8(base) | ((IO8(base + 1) & 7) << 8);
}

static void SetSquarePeriod(struct PsgChannel *c, u16 freq)
{
    c->period = (2048 - freq) * 16;
}

static void Restart(int ch)
{
    static const u8 noiseDivisors[8] = {8, 16, 32, 48, 64, 80, 96, 112};
    struct PsgChannel *c = &sPsg[ch];
    u8 env;

    switch (ch)
    {
    case 0:
    case 1:
        env = IO8(ch == 0 ? REG_OFFSET_NR12 : REG_OFFSET_NR22);
        c->length = 64 - (IO8(ch == 0 ? REG_OFFSET_NR11 : REG_OFFSET_NR21) & 0x3F);
        c->lengthOn = (IO8(ch == 0 ? REG_OFFSET_NR14 : REG_OFFSET_NR24) & 0x40) != 0;
        SetSquarePeriod(c, SquareFreq(ch));  // (the duty step keeps going)
        break;
    case 2:
        env = 0;
        c->length = 256 - IO8(REG_OFFSET_NR31);
        c->lengthOn = (IO8(REG_OFFSET_NR34) & 0x40) != 0;
        {
            u16 freq = IO8(REG_OFFSET_NR33) | ((IO8(REG_OFFSET_NR34) & 7) << 8);
            u8 wave[32];
            int i;

            c->period = (2048 - freq) * 8;
            for (i = 0; i < 16; i++)
            {
                wave[i * 2] = IO8(REG_OFFSET_WAVE_RAM0 + i) >> 4;
                wave[i * 2 + 1] = IO8(REG_OFFSET_WAVE_RAM0 + i) & 0xF;
            }
            // The game switches to freshly written wave RAM for a new wave
            // (playing it from the start); otherwise playback carries on.
            if (memcmp(wave, c->wave, sizeof(wave)) != 0)
            {
                memcpy(c->wave, wave, sizeof(wave));
                c->pos = 0;
                c->timer = c->period;
            }
        }
        break;
    default:
        env = IO8(REG_OFFSET_NR42);
        c->length = 64 - (IO8(REG_OFFSET_NR41) & 0x3F);
        c->lengthOn = (IO8(REG_OFFSET_NR44) & 0x40) != 0;
        c->period = (noiseDivisors[IO8(REG_OFFSET_NR43) & 7] << (IO8(REG_OFFSET_NR43) >> 4)) * 4;
        c->timer = c->period;
        c->lfsr = (IO8(REG_OFFSET_NR43) & 8) ? 0x7F : 0x7FFF;
        c->noiseBit = 0;
        break;
    }

    c->volume = env >> 4;
    c->envDir = (env >> 3) & 1;
    c->envPeriod = env & 7;
    c->envTimer = c->envPeriod;
    // A channel whose DAC is off (envelope register 0x00-0x07) stays silent.
    c->on = (ch == 2) ? (IO8(REG_OFFSET_NR30) & 0x80) != 0 : (env & 0xF8) != 0;

    if (ch == 0)
    {
        u8 nr10 = IO8(REG_OFFSET_NR10);

        c->sweepFreq = SquareFreq(0);
        c->sweepPeriod = (nr10 >> 4) & 7;
        c->sweepDown = (nr10 >> 3) & 1;
        c->sweepShift = nr10 & 7;
        c->sweepTimer = c->sweepPeriod ? c->sweepPeriod : 8;
    }
}

// Reads the registers the game wrote this frame.
static void ReadPsgRegisters(void)
{
    static const u8 nrx4[4] = {REG_OFFSET_NR14, REG_OFFSET_NR24, REG_OFFSET_NR34, REG_OFFSET_NR44};
    int ch;

    for (ch = 0; ch < 4; ch++)
    {
        if (IO8(nrx4[ch]) & 0x80)
        {
            IO8(nrx4[ch]) &= ~0x80;
            Restart(ch);
        }
    }
    // Frequencies and the noise setting can change without a restart.
    if (!sPsg[0].sweepPeriod || !sPsg[0].sweepShift)
        SetSquarePeriod(&sPsg[0], SquareFreq(0));
    SetSquarePeriod(&sPsg[1], SquareFreq(1));
    sPsg[2].period = (2048 - (IO8(REG_OFFSET_NR33) | ((IO8(REG_OFFSET_NR34) & 7) << 8))) * 8;
    if (!(IO8(REG_OFFSET_NR30) & 0x80))
        sPsg[2].on = FALSE;
}

static void ClockSequencer(void)
{
    int ch;

    sSequencerStep = (sSequencerStep + 1) & 7;
    if (!(sSequencerStep & 1))
    {
        // 256 Hz: length counters
        for (ch = 0; ch < 4; ch++)
        {
            struct PsgChannel *c = &sPsg[ch];

            if (c->lengthOn && c->length && --c->length == 0)
                c->on = FALSE;
        }
    }
    if (sSequencerStep == 2 || sSequencerStep == 6)
    {
        // 128 Hz: channel 1 frequency sweep
        struct PsgChannel *c = &sPsg[0];

        if (c->sweepPeriod && --c->sweepTimer == 0)
        {
            c->sweepTimer = c->sweepPeriod;
            if (c->sweepShift)
            {
                s32 delta = c->sweepFreq >> c->sweepShift;
                s32 freq = c->sweepDown ? c->sweepFreq - delta : c->sweepFreq + delta;

                if (freq > 2047)
                {
                    c->on = FALSE;
                }
                else if (freq >= 0)
                {
                    c->sweepFreq = freq;
                    IO8(REG_OFFSET_NR13) = freq;
                    IO8(REG_OFFSET_NR14) = (IO8(REG_OFFSET_NR14) & ~7) | (freq >> 8);
                    SetSquarePeriod(c, freq);
                }
            }
        }
    }
    if (sSequencerStep == 7)
    {
        // 64 Hz: volume envelopes
        for (ch = 0; ch < 4; ch++)
        {
            struct PsgChannel *c = &sPsg[ch];

            if (ch == 2 || c->envPeriod == 0 || --c->envTimer)
                continue;
            c->envTimer = c->envPeriod;
            if (c->envDir && c->volume < 15)
                c->volume++;
            else if (!c->envDir && c->volume > 0)
                c->volume--;
        }
    }
}

static u32 ChannelLevel(int ch)
{
    struct PsgChannel *c = &sPsg[ch];

    if (!c->on)
        return 0;
    switch (ch)
    {
    case 0:
        return sDuty[IO8(REG_OFFSET_NR11) >> 6][c->pos] * c->volume;
    case 1:
        return sDuty[IO8(REG_OFFSET_NR21) >> 6][c->pos] * c->volume;
    case 2:
    {
        u8 nr32 = IO8(REG_OFFSET_NR32);
        u32 sample = c->wave[c->pos];

        if (nr32 & 0x80)
            return (sample * 3) >> 2;  // forced 75%
        switch ((nr32 >> 5) & 3)
        {
        case 0: return 0;
        case 1: return sample;
        case 2: return sample >> 1;
        default: return sample >> 2;
        }
    }
    default:
        return c->noiseBit * c->volume;
    }
}

static void StepChannel(int ch)
{
    struct PsgChannel *c = &sPsg[ch];

    switch (ch)
    {
    case 0:
    case 1:
        c->pos = (c->pos + 1) & 7;
        break;
    case 2:
        c->pos = (c->pos + 1) & 31;
        break;
    default:
        // The same generator as mGBA (so noise effects can be compared).
        c->noiseBit = c->lfsr & 1;
        c->lfsr >>= 1;
        if (c->noiseBit)
            c->lfsr ^= (IO8(REG_OFFSET_NR43) & 8) ? 0x60 : 0x6000;
        break;
    }
}

// Runs the Game Boy channels for `cycles`, adding each channel's average level
// over that time (0-15) to out[].
static void RunPsg(u32 cycles, float out[4])
{
    u32 area[4] = {0, 0, 0, 0};
    u32 left = cycles;

    while (left)
    {
        u32 span = left < sSequencerTimer ? left : sSequencerTimer;
        int ch;

        for (ch = 0; ch < 4; ch++)
        {
            struct PsgChannel *c = &sPsg[ch];
            u32 t = span;

            if (!c->on)
                continue;
            while (t)
            {
                u32 d = (u32)c->timer < t ? (u32)c->timer : t;

                area[ch] += ChannelLevel(ch) * d;
                c->timer -= d;
                t -= d;
                if (c->timer <= 0)
                {
                    StepChannel(ch);
                    c->timer += c->period;
                }
            }
        }
        left -= span;
        sSequencerTimer -= span;
        if (sSequencerTimer == 0)
        {
            sSequencerTimer = SEQUENCER_CYCLES;
            ClockSequencer();
        }
    }
    for (int ch = 0; ch < 4; ch++)
        out[ch] = (float)area[ch] / cycles;
}

// ---------------------------------------------------------------------------
// DirectSound

void PortAudioRestartDma(void)
{
    sDmaCycles = 0;
}

// Where the FIFO sample DMA channels read from: their source address
// registers (m4a.c sets them once in SoundInit). On ARM32 the pcmBuffer
// pointer fits the GBA's 32-bit register unchanged — upstream needed a hook
// (PortAudioSetDmaSource) because 64-bit PC pointers don't fit.
static const s8 *DmaSource(int dma)
{
    u32 sadOffset = dma == 1 ? REG_OFFSET_DMA1SAD : REG_OFFSET_DMA2SAD;

    return (const s8 *)(uintptr_t)IO32(sadOffset);
}

// The FIFO sample DMA channel `dma` (1 or 2) feeds at this moment.
static s32 DirectSoundSample(int dma, u32 samplePos)
{
    u32 cntOffset = dma == 1 ? REG_OFFSET_DMA1CNT_H : REG_OFFSET_DMA2CNT_H;
    const s8 *src = DmaSource(dma);

    if (!(IO16(cntOffset) & DMA_ENABLE) || !src || samplePos >= 1584)  // PCM_DMA_BUF_SIZE
        return 0;
    return src[samplePos];
}

// ---------------------------------------------------------------------------
// Output

/* PSG per-channel gain (Defect 2): with NR50=0x77 and the mixer's psgShift
 * (2), level 15 scales to 15 * PSG_GAIN * (1 + 7) / 4, which must stay ≤ 127
 * (the reference per-channel max) so the s32 mix and the final s16 clamp only
 * see the reference worst case (DS 508 + 4×127 = 1016 → ×64 → clamped at
 * s16). Lower NR50 values scale proportionally through the (1 + bit) factor. */
#define PSG_GAIN 4
_Static_assert(PSG_GAIN * (1 + 7u) / (1 << 2) * 15 <= 127,
              "PSG_GAIN per-channel peak exceeds the reference 127");
_Static_assert((508 + 4 * 127) * 64 <= INT32_MAX,
              "worst-case mix after x64 would overflow s32");

static void WriteWavHeader(void)
{
    u32 header[11] = {
        0x46464952, 36 + sWavBytes, 0x45564157, 0x20746D66, 16,
        0x00020001, OUTPUT_RATE, OUTPUT_RATE * 4, 0x00100004, 0x61746164, sWavBytes,
    };

    fseek(sWav, 0, SEEK_SET);
    fwrite(header, sizeof(header), 1, sWav);
    fseek(sWav, 0, SEEK_END);
    fflush(sWav);
}

static void CloseWav(void)
{
    if (sWav)
        WriteWavHeader();
}

void PortAudioInit(bool8 fast)
{
    const char *wav = getenv("JVPPBPORT_WAV");

    if (wav)
    {
        sWav = fopen(wav, "wb");
        if (sWav)
        {
            WriteWavHeader();
            atexit(CloseWav);
        }
    }
    if (getenv("JVPPBPORT_PCMDUMP"))
        sPcmDump = fopen(getenv("JVPPBPORT_PCMDUMP"), "wb");
    if (getenv("JVPPBPORT_MUTE"))
        return;
    if (!PortAudioOutput_Init())
    {
        printf("AUDIO: sound output unavailable (NDSP)\n");
        fflush(stdout);
        return;
    }
    // fast-forward is no longer applied: the port consumes the engine at its
    // native rate and NDSP resamples (queue pacing is handled in audio_out_3ds.c).
}

static s16 FinishSample(float v, float *dcIn, float *dcOut)
{
    // No mid-chain clip (the GBA's 10-bit clip is replaced by the final s16
    // clamp, matching the reference: the wide mix domain is summed, the DC
    // blocker stands in for the GBA's output capacitor, and only the final
    // stage clips). See PSG_GAIN / the per-channel bound below.
    // DC blocker (about 15 Hz), standing in for the output capacitor. Same
    // strength as mGBA's (its blip_buf output filter). The Game Boy channels
    // only output positive levels, so this matters for how they sound.
    *dcOut = v - *dcIn + (1 - 1.0f / 512) * *dcOut;
    *dcIn = v;
    v = *dcOut * 64;
    if (v > 32767)
        v = 32767;
    if (v < -32768)
        v = -32768;
    return (s16)v;
}

// Produces one native-rate frame of sound (one game tick): gSoundInfo's
// pcmSamplesPerVBlank samples of PCM FIFO consumed at the mixer's native rate
// (~13379 Hz), each mixed with the PSG channels stepped at that rate,
// clipped/DC-blocked and pushed to the platform (NDSP resamples to 48 kHz).
// Called once per tick, before the VBlank interrupt (which may restart the
// sound DMA, exactly as on the GBA).
void PortAudioFrame(void)
{
    // Max pcmSamplesPerVBlank in the engine's table is 448; 2 samples per
    // channel, so 2*448 = 896 frames of staging.
    static s16 out[2 * 448];
    u16 cntH = IO16(REG_OFFSET_SOUNDCNT_H);
    u8 nr50 = IO8(REG_OFFSET_NR50), nr51 = IO8(REG_OFFSET_NR51);
    bool8 masterOn = (IO8(REG_OFFSET_SOUNDCNT_X) & 0x80) != 0;
    int psgShift = 4 - (cntH & 3);
    int n, i, ch;

    sFrames++;
    if (sPcmDump)
    {
        static const u8 zeros[1584 * 2];

        fwrite(&sFrames, 4, 1, sPcmDump);
        fwrite(DmaSource(1) ? (const void *)DmaSource(1) : zeros, 1, sizeof(zeros), sPcmDump);
        PortDumpSoundChannels(sPcmDump);
    }
    ReadPsgRegisters();

    // One sample per engine sample at the native rate (gSoundInfo.pcmFreq).
    // RunPsg steps the channels for the true cycles-per-engine-sample (jvppbport
    // passes true cycles-per-output-sample — PSG periods are in GBA CPU cycles,
    // so this must be 2x divFreq to keep the PSG clock at the engine rate).
    u32 psgCyc = (16777216u + gSoundInfo.pcmFreq / 2) / gSoundInfo.pcmFreq;
    n = (int)gSoundInfo.pcmSamplesPerVBlank;

    for (i = 0; i < n; i++)
    {
        float psg[4];
        float left = 0, right = 0;

        RunPsg(psgCyc, psg);
        if (masterOn)
        {
            for (ch = 0; ch < 4; ch++)
            {
                if (nr51 & (0x10 << ch))
                    left += psg[ch];
                if (nr51 & (1 << ch))
                    right += psg[ch];
            }
            /* PSG per-channel gain (Defect 2): level 15 with NR50=0x77 must
             * stay at the reference 127 units per channel (the ×16 factor
             * became ×8 — the reference geometry sums DS 508 + 4×127 = 1016
             * and only the final s16 clamp clips it). NR50 is honored as a
             * linear multiplier; the old extra NR50/CGB gain is gone. */
            left = left * PSG_GAIN * (1 + ((nr50 >> 4) & 7)) / (1 << psgShift);
            right = right * PSG_GAIN * (1 + (nr50 & 7)) / (1 << psgShift);

            if (IO16(REG_OFFSET_TM0CNT_H) & TIMER_ENABLE)
            {
                // The FIFO sample feeding the DirectSound channels at this
                // native sample. sDmaCycles advances one sample per engine
                // sample, so pos is the current FIFO sample (DirectSoundSample
                // wraps at the 1584-sample FIFO).
                u32 pos = sDmaCycles;
                s32 a = (DirectSoundSample(1, pos) * 4) >> !(cntH & 0x0004);
                s32 b = (DirectSoundSample(2, pos) * 4) >> !(cntH & 0x0008);

                if (cntH & 0x0100) right += a;
                if (cntH & 0x0200) left += a;
                if (cntH & 0x1000) right += b;
                if (cntH & 0x2000) left += b;
            }
        }
        out[i * 2] = FinishSample(left, &sDcInLeft, &sDcLeft);
        out[i * 2 + 1] = FinishSample(right, &sDcInRight, &sDcRight);
        sDmaCycles++;  // one consumed FIFO sample per engine sample
    }

    PortAudioOutput_Push(out, n);
    if (sWav)
    {
        fwrite(out, 4, n, sWav);
        sWavBytes += n * 4;
    }
}
