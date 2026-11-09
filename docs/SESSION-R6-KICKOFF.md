# SESSION R6 — 60 fps + interpolation balle/caméra (prompt de démarrage)

> **Ce fichier EST le premier prompt de la nouvelle session.** Copier le bloc
> ci-dessous tel quel dans une session OpenCode neuve. **Prérequis : R1
> livrée** (cuisson BG — le budget quads est libéré) ; R4 recommandée.

---

## Le prompt à coller

Tu es senior dev sur le port 3DS de Pokémon Pinball R&S
(/home/tripop/Dev/Pokemon-pinball-ds, branche **eu-integration**). Cette
session exécute la **lane R6 — 60 fps + interpolation** (`docs/arch/
11-roadmap-beta.md`, jalon 0.9 ; plan détaillé `docs/arch/04` §6).

### État projet (30 s)

- BASE=eu défaut ; R1 livrée : BG cuits par bande (1 quad/couche), sprites
  quads atlas, présentation ~30 fps (`gPortPerfFrameUs = 33441`). Le sim
  tourne déjà au rythme GBA exact 59,73 Hz (`frame_pacer`, 280896 cycles).
- `.cia` N3DS-boosté (804 MHz/L2/core2). Mesure live intro : blit=27394 µs
  (à re-mesurer sur board post-R1).

### Lecture obligatoire (ordre)

1. `docs/arch/04` §6 (plan 60fps, leviers, mesure live) + `arch/11` §3 R6 ;
2. **Prior art (la référence)** — `Refs/pokepinballrsEU/pc/video.c` :
   alpha temps-réel (L1088-1106 : `(now − frameTime)/(1/59.7275)×256`,
   clampé [0,256] ; redraw seulement si publish/alpha/view changent) ;
   `pc/ppu.c` : `Lerp` (L135-139), `BgOffsets` (L566-587 : scroll BG
   interpolé **seulement si |Δ| ≤ MAX_BG_STEP 40 px/frame** — au-delà =
   coupe), `PrepareSprites` (L183-199 : sprites lerpés si même forme OAM et
   |Δ| ≤ MAX_SPRITE_STEP 32) ; **règle d'or** (L7-10) : tiles, palettes,
   frames de sprites et registres de blend JAMAIS interpolés — tout vient
   de la frame la plus récente ;
3. Notre boucle : `platform/common/port/game_loop.c` (`Port_FrameHook`,
   cadence), `frame_pacer.c`, `platform/3ds/source/platform_3ds.c`
   (`gspWaitForVBlank`, double-blocage interdit), `presenter_3ds.c`
   (bandes, VOFS/HOFS, quads couches R1), `board_split.c` (OAM restagé).

### Spécification R6

1. **Présentation à chaque tick** (30→60) : la sim rend un tick, le
   présentateur présente ce tick ; budget mesuré post-R1 (probes) — si le
   chemin natif dépasse 16,7 ms sur un board, consigner (le levier
   thread/core2 est le DERNIER recours, `04` §6.4) ;
2. **Interpolation positions-only** (toggle `gPortInterpolate`, défaut ON
   sur N3DS ; **OFF = référence exacte** pour les captures F5/oracle) :
   - balle + sprites : lerp des positions dans les OAM restagés AVANT
     émission des quads (même forme OAM entre prev/frame, seuil 32) ;
   - caméra (scroll BG) : offset du quad de couche cuit en **UV float**
     (les couches R1 sont cuites à 1:1 monde → un décalage sub-texel du
     quad est sans couture), seuil 40 = coupe ;
   - tout le reste (tiles, palettes, frames de sprites, blend) : frame
     courante, jamais lerpée ;
3. **Snapshots prev/frame** : côté machine GBA ce sont NOS copies — capturer
   par frame les coords OAM + offsets BG (pas de pool 5 slots ni threads :
   garder 2 frames) ;
4. **Tiers** : N3DS = 60 + interpolation ; O3DS = 30 + interpolation balle
   (le confort sans le budget quads) — le détecteur `APT_CheckNew3DS`
   existe (`platform_3ds.c:142-166`) ;
5. **Non-régression** : options off → images bit-identiques à aujourd'hui ;
   replays/déterminisme du jeu intacts (l'interpolation ne touche que
   l'affichage).

### Validation / livrables

Probes avant/après sur intro + ruby + sapphire + un board bonus Q6
(spheal/kyogre), captures exactes (options off) identiques, fluide visible
(options on), docs (`04` §6 état, `11` R6 ✅, TODO/HANDOFF), commit + ff
master. Périmètre négatif : pas de R2/R3/R5, pas de thread de rendu (sauf
mesure contraire), pas de modif gameplay.

---
*(Généré 2026-11-09 — `7039c95`.)*
