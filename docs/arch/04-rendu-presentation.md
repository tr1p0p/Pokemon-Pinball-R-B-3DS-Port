# 04 — Rendu & présentation

*Extrait de `docs/ARCHITECTURE.md` §2 + §3.4-3.5 + sections Axe R de §5 —*
*mis à jour en session 2026-11-08 (D15 présentation, P1 HUD extrait, fixes plans/panneaux).*

## 1. Pipeline de frame

```
jeu (décomp, logique inchangée)
  │ écritures : gIoMem, gVram, gOamMem, gPltt (RAM — gba_mem.c)
  │ hooks copies (gba_ResolveCopyDest/RouteVram) → dirty + shadow keys
  ▼
┌─ rendu ─────────────────────────────────────────────────────────────┐
│ ACTIF  : gpu_render_3ds.c (Axe R) — quads natifs Pica200            │
│ FALLBK : VirtuaPPU 2 passes CPU (232/216) → buffers ABGR → GX       │
└─────────────────────────────────────────────────────────────────────┘
  ▼
presenter_3ds.c : 2 cibles Citro2D — haut 400×240 / bas 320×240
  (sFrame en linearMemAlign : GX ne traduit pas le .bss — piège connu)
  bandes centrées échelle UNIFORME k=240/232 (D15) ; HOFS = wobble X seul ;
  HUD extrait par bande (GpuRender_DrawHudBoard), BG0 non peint en bande
```

## 2. Split board dans la frame native

La préparation par bande (registres VOFS 0/232, `Fill`, restage) tourne **dans**
la frame native, bande après bande, avec draw immédiat (session 2026-10-28) :
avant, les 2 fills tournaient avant la frame (le restage bande 1 écrasait l'OAM
staging bande 0) et les 2 draws lisaient les registres jeu restaurés =
miroir sur les 2 écrans. A/B PPU vs natif (`gPortNativeGpu`) = même image →
bug dans la chaîne split, pas dans les renderers.

**Registres posés par bande (2026-11-08)** : VOFS = origine monde (0/232) +
wobble Y ; **HOFS = wobble X seul** (`tiltX + screenShakeX` — `cameraBaseX`
retiré du BG et reporté sur les sprites via `sObjXOff`) ; **BG0 coupé** des
2 bandes (HUD = `GpuRender_DrawHudBoard` après le draw, DISPCNT jeu restauré
pour la gate) ; `gIoMem` sauvé/restauré intégralement. **Aucune force de
priorité** : les natives (Ruby/Sapphire BG0=0, BG1=1, BG2=2, BG3=3) font foi
— l'ancienne force touchait `io[0x0C>>1]` = BG2CNT (PIEGES P-k).

## 3. Rendu — `platform/3ds/source/gpu_render_3ds.c` (Axe R)

Modèle emerald-3ds (`3ds_video.c`) :

- **Atlas** 1024×1024 RGBA5551 (linear heap), 16384 slots 8×8, écriture Morton ;
  flushing mémoire linéaire **une fois** par `C3D_FrameEnd` (pas de flush par tuile).
- **Cache de tuiles** : clé `(adresse/32, banque palette, page)` — `page` (0/1)
  espace de noms par bande car le split réécrit `gVram` entre deux passes ;
  décodage 4/8 bpp + palette à la demande, invalidation `memcmp` octets +
  version de banque. Pas de reset en cours de frame.
