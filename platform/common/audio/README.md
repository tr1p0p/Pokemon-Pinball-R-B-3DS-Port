# Chaîne audio du port (P2, session 2026-11-07)

Origine : `JVPPBPort/src/{m4a_port,audio}.c` de
[jonnisvibes/JVPPBPort](https://github.com/jonnisvibes/JVPPBPort), **CC0**
(LICENSE-CC0.txt, licence de DEUX fichiers seulement — pas le jeu).

- `m4a_port.c` : traduction C de la moitié assembleur du moteur son m4a
  (src/m4a_1.s) — mixeur + séquenceur, validée octet par octet contre mGBA
  par l'auteur (musiques, SFX, cris).
- `audio.c` : émulation du matériel son GBA (4 canaux PSG + lecture du
  buffer PCM DirectSound au rythme du timer), mixage GBA 10 bits + filtre
  DC → 48 kHz stéréo.

## Adaptations ARM32 (au-dessus de l'upstream 64 bits)

1. `ReadAddress` (GOTO/PATT) : adresses **absolues** de 4 o (nos chants
   `.word label` résolus par NOTRE lien) — l'upstream les convertissait en
   offsets car un pointeur PC ne tient pas sur 4 o.
2. Registres : `gPortIo` → `gIoMem` (couche port).
3. Source DMA FIFO : lue dans `REG_DMA1SAD/DMA2SAD` (le pointeur tient
   dans le registre 32 bits GBA) — le hook `PortAudioSetDmaSource`
   d'upstream + son patch dans m4a.c deviennent inutiles.
4. Sortie : SDL → interface `audio_port.h` → **NDSP**
   (`platform/3ds/source/audio_out_3ds.c`, anneau en heap linéaire).
5. En-têtes : 3 protos + la union `ToneData` portés par
   `patches.json` (include/gba/m4a_internal.h) ; pin
   `_Static_assert(sizeof(struct ToneData) == 12)` dans audio_stubs.c.

## Cadence

`PortAudioFrame()` = 1× par tick (~59,73 Hz) dans `game_loop.c
Port_FrameHook`, **avant** `CallVBlank` (m4aSoundVSync relance le DMA PCM
— même ordre que l'upstream). Le jeu appelle `m4aSoundMain`/
`m4aSoundVSync` lui-même (main.c, inchangé).
