# Pokémon Pinball Ruby & Sapphire — Port 3DS / DS

**Statut** : **v0.9.0 publiée le 2026-12-01** (`4bc2e6b`) — port jouable, mode d'exécution PLAYER (ROM GBA du joueur découverte sur la SD par taille + code du jeu + SHA-1). Les sections ci-dessous décrivent la feuille de route historique ; DS non prioritaire.
**Licence** : GPL-3.0-or-later (hérité de VirtuaPPU / zelda-tmc-3ds).
**Plateforme prioritaire** : 3DS (`.3dsx` / `.3ds` / `.cia`). Le DS est une cible secondaire.

---

## 1. Principe directeur

Le port est une **réécriture native**, pas un émulateur. On ne cherche pas à exécuter
le code ARM du jeu : on recompile **les mêmes sources C** du décompil avec un
compilateur moderne (`arm-none-eabi-gcc`), et on réimplémente le matériel GBA
(registres, DMA, BIOS, PPU) en C pour que le jeu s'exécute sur du matériel 3DS/DS.

```
        ┌──────────────────┐          ┌──────────────────┐
        │  pokepinballrs   │          │  zelda-tmc-3ds   │
        │  (décomp, C pur) │          │  (PPU, afficheur, │
        │  77 fichiers .c  │          │   upscale, audio) │
        └────────┬─────────┘          └────────┬─────────┘
                 │ sources C                     │ couche port
                 ▼                               ▼
        ┌──────────────────────────────────────────────────────┐
        │  platform/common/  (portable 3DS + DS)               │
        │   port/  — mémoire GBA, DMA, BIOS, PPU, présentation │
        └──────────────────────────┬───────────────────────────┘
                                   │
                    ┌──────────────┴──────────────┐
                    ▼                             ▼
            ┌───────────────┐            ┌───────────────┐
            │  platform/3ds │            │  platform/ds  │
            │  libctru      │            │  libnds       │
            │  PICA200      │            │  (plus tard)  │
            └───────────────┘            └───────────────┘
```

`upstream/pokepinballrs/` reste **inchangé** : c'est l'oracle de référence. Le port
applique des correctifs lors de la copie (`platform/tools/apply_port_patches.py`),
jamais dans l'original.

---

## 2. Faits établis (vérifiés, pas supposés)

### 2.1 Le jeu

| Élément | Valeur vérifiée |
|---|---|
| Écrans | **un seul** écran GBA 240×160 (BG0-BG3 texte + OBJ, caméra verticale) |
| Board | **448 px** de haut (Y 0..447), 240 px de large — 56 rangées de tuiles × 8 px, confirmé par dump du tilemap `ruby_board_bg3_tilemap.bin` (4096 o, lignes 0..55 non vides) |
| Caméra | scroll Y borné à [100, 356] (Ruby) / [76, 356] (Saphir), centrée sur la bille |
| Physique | **déjà en coordonnées monde** (`positionQ8` Q24.8, `positionQ1`, `positionQ0`) — la caméra n'entre jamais dans la physique ni dans la collision |
| Sprites | position écran = monde − caméra, écrite explicitement par chaque entité |
| Collision | 100 % en coordonnées monde (`PixelWalkCollisionDetection`, ½ px/pas) |
| HUD | ancré à l'écran (`gBG0TilemapBuffer`, `REG_BG0VOFS = 352`), **ne suit pas** la board |
| Entrées | 5 actions logiques : 2 flippers + 3 axes de tilt (`include/constants/pinball_inputs.h`) |
| Flippers | pivots Y = 384, drain Y = 448, billes au repos Y ≈ 369 |
| Trous de capture | Ruby Y 141..149, 214..226, 68..86 ; Saphir Y 172..180, 183..199 ; trou central Y 279 |
| Recyclage VRAM | anneau de 22 rangées de tuiles (176 px) + `gScrollTileUpdateTable` (35 entrées) |

**Conséquence majeure** : le gameplay n'a **pas** besoin d'être réécrit. Ce qu'il faut
réécrire, c'est la **caméra** et le **placement des sprites**.

### 2.2 Chaîne de référence (l'oracle)

`upstream/pokepinballrs` se recompile **bit-à-bit identique** avec agbcc :

```
sha1 = 9fec81ce2c5df589e0371a0bf2f92a5fe8db730b
```