- **BG** : un quad texturé 8×8 par tuile (flips = échelle négative C2D ;
  `C2Di_CalcQuad` étend de `|scale|·8` depuis `pos` — le flip est un swap
  d'UV, pas un décalage). Scroll/wrap GBA exacts (TextMapOffset).
- **OBJ** : parcours 127→0, ordre GBA priorité 3→0 puis BG3..BG0 puis OBJ ;
  non-affine = cellules 8×8 ; affine = **M⁻¹** (GBA échantillonne
  `src = centre + M·(dst−centre)`), diagonal exact en quads axis-aligned,
  rotation via `C2D_DrawImageAtRotated` (cisaillage ignoré — limite connue).
- **Transform D15** : `DrawScene(width, sx, sy, ox, oy, page)` — largeur
  (256 table / 240 écran GBA), échelle et translation fournies par le
  presenter ; X sprite = monde + `sObjXOff = cameraBaseX` ; **clip tuiles
  [0, width)** (règle jvppbport — sinon X négatif dans les marges noires).
- **HUD extrait** : `GpuRender_DrawHudBoard` lit la map BG0 au moment du
  draw — score rows 62-63 → `hudY+144` (rangées 420..435, décalages +8 cols
  17-28 / +4 bolt), timer rows 11-12 → (216,8) écran haut ; Y **local à la
  bande** (`− worldY0`, PIEGES P-l).
- **Priorités = registres du jeu** (aucune force ; l'ancienne force touchait
  BG2CNT = la couche des rampes → bille au-dessus des couloirs, P-k).
  Wrap Y signé.
- **Fallback** : VirtuaPPU conservé (`gPortNativeGpu = 0` si init GPU échoue).

### 3.1 Racines « rouge plein / bas noir » (corrigées, session Axe R)

1. `C2D_Init(128)` → 128 quads/frame **partagés** entre les 2 écrans —
   `C2D_DrawImage` rejetait silencieusement (budget emerald : `MAX_DRAWS 12288`).
2. `C3D_FrameEnd(GX_CMDLIST_FLUSH)` **supprime** le flush du tas linéaire
   citro3d (`if (!(flags & GX_CMDLIST_FLUSH)) GSPGPU_FlushDataCache(heap)` —
   l'atlas et la géo y vivent) → `C3D_FrameEnd(0)` comme emerald.
3. Depth test GEQUAL de `C2D_Prepare` arbitrait z mixtes → `Flat2D()`
   (`C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR)`).
4. **Bug fatal** : `slotImage()` retournait un `C2D_Image.subtex` pointant dans
   **sa propre frame** — lecture après retour = UV écrasées ≈ (0,0) → tout
   échantillonné au coin de l'atlas. Fix : subtex dans la frame de l'appelant
   (pattern emerald `DrawSlotTinted`).
5. palId 256c BG : `c256 ? 32 : entry>>12` ; flips : supprimer le `+8`
   (`C2Di_CalcQuad` étend de `|scale|·8`, fabs côté affine).

Hypothèse TexEnv ABGR **réfutée** : `C2D_Prepare` ne touche que les stages 4/5,
`C2Di_Update` reconfigure 0-3 à chaque changement de mode.

Atlas : reset complet en début de frame si plein (`GpuRender_BeginFrame`, sûr via
SYNCDRAW) — sinon sessions longues = fond nu après ~16384 slots.

Probes live (GDB stub :34567) : `gPortNativeGpu` (bascule PPU/natif en cours de
session), `gPortGpuStats / GpuDispcnt / GpuDrops`.

## 4. Présentation — `presenter_3ds.c`

Citro2D/Citro3D : `C3D_FrameBegin(SYNCDRAW)` → draws → `C3D_FrameEnd` ; deux
`C2D_CreateScreenTarget` (haut 400×240, bas 320×240). Chemin historique (PPU →
`C3D_SyncDisplayTransfer` texture 512×256 → `C2D_DrawImage`) gardé pour le
fallback. PERF : `gPortPerfFrameUs/RenderUs/BlitUs` (moyennes 120 frames).

**Projection D15 (2026-11-08)** : bandes centrées à l'échelle **uniforme**
`k = 240/232` — haut ≈265×240 (marge 67,6), bas top-aligné ≈265×223,5
(marge basse 16,5 sous le drain) ; même k sur les 2 écrans ⇒ couture
alignée, aspect = `upstream/img/`. Non-split : FIT aspect 1.5× en haut, miroir
remplissage en bas. Fallback PPU : même projection centrée (fenêtre 240).

**Modes ECRAN + filtres + overlays (lane R2, 2026-11-13)** :
- **3 modes non-split** (`gPortView`, modèle TMC `top_view_3ds.c`) :
  `0 UPSCALE` = 360×240 uniforme 1,5× (**défaut = l'ancien FIT, inchangé**),
  `1 PIXEL-PERFECT` = 240×160 1:1 centré + bas noir, `2 STRETCHED` =
  400×240 déformé. Les **menus sont fixés en canvas 2 écrans**
  (`mainState == STATE_OPTIONS`) quel que soit le mode (§1.2 du plan R2).
- **Filtres** : `gPortConfig.filter` appliqué **par texture** dans
  `BgCook_Render` (`C3D_TexSetFilter`) → seulement les couches BG cuites
  lissées, l'atlas (texte/sprites) reste NEAREST ; `0 NET` = défaut
  inchangé, `1 LINEAIRE`, `2` = lineaire + **grille LCD** en overlay
  (tuile 8×8 alpha 64, WRAP REPEAT, 1 draw/écran, chemin natif seul).
  Pas de shader Pica (limite assumée) ; repli PPU = sans filtre.
- **Overlays R2** : showfps (police système citro2d, probes
  `gPortPerfFrameUs`/`gPortGpuDrops`), gyro = accéléro ±3 px ajoutés à
  `wobX/tiltY` (défaut OFF), rumble = secousse visuelle N frames
  (`Port_RumblePattern`, défaut OFF) — les deux derniers sont nuls au
  défaut donc le chemin board est intact.

## 5. État

Rendu natif validé (captures `azahar_shots/r9_fixed.png`, `r12_native3.png`) ;
Phase C Citro2D blit 23,5 → 7,9-12,9 ms ; ~95 % de rendu correct côté jeu ;
30 FPS constants (`frame = 33441`). Dette visuelle ouverte : voir
**MAJ 2026-11-08 (D15)** : canvas 256 + échelle uniforme + HUD extrait (P1) +
fix plans (BG2CNT) + fix panneaux (parks 180→600) — user : « bille/couloirs
corrigée, board pleinement jouable ». Dette restante : `08` (bumpers, grotte,
BALL SAVE→écran bas, torrent, P2 popup, P3 OAM 16 bits).
`08-etat-dette-et-outils.md`.

## 6. Chemin 60 FPS (évaluation 2026-10-31)

Le sim tourne déjà au rythme GBA exact (59,73 Hz, `frame_pacer` = 280896
cycles) ; la présentation est cadencée à 30 FPS (33,4 ms). « 60 FPS sans
accélération » = présenter **chaque tick** de sim, budget render+present
**16,7 ms**. Le chemin natif construit ~1 quad **par tuile** (~1700 tuiles
BG/bande + sprites) côté CPU — c'est là que passe le budget. Leviers
gain/coût :

1. **Mesurer d'abord** : probes `gPortPerfFrameUs/RenderUs/BlitUs` (120 f)
   — coût 0, peut infirmer l'ordre ci-dessous.
   **Mesure live 2026-11-09 (base EU, écran d'intro, GDB)** : `frame=33441`,
   `render=2`, `blit=27394` µs — le présent est hors budget 16,7 ms → la
   cuisson BG est bien le levier. À re-mesurer **sur board** (chemin split)
   avant d'ordonner les travaux.
2. **Cuisson des BG statiques** : les boards sont quasi statiques par frame
   (sprites + quelques cellules : blinks, HUD) → cuire chaque couche BG en
   **une texture par bande, versionnée par écriture VRAM** (le cache de
   tuiles a déjà l'invalidation `memcmp` + version de banque ; le fallback
   PPU produit déjà des bandes texturées = structure à réutiliser). Quads
   ~1700 → ~10-100. **C'est le levier 30→60.** 1-2 sessions.
3. **Interpolation balle/caméra (prior art `upstream/pokepinballrsEU/pc/video.c`,
   2026-11-09)** : leur native build publie des frames dans un pool (5 slots)
   et un thread de rendu affiche **entre deux ticks de jeu** la balle et la
   caméra aux positions interpolées (`alpha` temps-réel sur la période
   1/59,73 Hz ; option `interpolate`, off = référence exacte, replays
   inchangés). **Le jeu reste à 59,73 Hz strict** — l'intégrité gameplay
   n'est pas en jeu. Chez nous : tick strict déjà payé (`frame_pacer`),
   snapshots gratuits (nos copies gVram/gOam/bandes) ; il reste : lerp des
   coords OAM de la balle dans la copie rendue + décalage caméra des quads
   de bandes + toggle `interpolate` (off pour les captures F5). ~1 session.
   Leur **thread de rendu séparé** : à NE PAS porter d'office (citro3d
   mono-thread ; dernier recours si l'étape 2 ne suffit pas).
4. Sprites : visibles seulement, ordre GBA déjà en place.
5. Si court : construction de commandes bande 0/1 sur les 2 cœurs
   (citro3d = mono-thread, précaution), 1 seul flush linear par frame (déjà).
6. Dérive 59,73 vs 60 Hz gérée par le pacer (dette/sauts).
7. Tiers consoles : N3DS = 60 fps (détecteur `APT_CheckNew3DS` existant) ;
   O3DS = 30 fps + interpolation balle/caméra (coût contenu, l'essentiel du
   confort visuel sans le budget quads).

⚠️ **Q6 d'abord** (cf. `03` §6) : Spheal/Kyogre réécrivent BG3 **par frame**
→ la cuisson BG doit être invalidable par frame (même mécanisme que la
version de banque du cache de tuiles, à étendre aux bandes).