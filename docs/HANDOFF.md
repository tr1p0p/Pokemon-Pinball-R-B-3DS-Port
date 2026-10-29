# HANDOFF — Pokémon Pinball RS → 3DS · Session 2026-10-28/29

> Lis aussi `docs/ARCHITECTURE.md` (pipeline, causes racines, état §5),
> `docs/TODO.md` (suivi détaillé), plan de prochaine session
> `~/.opencode/plan/PLAN-2026-10-29-suite-stabilisation.md`.
> PRATIQUES = règles du projet (C gnu11 pur, R10 flags, hot paths,
> pas de div flottant dans les boucles lignes).

## 1. RÉSULTAT DE LA SESSION (validé par l'utilisateur)

**Le rendu natif de la board est débloqué et stable :**
- **Sprites corrects partout sur les 2 écrans, quel que soit le mouvement
  de la bille** (bumpers, bille, entités des 2 moitiés, flippers/lanceur).
- **FPS30 stable** (probe `gPortPerfFrameUs=33441`, console = 30 FPS).
- Split 2 bandes (232/216) correct : haut = monde 0..231, bas = 232..447
  + HUD ; plus d'écrans identiques (miroir).

**Ce qui restait à la clôture (NON traité, ordre de priorité) :**
1. **Bruit BG massif** sur les 2 écrans (couche BG dégradée).
2. **Traînées / cadres glitchés** panneaux SAVE/CATCH (scramble OBJ).
3. **Glitches « venus d'autres terrains »** : DMA OBJ croisés sur régions
   VRAM partagées (preuve : tuile bumpers 372 vidée à 0, 380/388 pleines).
4. Sprites « hold » restants côté gauche écran haut.
5. (Hors scope immédiat) straddle Y=232, blend R4, HUD natif A7, son.

## 2. ARCHITECTURE EN PLACE — ce qu'il ne JAMAIS casser

**Pipeline présentation (presenter_3ds.c)** — ordre strict dans la frame :
```
if (split && !native) { 2 passes PPU : Fill+Restage+render par bande → buffers }
C3D_FrameBegin(SYNCDRAW)
native :
  GpuRender_BeginFrame(); C2D_Prepare(); C3D_DepthTest(ALWAYS, WRITE_COLOR)
  par bande : sauver IO → VOFS 0/232, DISPCNT BG0, BG3→prio3 (sauvé/restauré)
              → port_BoardSplit_Fill(band) → SceneBegin(cible)
              → GpuRender_DrawScene(worldY0, h, sx, sy, page)
  restaurer IO ; puis C3D_FrameEnd(0)   ← JAMAIS GX_CMDLIST_FLUSH
                                      (flag = suppression flush tas linéaire !)
non-split natif : GpuRender_DrawScene(-1, FRAME_H, ..., 0) ×2 (miroir).
```

**Renderer sprites (gpu_render_3ds.c) — Axe S :**
- `buildObjWindow(worldY0, height)` : 1×/bande (PAS par prio). Filtres :
  `grp->active`, `oy = gOamBuffer[id].y + (baseY & ~0xFF)` ∈ fenêtre,
  `id < 512`. La vérité Y = **le buffer, écrit chaque frame par les
  process** ; `baseY & ~0xFF` reconstruit le u8 GBA (362→106+256 ; parks
  `baseY≥470/600` naturellement hors fenêtre).
- `drawStagedObjs(prio)` → `drawOneObj(attr, oy, matBase=gOamBuffer, ...)`
  (affine M⁻¹ lue dans gOamBuffer+mm*32, flips = échelle négative, id
  décroissant = ordre GBA).
- Chemin legacy `-1` = `drawObjs(gOamMem)` pour les scènes non-split.
- Atlas 1024² RGBA5551 + cache clé `(addr/32, pal, page)` — flush par
  `C3D_FrameEnd(0)` ; reset complet en début de frame si plein.

**Caméra (Axe C — patches.json n°64) :**
- `cameraYViewport = 80` gelé dans `UpdateFrameProcess2_CameraShakeDrain_
  **MainBoards**` (motif unique grâce à la ligne `hudSpriteBaseY` qui le
  précède — le patcher exige count==1). Bonus boards = caméra normale.
  Conséquence : tous les gates `cameraYViewport <110/<168/<220/>63` de
  `UpdateFrameProcess0_DefaultSpriteState_*` toujours ouverts → les
  process d'entités (DMA gfx, positions, active) tournent chaque frame sur
  toute la table. **Si quelqu'un remet un culling par caméra → régression
  garantie « sprites morts quand bille loin ».**