C'est l'oracle : toute modification du décomp doit préserver ce hash. Le port, lui,
compile les mêmes sources avec GCC moderne — c'est une chaîne **distincte**, avec
ses propres corrections.

### 2.3 Le PPU de zelda-tmc-3ds

`upstream/zelda-tmc-3ds/src/port/ppu/` (VirtuaPPU, GPL-3.0-or-later) est **vendoré** dans
`platform/common/ppu/`. Il couvre exactement le profil de Pinball :

- mode 0, 4 BG texte, tilemaps 256×512 (`size_flag = 3` → 64×64 tuiles) ✔
- mosaïque BG et OBJ ✔
- OBJ en mapping 1D ✔
- OBJ affine ✔
- blending ✔

Pinball n'utilise **ni** les fenêtres **ni** l'affine BG (`REG_BG2PA`…`REG_BG3Y`
sont écrits **zéro fois** dans `src/`) ⇒ le PPU est réutilisable tel quel.

Limites connues du PPU (à lever pour notre split) :
- `render_min_x` est câblé à 0 → **pas de viewport vertical** ;
- `mode1_pre_line_source_for_output()` renvoie −1 au-delà de la ligne 160 → pas de HDMA au-delà ;
- `mode1_obj_y_wrap_threshold()` dépend de la hauteur de frame → relevé à 232, le
  pliage Y des sprites change ;
- les buffers sont dimensionnés par `MODE1_GBA_WIDTH` / `MODE1_GBA_HEIGHT` ⇒ il faut
  `MODE1_GBA_HEIGHT ≥ 232` partout.

### 2.4 Ce que zelda-tmc-3ds ne fait PAS (et qu'on n'a donc pas à reproduire)

TMC **n'a jamais rendu plus de 160 lignes** : le mode `MODE1_GBA_HEIGHT=180` a été
tenté et **abandonné** (« the engine's main loop fundamentally assumes 160-line
frames »). Son mécanisme de *shadow tilemap* sert à inventer des colonnes que le
moteur n'a jamais streamées — **inutile ici** : une table de pinball n'a pas de
« monde streamé », tous les pixels existent déjà en VRAM GBA.

En revanche on **réutilise** : le rendu dans un buffer externe à pas explicite
(`virtuappu_mode1_set_output_buffer`), la politique de présentation pure et
testable hors-hôte (`top_view_3ds.c`, 39 lignes), l'upscaler **xBRZ** (`port_upscale.h`),
le double buffering, le nettoyage de cache obligatoire avant transfert.

---

## 3. Décisions d'architecture (validées)

| # | Décision | Justification |
|---|---|---|
| **D1** | Affichage **split en 2 bandes** de la board, écran haut = bande haute, écran bas = bande basse | demandé explicitement ; supprime le zoom caméra |
| **D2** | Frontière à **Y = 232** | aligné tuile ; garde le trou de capture Ruby B (214..226) entier dans la bande haute, le trou central (279) et les flippers (384) dans la bande basse ; `ballInLowerHalf` passe de 244 à 232 |
| **D3** | **Suppression de la caméra** : toutes les positions écran deviennent absolues (Y monde) | le board est entièrement visible, plus de scroll ni de clipping par `cameraYViewport` |
| **D4** | **Recyclage de tuiles supprimé** : on rastérise 2 bandes fixes | la GBA recyclait 22 rangées (176 px) pour tenir dans 64 Ko de VRAM ; en 3DS on rasterise 240×232 directement |
| **D5** | **Physique et collision inchangées** | déjà en coordonnées monde ; c'est le cœur du gameplay, on n'y touche pas |
| **D6** | ~~Assets **re-liés dans l'ELF** (pas de ROM en data)~~ — **révisé v0.9.0** : la ROM du joueur est découverte sur la SD (taille + code du jeu + SHA-1) et chargée dans les stubs du ELF, avec cache `gamedata.bin` | simple, le jeu lit ses propres symboles ; laisse la porte ouverte à la ROM Europe multilingue plus tard |
| **D7** | **xBRZ ×2 puis recadrage** pour l'affichage | pixel-art net ; implique de voir une sous-partie de la bande (voir §5.2) |
| **D8** | HUD : **3 modes implémentés**, choix dans les options ; défaut = **écran bas** (comme le jeu GBA) | le joueur garde ses repères |
| **D9** | Tactile : **non utilisé** | les 2 touches restent les flippers ; pas de réassignation |
| **D10** | Gyro 3DS → les 3 axes de tilt du jeu | mapping naturel ; gimmick optionnel, absent sur DS |
| **D11** | Son via **`agbplay_core`** (MP2K, LGPL-3.0) mixé en CPU puis envoyé au **DSP** de la 3DS, pas d'émulation PSG | l'API est m4-compatible ⇒ le jeu appelle `m4aSongNumStart` sans modification ; même format que les 249 morceaux ; le DSP est fait pour ça (`3dbrew` documente `dsp::DSP`) |
| **D12** | Licence **GPL-3.0-or-later** | imposée par VirtuaPPU |
| **D13** | **Cible prioritaire : 3DS + ROM USA** (8 Mo, une langue, sha1 `9fec81ce…`). La ROM Europe (16 Mo, 5 langues) ne vient qu'**après** une version stable. **Cible DS non prioritaire.** | la décompilation couvre la ROM USA et son comportement est vérifiable bit-à-bit ; la ROM Europe n'est pas couverte par la décomp (pas de strings multi-langues). **v0.9.0 (2026-12-01) : cible 3DS livrée, DS toujours non prioritaire** |
| **D14** | Boards sur deux écrans : contrat GBA conservé, boards mod **portés en source** (détail : `arch/03` §6) | un binaire modifié ne contient pas nos patchs : recomp = split perdu sauf ré-implantation par binaire |
| **D15** | **Vue statique (2026-11-08)** : canvas table **256×448** (32 colonnes, modèle `upstream/jvppbport/` CC0), bandes centrées à **l'échelle uniforme k=240/232** (même échelle sur les 2 écrans), **HUD extrait** des lignes de map BG0 (score rows 62-63 → bas de table rangées 420..435, timer rows 11-12 → (216,8) écran haut), popups = couche écran au spot monde (**P2**), priorités = registres jeu (aucune force) | captures `upstream/img/` = cible de rendu vérifiée ; choix utilisateur = aspect des captures (pas d'étirage 400/320) ; D7/XBRZ2_CROP reste un mode optionnel (Axe 4) |

---

## 4. Le split en 2 bandes — géométrie et gameplay

### 4.1 Découpage

```
Y monde
  0 ┌──────────────────────────────────┐
    │  BANDE HAUTE  (0 .. 231)          │  → écran HAUT 3DS (400×240)
    │  • rampes, Whiscash, Chikorita     │     la caméra est dans cette zone
231 ├──────────────────────────────────┤  ← frontière (Y = 232)
    │  BANDE BASSE  (232 .. 447)        │  → écran BAS 3DS (320×240)
    │  • flippers (384), drain (448),    │     le joueur regarde ici
    │    slingshots, trou central (279)  │
447 └──────────────────────────────────┘
```

Largeur 240 px dans les deux cas.

### 4.2 Ce qui change dans le code du jeu

La liste exacte, par fichier, avec l'ordre d'intervention :

| # | Fichier | Modification |
|---|---|---|
| 1 | `src/all_board_process2.c:8-90` | `InitFrameProcess2_CameraShakeDrain_AllBoards` : plus de caméra ⇒ initialiser les décalages à 0 |
| 2 | `src/all_board_process2.c:92-179` | `UpdateFrameProcess2_CameraShakeDrain_MainBoards` : supprimer le suivi de bille, le deadzone ±80, le lissage |
| 3 | `src/all_board_process2.c:171-174` | plus de copie du scroll vers `bgOffsets[1]`/`[2]` |
| 4 | `src/all_board_process2.c:420-487` | `ProcessMainBoardBallDrainAndLaunch` : le drain (448) doit rester visible en bande basse |
| 5 | `src/all_board_process7.c:51-57` | seuil `ballInLowerHalf` 244 → **232** |
| 6 | `src/all_board_process7.c:18-102` | rendu de la bille : `baseY` devient absolue ; choisir la bande selon Y monde |
| 7 | `src/all_board_process7.c:145-206` | traînée de la bille : idem (elle n'utilise aujourd'hui que `cameraBaseY` → incohérence existante à corriger) |
| 8 | `src/all_board_process4.c:58-91` | flippers : position absolue, bandés sur la bande basse |
| 9 | `src/all_board_process0_sprite_init.c:37-101` / `:126-189` | le culling par `cameraYViewport` disparaît (tout le board est visible) |
| 10 | `src/util.c:68-96` | `LoadSpriteSets` : plus de masquage Y à 8 bits par caméra ; deux passes ou OAM unique |
| 11 | `src/main.c:305-331` | `DefaultMainCallback` : écrire les registres pour **deux** plans de rendu |
| 12 | `src/all_board_setup.c:210-244` | `UpdateScrollingBackgroundTiles` : supprimé (D4) |
| 13 | `src/all_board_setup.c:77-201` | `loadFieldBoardGraphics` : plus d'initialisation de l'anneau de scroll |
| 14 | `src/all_board_pinball_game_main.c:210-295` | `SetupDisplayRegistersForField` : adapter la config BG aux 2 bandes |
| 15 | `include/gba/defines.h:90-95` | `BOARD_ROW_OFFSET` / `BOARD_ROW_COUNT` / `WRAP_ROW` / `BG_ADDR_FOR_BOARD_WRAP` : obsolètes |
| 16 | `src/save_and_restore_game.c:125,128,208,211` | sauvegarde/restauration : adapter aux nouvelles valeurs d'offset |