- `cameraYOffset = 0` (sortie) + `baseY` monde (bille/trail/parks 600)
  = les patchs A4 d'origine, toujours valides.

**Outils (mêmes que sessions précédentes + nouveaux) :**
- `./platform/tools/build.sh all` — 64 patchs appliqués / 0 échec.
- `./platform/tools/azahar_debug.sh {run|shot [nom]|stop}` — captures dans
  `/tmp/opencode/azahar_shots/` ; **écran 2 = crop (1920,0,3840,1080)**
  (Azahar vit sur l'écran 2 ; Wayland → xdotool inutile, le portail
  capture tout le bureau).
- GDB stub `:34567` — `arm-none-eabi-gdb -batch -x script build/pinball_port.elf`.
  **Pièges payés** : (1) `dump memory` = OK, `x/Nxh` grand = **segfault
  gdb** ; (2) motifs pkill dans la propre cmdline = self-kill → utiliser
  `timeout` en arrière-plan, capture pendant que gdb vit ; (3) symboles
  fresh par `nm` après chaque rebuild (les adresses bougent) ; (4) plages
  gOamBuffer = 4096 B = 2048 halfwords ; gMain=0x0082e6f0 (décalé à chaque
  build), offsets SpriteGroup 0xB8.
- Probes utiles : `gPortGpuStats/Dispcnt/Drops`, `gPortPerf*`, `gPortNativeGpu`
  (bascule A/B PPU/natif = référence interne), `gPortOamBandCount` (né du
  staging PPU — affiche 0 en natif, **normal**).
- Captures de référence : `session_finale_s2.png` (état final), `axes_obj2`
  (test OBJ-only = technique pour séparer BG/OBJ), `r9_fixed.png` (titre).

## 3. DIAGNOSTIQUES POUR LA PROCHAINE SESSION (aucun résolu — prêt à attaquer)

**Bruit BG** — ordre d'attaque suggéré :
1. Dump `gVram` maps (0x0000/0x3000 bandes) juste avant/après
   `port_BoardSplit_Fill` (breakpoint sur `GpuRender_DrawScene`) → qui
   écrit du garbage ? Si le pool/diff est propre, le bruit vient du
   rendu BG (`drawBg` : index hors plage ? wrap `textMapOffset` ?).
2. Suspect : `port_BoardSplit_RouteVram` fusionne les écritures dynamiques
   (lumières/pieges) à chaque Fill — `gPortSplitLastWrite` donne le dernier
   addr écrit. Désactiver temporairement la fusion = test discriminant.

**Traînées panneaux (SAVE/CATCH)** :
- Technique éprouvée = poke `DISPCNT=0x1040` au draw (OBJ only) + shot →
  les panneaux sont des OBJ ? leurs tuiles/positions dans gOamBuffer.
- Scruter `y=200/244` littéraux restants dans le décomp (parks écran non
  déwrapés → sprites au mauvais Y monde).

**Mix autres terrains** :
- Liste des `OBJ_VRAM_ADDR_*` (shared.h/ruby.h/sapphire.h) vs overlaps ;
  breakpoint `port_DmaTransfer` filtrant `dest ∈ [0x06010000,0x06018000)`
  avec src inconnu → qui écrase les tuiles des autres groupes.
- Exemple déjà observé : bumpers tile372 vidée pendant que 380/388 pleines.

**Reste** : `hudSpriteBaseY=80` (chaîne HUD, si dérive → l'attaque là) ;
straddle couture (Pinball-NS = sprites injectés dans l'autre page) ;
fallback PPU (`RestageOam` intact mais non testé depuis Axe S — si
bascule `gPortNativeGpu=0` bizarre, c'est normal à vérifier).

## 4. ORDRE PROPOSÉ PROCHAINE SESSION

1. Bruit BG (bloquant visuellement) → 2. Traînées panneaux → 3. DMA
inter-champs → 4. Sprites hold gauche → 5. Diff PPU-vs-GPU (bascule A/B)
comme filet de sécurité → 6. (Axe 4) view_policy/xBRZ, blend R4, HUD A7.
Ne pas réintroduire : cap/staging en natif, culling caméra, FrameEnd
GX_CMDLIST_FLUSH, RestageOam dans le chemin natif.