**À NE PAS TOUCHER** (déjà en coordonnées monde) :
`src/all_board_process6_collision.c:628-767` (`PixelWalkCollisionDetection`,
`CheckFlipperCollision`), `src/ruby_collision.c:16-109`, `src/sapphire_collision.c:101-159`.

### 4.3 Points d'attention gameplay

1. **Les flippers doivent toujours être visibles.** En GBA, quand la bille est en
   haut (Y 141), la caméra masque les flippers (Y 384). Avec le split, les flippers
   sont **toujours** sur l'écran bas ⇒ le joueur garde son repère. C'est le principal
   gain du split.
2. **Le seuil `ballInLowerHalf`** (244 → 232) est utilisé par la collision
   (`ruby_collision.c:124`, `sapphire_collision.c:109`) pour choisir la couche de
   collision. Le passer à 232 doit rester cohérent avec le fait que les bumpers
   (Y 144..186) sont en bande haute.
3. **Le trou central** (éjection à Y 279) est en bande basse ⇒ visible en permanence.
4. **Budget OAM** : 84 SpriteSets = 364 entrées pour un maximum de 128 sur GBA. Le
   culling par `cameraYViewport` le maîtrisait. Sans caméra, il faut un culling par
   **bande** (une passe par bande) ou un tri par bandes. La 3DS a de la marge en VRAM
   (128 sprites hardware restent la limite du PPU ⇒ on cullera par bande).

---

## 5. Présentation 3DS

### 5.1 Chaîne de rendu cible

```
bande haute 240×232 ─┐
                       ├─→ PPU (rastérise la bande) ─→ framebuffer ABGR8888 (pitch explicite)
bande basse 240×232 ─┘                                    │
                                                            ├─→ vue HAUT : xBRZ ×2 → 480×464 → recadrage 400×240
                                                            └─→ vue BAS  : xBRZ ×2 → 480×464 → recadrage 320×240
                                                                                      │
                                                                    C3D_SyncDisplayTransfer → 512×256
                                                                                      │
                                                                    C2D_DrawImage → cible 240×400 (haut) / 240×320 (bas)
```

### 5.2 La tension à trancher : ×2 contre « tout voir »

Une bande fait **232 px** de haut. À ×2, elle fait 464 px, mais l'écran 3DS n'en
affiche que **240**. Il est donc **mathématiquement impossible** de voir une bande
entière de 232 px en ×2 pixel-perfect sur un écran de 240 px.

Conséquence : le mode ×2 est un **zoom**. Il montre 120 px sources de hauteur
(200 px de largeur sur l'écran haut, 160 sur l'écran bas).

Le port implémente donc une **politique de vue paramétrable**, testable hors-hôte
(sur le modèle de `top_view_3ds.c` de TMC) :

| Mode | Comportement | Voit toute la bande ? |
|---|---|---|
| `FIT` (défaut) | la bande est mise à l'échelle pour remplir l'écran (non entier) | **oui** |
| `PIXEL_1X` | 1:1 centré, bandes noires | **oui** |
| `XBRZ2_CROP` | ×2 xBRZ puis recadrage, recadrage vertical piloté par la bille | non (zoom) |

La politique est **une fonction pure** (entrée : dimensions de la source, de la
cible, mode ; sortie : rectangles source/cible) → testable sur l'hôte, comme TMC.

**Décision (2026-11-08, D15)** : le mode courant n'est ni `FIT` (remplir
chaque écran, ni l'échelle commune) ni `PIXEL_1X` : c'est **l'échelle
uniforme `k = 240/232`** (hauteur de la bande haute) appliquée aux 2
écrans, table centrée ⇒ couture alignée, aspect = `upstream/img/`.
`view_policy.c` (common/view) n'est pas branché sur ce chemin : réconcilier
en Axe 4 (y ajouter un mode `UNIFORM`).

**Résolu (v0.9.0)** : l'échelle uniforme `k = 240/232` reste le défaut ;
`view_policy.c` n'a pas été branché (Axe 4 livré sans mode `UNIFORM`).

### 5.3 Pièges PICA200 à respecter (tous documentés dans TMC)

- Le framebuffer est **ABGR8888** (le **rouge est dans le canal alpha**) : écrire du
  RGBA normal donne un écran rouge. Il faut les 3 étapes TEV `ConfigureAbgrTextureEnv`.
- La destination d'un `C3D_SyncDisplayTransfer` doit toujours être **512×256**.
- `C3D_SyncDisplayTransfer` **ne bloque pas** dans une frame ; le vrai blocage est
  `C3D_FrameBegin`.
- `C3D_FrameBegin` **sans timeout** gèle le thread principal si le GPU se bloque.
- Le filtrage linéaire.sample le bord droit ⇒ **texels de garde obligatoires**.
- L'indicateur `compact` doit être **identique à tous les appels**, sinon le pitch
  ne correspond pas à la stride de peinture ⇒ image corrompue.
- `C3D_TexInitVRAM` en échec est fatal pour l'écran haut.

---

## 6. Axes d'action

### Axe 0 — Socle technique ✅ **FAIT**

- Chaîne agbcc du décomp : rebuild **bit-identique** (sha1 `9fec81ce…`).
- `gcc-c++` et `libpng-devel` installés ; outils hôtes (`gbagfx`, `preproc`,
  `ramscrgen`, `scaninc`, `wav2agb`, `gbafix`) compilés.
- **Note v0.9.0** : ces prérequis ne concernent que la machine de compilation —
  la version publiée n'embarque aucune ROM ; le mode PLAYER la découvre sur la
  SD de la console.
- Surcouche d'en-têtes GBA générée : `io_reg.h` (136 accesseurs → `gIoMem`),
  `syscall.h`, `macro.h`, `gba_c_defines.h`.
- Couche port : `gba_mem.c`, `gba_dma.c`, `gba_bios.c`, `gba_lz77.c`, `fatal.c`.
- **`ArcTan2`, `Sqrt`, `LZ77UnCompWram` bit-exacts** vs BIOS GBA
  (dump matériel retrointernals : **393 216 points, 0 écart**).
- **77/77 fichiers** du jeu compilent avec GCC moderne + surcouche.
- PPU vendoré dans `platform/common/ppu/`.
- Build 3DS de test validé (`.3dsx` + `.smdh`), **stub GDB d'Azahar validé
  bout-en-bout**.

### Axe 1 — Assemblage des assets + build 3DS ✅ **FAIT**

1. Générer les règles d'assets pour la chaîne port (`.incbin` vers les mêmes
   fichiers générés par le décomp).
2. Assembler `data/rom_1.s`, `data/rom_2.s`, `data/sound_data.s` et les
   `src/*.s` (sauf `crt0.s` et `libagbsyscall.s`, remplacés par la couche port).
3. Écrire le script de link (`platform/tools/link_port.ld`) : EWRAM/IWRAM en RAM
   normale, `.rodata` depuis les `.incbin`.
4. CMake 3DS (`platform/3ds/CMakeLists.txt`) : `ctr_create_3dsx`, `ctr_generate_smdh`.
5. **Premier jalon** : un `.3dsx` qui démarre dans Azahar, avec le stub GDB
   branché sur `AgbMain` — c'est la **priorité n°1** du projet.

### Axe 2 — PPU : rendre une bande ✅ **FAIT**

1. Porter `port_gba_mem.c` → lier `gIoMem/gVram/gBgPltt/gObjPltt/gOamMem` au PPU.
2. Neutraliser `REG_KEYINPUT` avec un buffer d'entrées logiciel.
3. Faire tourner `AgbMain` jusqu'au premier rendu.
4. Comparer le framebuffer obtenu à une **capture de référence** du jeu original
   (mGBA / image de la ROM USA) — le PPU doit être pixel-identique.

### Axe 3 — Split en 2 bandes (D1-D5) ✅ **FAIT**

1. Constantes de découpe (`platform/common/port/board_split.h`) : 448 px, frontière 232.
2. Faire rastériser au PPU une bande de 232 lignes (`MODE1_GBA_HEIGHT = 232`) :
   - ajouter un **viewport vertical** au PPU (`render_min_y`) ;
   - traiter `mode1_obj_y_wrap_threshold()` ;
   - vérifier les buffers dimensionnés par `MODE1_GBA_HEIGHT`.
3. Rasteriser la bande 1 (Y 0..231) puis la bande 2 (Y 232..447).
4. Supprimer la caméra et passer les positions de sprites en absolu (liste §4.2).
5. Vérifier : la bille, les flippers, les trous de capture sont tous au bon écran.

### Axe 4 — Présentation 3DS ✅ **FAIT**

1. Vendorer l'upscaler xBRZ (`src/port/port_upscale.h` de TMC).
2. Écrire la politique de vue (`platform/common/view/view_policy.c`) + tests hôte.
3. Présentateur 3DS : cibles 240×400 (haut) et 240×320 (bas), transfert 512×256,
   TEV ABGR, texels de garde, double buffering.
4. Modes `FIT` / `PIXEL_1X` / `XBRZ2_CROP` sélectionnables.

### Axe 5 — Gameplay ✅ **FAIT**

1. Bille, traînée, flippers : placement absolu + sélection de bande.
2. Culling OAM par bande.
3. HUD : 3 modes (bas / haut / dupliqué) + entrée dans les options du jeu.
4. Trous de capture, animations, bannières, panneaux (portefeuille/magasin).
5. Table de correspondance touches 3DS → `KEYINPUT` GBA (actif-bas).

### Axe 6 — Gyro / tilt (D10) ✅ **FAIT**

1. Lecture gyro 3DS via `hid` (accéléromètre + gyroscope, `HID_Shared_Memory` offsets
   0x108 / 0x158 documentés dans 3dbrew).
2. Calibration à l'allumage (position de repos).
3. Conversion en `PINBALL_INPUT_TILT_LEFT/RIGHT/UP`.
4. Option dans le menu, désactivée par défaut.

### Axe 7 — Son via `agbplay_core` (D11) ✅ **FAIT (voie remplacée par m4a/NDSP)**

**Voie choisie le 2026-10-27 : `agbplay_core`** (pas de conversion MP2K, pas
d'émulation du PSG GBA).

1. Vendoriser `upstream/zelda-tmc-3ds/src/third_party/agbplay_core/` dans
   `platform/common/audio/agbplay_core/` (+ `LICENSE`, `COPYING.LESSER`).
2. L'API est **m4-compatible** (`m4aSoundInit`, `m4aSongNumStart`,
   `m4aMPlayAllStop`, `SoundMixer`, `Rom::LoadFromBufferRef`) ⇒ le jeu appelle
   `m4aSongNumStart` sans modification.
3. Le format MP2K est **identique** à celui des 249 morceaux de `sound/songs/` :
   construire la « ROM » agbplay attend (table + en-têtes) à partir de
   `data/sound_data.s`.
4. Le mixer produit du PCM 16 bits → l'envoyer au **DSP 3DS** (`dsp::DSP`).
   Étudier `3dbrew` → `dsp::DSP` / `dsp::H264` (banque de sons) et NSPC.
5. Câblage : `m4a.c` du décomp est remplacé par un adaptateur (comme
   `port_m4a_backend` + `port_m4a_stubs` chez TMC).
6. agbplay est du **C++20** : ces fichiers se compilent en `-std=gnu++20`, le
   reste du projet reste en C11.

### Axe 8 — Empaquetage ✅ **FAIT**

`.3dsx` (homebrew launcher) → `.3ds` (cartouche) → `.cia` (installable).
Outils : `3dsxtool` ✔, `smdhtool` ✔, `makerom` ✔ (`~/.local/bin/makerom`),
`bannertool` ✔ (**compilé localement** dans `platform/tools/bin/`, v1.2.3).

### Axe 9 — Cible DS ⬜ — **NON PRIORITAIRE**

Repoussé explicitement le 2026-10-27 : la priorité est un **build 3DS stable avec
la ROM USA**. `libnds` + `calico` manquants, et ne seront pas installés pour
l'instant. Contraintes connues : ARM9 à 67 MHz ⇒ le PPU logiciel sera probablement
trop lent ⇒ il faudra soit un PPU optimisé, soit un rendu 2D natif (BG/OBJ DS) au
lieu du PPU GBA. **Décision à prendre quand la 3DS sera stabilisée.**

---

## 7. Arborescence

```
platform/
├── common/
│   ├── port/          couche portable : mémoire GBA, DMA, BIOS, LZ77, split board
│   │   ├── include/gba/   surcouche d'en-têtes (io_reg, syscall, macro, defines)
│   │   └── patches.json   correctifs appliqués à la copie du décomp
│   ├── ppu/           PPU VirtuaPPU vendoré (GPL-3.0-or-later)
│   └── view/          politique de présentation (view_policy) + upscale
├── 3ds/
│   ├── source/        libctru : affichage, entrées, gyro, audio, boucle
│   └── CMakeLists.txt
├── ds/               cible DS (plus tard)
├── tests/            tests hôte (sans SDK) : BIOS, politique de vue, split
└── tools/            générateurs : io_reg, patches, vérification des drapeaux DMA
docs/                 PLAN, ARCHITECTURE, HANDOFF, décisions
upstream/             références inchangées
```

---

## 8. Points à trancher plus tard

**Tranchés le 2026-10-27** :

1. ~~**Voie audio**~~ → **`agbplay_core`** (voie b), mixée vers le DSP 3DS.
2. ~~**Cible prioritaire**~~ → **3DS + ROM USA** d'abord. La ROM Europe
   multilingue viendra **après** une version stable. Le décomp ne contient pas
   les strings européennes : il faudra alors re-lier les assets avec les offsets
   Europe ou charger la ROM comme data (approche TMC).
   **✅ v0.9.0 : fait — la ROM joueur est découverte sur la SD et chargée dans
   les stubs du ELF.**
3. ~~**Cible DS**~~ → **non prioritaire**, repoussée.
4. **Mode « PLUS »** (ROM modifiée 16 Mo) : hors périmètre de la décompilation.
5. **Bonus / arènes bonus** : ces boards sont conçus pour l'écran GBA unique ; les
   transposer sur 2 écrans est moins pertinent. Décision d'étendue à prendre —
   **secondaire**, le gameplay Ruby/Sapphire passe en premier.

**Encore ouvert** :

6. ~~**Échelle d'affichage par défaut**~~ → **tranché (v0.9.0)** : échelle
   uniforme `k = 240/232`, confirmée à l'écran.

---

## 9. Jalons

| Jalon | Contenu | Validation |
|---|---|---|
| **M0** | Socle technique | ✅ fait : décomp bit-exact, 77/77 compilent, BIOS bit-exact |
| **M1** | `.3dsx` qui démarre | ✅ fait : Azahar charge le `.3dsx` + port GDB ouvert (crash du 1er rendu corrigé ensuite) |
| **M2** | Premier rendu PPU | ✅ fait : framebuffer pixel-identique à la référence |
| **M3** | Split 2 bandes | ✅ fait : bille et flippers sur le bon écran |
| **M4** | Présentation 3DS | ✅ fait : échelle uniforme `k = 240/232`, image nette sur les 2 écrans |
| **M5** | Gameplay complet | ✅ fait : partie jouable de bout en bout |
| **M6** | Options (HUD, échelle) + gyro | ✅ fait : menu d'options étendu |
| **M7** | Son DSP | ✅ fait : musique + effets (NDSP au taux natif) |
| **M8** | Empaquetage | ✅ fait : `.3dsx` / `.3ds` / `.cia` |
| **M9** | (optionnel) DS | ⬜ non prioritaire — `.nds` |
| **M10** | v0.9.0 — mode d'exécution PLAYER | ✅ livré 2026-12-01 (`4bc2e6b`) : ROM SD identifiée par SHA-1, cache `gamedata.bin`, UID CIA `0xFF000` |
