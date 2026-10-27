# TODO — suivi de session

**Session** : Phase A — fondation PPU (plan `~/.opencode/plan/PLAN-2026-10-27-rendu-2-bandes.md`)
**Dernière mise à jour** : 2026-10-27 (A1+A2 faites ; Phase B : oracle gbarecomp opérationnel + `docs/PIEGES.md`)

Légende : `[ ]` à faire · `[~]` en cours · `[x]` fait · `[!]` bloqué / décision requise

---

## Axe 2(a) — Crash Azahar (`PC = 0`) ✅ CLOS

Trois bugs en cascade, tous trouvés et corrigés (détail `docs/HANDOFF.md`) :
1. `MPlayJumpTableCopy` no-op → table de 36 pointeurs jamais remplie (`blx` vers 0). Fix : vraie copie + 16 stubs `ply_*`.
2. `NUM_MUSIC_PLAYERS` castait le nom de symbole (0xD000) → boucle hors-limite ; `SetSramFastFunc` exécutait des zéros. Fix : `platform/tools/m4a_params.ld` (symboles absolus) + 4 patches SRAM (9 patches au total).
3. Relais setjmp/longjmp aller-retour : contexte suspendu du jeu écrasé entre deux frames → `pop {r4,pc}` lit 0. Fix : refonte `game_loop.c` — `Port_FrameHook` fait présentation/horloge/interrupts **inline**, retour normal dans le jeu (aucune suspension de pile).

- [x] 5. Validation : Azahar = **0 exception, 0 unmapped** (re-vérifié après A1)

## Phase A — Fondation PPU (M1 → M2)

- [x] **A1. Vendoriser `virtuappu.c` + PPU lié dans l'ELF**
  - `platform/common/ppu/src/virtuappu.c` (copie verbatim du TMC)
  - `build.sh` : `-I ppu/include` ajouté à la compilation cible 3DS
  - `virtuappu.h` : tailles console **inconditionnelles** (divergence TMC documentée — pas de backend PC, évite une enum différente selon les flags par TU)
  - Racine `--gc-sections` : `Platform_Init()` appelle `virtuappu_reset()` + `virtuappu_mode1_bind_gba_memory({gIoMem,gVram,gBgPltt,gObjPltt,gOamMem})`
  - ✅ `virtuappu_reset` + `virtuappu_mode1_bind_gba_memory` dans l'ELF ; bss 682 712 → 1 036 016 o (tampons console : frame_buffer 150 Ko + vram 96 Ko)
  - ⚠️ Note : les sections du **rendu** (`virtuappu_mode1_render_frame`…) ne sont racinées qu'à A3 (premier appel depuis `Platform_PresentFrame`) — `--gc-sections` écarte ce qui n'est pas appelé
  - ✅ Azahar post-A1 : 0 exception (10 s)
- [x] **A2. Paramétrer la hauteur du PPU** ✅ (voir journal)
  - `-DMODE1_GBA_HEIGHT=232` (blocs build.sh PPU **et** cible 3DS — cohérence inter-TU) = plafond `set_frame_geometry` ; hauteur réelle = runtime `virtuappu_registers.frame_height` (232 bande 0 / 216 bande 1 à A4)
  - `io_snapshots` était **déjà static** (19 952 o .bss à 232 — le plan avait tort) ; les **7 tableaux en pile** de `render_frame` (5 104 o) passés statics (divergence TMC documentée dans le code)
  - `mode1_obj_y_wrap_threshold()` = `max(frame_height,160)` → **232** avec frame_height 232 ✅ comportement voulu bande 1
  - Audits : `mode1_pre_line_source_for_output` (plafond 160) inutile — pas de HDMA ; usages NATIVE dans `render_affine_obj_overlay` = fonction séparée (gc-sections) hors chemin
  - ✅ vérifié via `nm -S` objet (io_snapshots 0x4DF0=19952) + préprocesseur ; Azahar 0 exception
- [~] **A3. Premier rendu** : rendu branché dans `Platform_PresentFrame()`, intro affichée **droite et aux bonnes couleurs** (rotation LCD corrigée), reste : validation 0 pixel vs mGBA (harnais B3)
- [ ] **A4. 2 bandes** (232 + 216) + géométrie
- [ ] **A5. Fond — atlas statique par bande** (décision Q1) : `gen_board_atlas.py` (598 + 493 tuiles), test hôte `test_board_atlas.c`, reconstruction de l'index avant chaque rendu
- [ ] **A6. Sprites — 2 tampons OAM, Y monde reconstruit, SANS patch** (décision Q2) : `Y monde = oamSimple->yOffset + group->baseY` (s16), élagage par bande (41/36 sur 128), duplication à cheval sur 232, gabarit caché par bande, test hôte `test_oam_band.c`
- [ ] **A7. HUD — 3 modes** (décision Q3) : rendu séparé BG0 seul 240×160 + surimpression C2D, policy dans `view_policy.c`

## Phase B — Oracle (partiellement fait)

- [x] **B1. Outil `gbarecomp_oracle` construit et validé** (ref `Refs/gbarecomp/`, licence PolyForm NC = outil externe, aucun code vendorisé)
  - libmgba 0.10.5 statique (sans PNG/ELF/ZIP/LZMA/LUA), sous-module `arm-recomp-core` initialisé, `-DGBARECOMP_BUILD_ORACLE=ON` + `-DCMAKE_POLICY_VERSION_MINIMUM=3.5` + `-DCMAKE_CXX_STANDARD_LIBRARIES=-lz` (CMake 4 + branche Linux absente)
  - ROM USA + **BIOS réel** (`~/.config/retroarch/system/gba_bios.bin`, SHA-1 `300c20df…` conforme) → boot LLE ; screenshot frame 600 = écran titre ✓
  - Protocole TCP JSON `127.0.0.1:19843` (`emu_step_frames`, `emu_screenshot` RGB888, `read_emu_*`, `emu_set_keys`, `emu_vblank_count`) ; sonde `/tmp/opencode/oracle_probe.py`
- [x] **B2. `docs/PIEGES.md`** : pitfalls applicables (phase de capture vidéo, sync VBlank, open-bus, mid-scanline, mosaïque, « OFF = octet-à-octet », fail closed, seam-free, Y monde authentifié) + exclus justifiés (cycles/waitstates/HALT — port natif frame-cadencé) + licence + recipe de build
- [ ] **B3. Harnais de diff phase-aligné** (notre côté) : sync IRQ VBlank + reconstruction des registres PPU écrits → replay 74/83 → 83/83 (méthodo `diff_video_nba.py`)

## Phase PERF — 60 Hz logique (validée 2026-10-27)

Contexte : à 20 FPS le jeu ralentit aussi — 1 loop = 1 tick = 1 VBlankIntrWait (constat TMC identique sur New3DS : rendu 50 ms = jeu à 1/3). Leviers tirés des sous-agents `Refs/zelda-tmc-3ds` :

- [~] **P1. `-O3 -flto` sur le PPU** (parity TMC `CMakeLists.txt:130-150`) — fait, + `-O3` global (CFLAGS) — gain net non prouvé (voir profil), gardé en parity
- [x] **P1b. Instrumentation** : `gPortPerf{Frame,Render,Blit}Us` (moyennes 120 f, `svcGetSystemTick`) — probe GDB ; profil : frame 58,5 ms / render 14,3 / blit 23,5 / logique+vsync ~20
- [x] **P3 (APPROUVÉ, fait). Pacer frameskip** ✅ — `platform/common/port/frame_pacer.{c,h}` (modèle TMC `old3ds_frame_pacer.c`, dette/clamp 4 périodes/max 3 sauts/sommeil compensatoire, période GBA 16,7427 ms), branché : `port_WaitForNextFrame` (frontière = BeginTick + saut sans vsync), `Port_FrameHook` (present+counter si `Platform_ShouldPresentFrame()`), test hôte **OK** (`platform/tests/test_frame_pacer.c`). **Mesure : 344 ticks/6,3 s ≈ 59,3 Hz de simulation avec seulement ~18,6 FPS présentés (1 présent / 3 ticks)** — jeu à pleine vitesse même si le rendu est lent
- [x] **P2. Multi-thread rasterizer** ✅ : `-DTMC_3DS` dans les 2 blocs de `build.sh` (avec includes libctru au bloc PPU — `mode1.c` inclut `<3ds.h>`) active la branche déjà présente dans notre copie (chunks 8 lignes, 2 workers, dispatch atomique) — `Platform3DS_IsNew3DS()` / `Platform3DS_CanUseCore1()` fournis par `platform_3ds.c` (`APT_CheckNew3DS` + quota `APT_SetAppCpuTimeLimit` candidats {80,70,50,30}, échec = mono-thread). **Mesuré : `render_us` 14 268 → 7 932 → 4 157 µs (×3,4)**, ~29 FPS présentés (vs 18,6), sim 58-59 Hz intacte, 0 exception
- [ ] **P3. Pacer frameskip** (modèle TMC `old3ds_frame_pacer.c:92-160`) : dette vs période GBA 59,7275 Hz, tick coûteux → saut présentation + saut vsync (pump seul), max 3 sauts consécutifs, clamp dette 4 périodes → **sim à 60 Hz même à 20-30 FPS** (corrige les animations lentes/figées). Testable hôte comme `old3ds_frame_pacer_test.c`
- [ ] **P4. Sprites manquants + glitches restants** (piste correctif, pas perf) : dumps OAM/PLTT/tilemap ciblés vs oracle (B3), short loop
- [ ] **P5. Répartition des éléments sur les 2 écrans + retouche du code** (phase suivante annoncée : Titre logo en haut / press-start+menu en bas, HUD 3 modes, Phase C Citro2D)

Mesures courtes : FPS = barre de statut Azahar (« App: N FPS ») sur `azahar_debug.sh shot`.

## Phases suivantes (rappel du plan)
- **C** : présentation 3DS (citro2d, 2 textures 512×256, TEV ABGR)
- **D** : zoom sharp-bilinear 2 passes (décision Q5)
- **E** : caméra/scroll/HUD/registres (§4.2 du PLAN)
- **F** : gyro, audio (agbplay_core), packaging

## En parallèle / reporté

- [ ] Mettre à jour `docs/HANDOFF.md` (journal de session) en fin de session
- [~] To-dos tenus à jour dans `docs/TODO.md` à chaque étape
- [!] Q4 échelle par défaut (FIT/PIXEL_1X/XBRZ2_CROP) — quand le rendu est visible
- [!] Q6 bonus boards (Spheal/Kyogre réécrivent BG3 par frame) — après Ruby/Sapphire

---

## Journal

| Heure | Événement |
|---|---|
| reprise | Session renommée ; crash PC=0 diagnostiqué en 3 bugs (audio jump table, symboles absolus m4a, relais setjmp/longjmp) et corrigés — Azahar 0 exception |
| — | Mode plan : PRATIQUES.md intégré, 6 sous-agents (3dbrew, TMC, sprites, BG/scroll, PPU), 3 décisions utilisateur (Q1 atlas / Q2 zéro patch / Q3 3 modes HUD / Q5 sharp-bilinear), plan rédigé |
| 07:26 | **A1 fait** : virtuappu.c vendorisé, tailles console inconditionnelles, racine gc-sections (reset+bind dans Platform_Init), PPU lié, build 77/77, Azahar 0 exception |
| 07:40 | Correctifs écran : **clignotement** (damier peint dans 1 seul des 2 buffers → peint dans les 2 à l'init) + **FPS 30** (double `gspWaitForVBlank` : jeu + plateforme → garde « 1 seul blocage VBlank/frame ») — Azahar ~60 FPS stable |
| 08:05 | **A2 fait** : `-DMODE1_GBA_HEIGHT=232` (blocs build PPU + 3DS), 7 tableaux de `render_frame` pile→static (5 104 o), wrap threshold OBJ → 232 vérifié |
| 08:16 | **Phase B** : gbarecomp analysé (2 sous-agents) → `docs/PIEGES.md` (applicables + exclus) ; **`gbarecomp_oracle` construit et validé** (libmgba statique, BIOS réel hash-vérifié, screenshot = écran titre Pinball) |
| 09:30 | **Rotation LCD corrigée** : le framebuffer haut est PORTRAIT 240×400 (`fb[X*w + w-1-Y]`, formule dérivée de `Refs/3ds-examples`) — l'ancien blit paysage tournait l'image de 90° ; **outil `platform/tools/azahar_debug.sh`** (stop/run/shot/loop timers) — intro affichée droite, couleurs justes (shots 003-007) |
| 09:37 | Probe GDB : mainState=9 (STATE_SCORES_IDLE), DISPCNT=0x1C00 (BG2+BG3+OBJ), scrolls=0, palette non vide, frame 6708 — écrans noirs = phases de transition/attract → à trancher par comparaison oracle (B3) ; écran bas vide = **normal** jusqu'à Phase C (Citro2D, refs `Refs/3dbrew` + `Refs/3ds-examples`) et A7 (HUD bas) |
| 10:17 | **Audit 2 sous-agents (port + règles GBA) → D1 + D2 corrigés** : (D1) toute DMA vers un symbole natif du jeu était **ignorée silencieusement** (~200 sites : templates OAM → sprites cassés, tilemaps → BG cassés, fondus) → `gba_ResolveCopyDest()` miroir de la source (gba_mem.c/h, gba_dma.c) ; (D2) gBgPltt/gObjPltt en .bss pas dans l'ordre GBA → DMA `PLTT_SIZE` débordait en IWRAM sans jamais écrire la palette OBJ → **bloc contigu `gPltt[512]`** + alias `gBgPltt`/`gObjPltt` dans m4a_params.ld. Vérifs : build 77/77, nm (`gPltt`=0x817db0, `gObjPltt`=0x817fb0=+0x200, `gIwram`=0x8181b0=+0x400 ✓), Azahar relancé (shots postfix_01/02 : boule+ciel BG rendus) |
| — | **Différés (audit)** : D3 cadence VCountIntr 2×/frame (shop/cutscenes), D5 `DmaCopy16` src=0 (intro.c:304), D6 DMA via regs bruts (gbplayer, dormant), D7 `CpuSet` dest 0x07000000 (link, dormant) ; D1/D2 à **valider par dumps vs oracle** (B3) par zone OAM/tilemap/PLTT |
| 15:3x | **Phase PERF** : P1 `-O3 -flto` PPU fait ; **profil instrumenté** (`gPortPerf*`, moyennes 120 f, probe GDB) : `frame_us=58521 render_us=14268 blit_us=23537` → le **blit provisoire (23,5 ms) pèse plus que le PPU (14,3)**, reste ≈20 ms = logique jeu + vsync ; `-O3` global (parity TMC) + clear bas unique à l'init : aucun gain net mesuré à ce stade (échantillon bruité 14-19 FPS) — gain structurel attendu = **P2 threads PPU, P3 pacer, Phase C citro2d** (remplace le blit) |
| 16:0x | **P3 ✅** (59,3 Hz sim mesuré, animations fluides validées par l'utilisateur) puis **P2 ✅** : `-DTMC_3DS` + `Platform3DS_{IsNew3DS,CanUseCore1}` (quota APT {80,70,50,30}) — `render_us` 14268 → **4157 µs (×3,4)**, FPS présentés ~18,6 → **~29**, sim 58-59 Hz, 0 exception — **reste : blit provisoire 23,5 ms = 67% du frame → Phase C citro2d (avec répartition 2 écrans)** |
| 15:3x | **Outils** : env GUI harnais dépouillé (DISPLAY/XDG/WAYLAND absents) → `run_azahar.sh` default `XDG_RUNTIME_DIR=/run/user/$UID` + `WAYLAND_DISPLAY=wayland-0` + plugin **wayland** natif (`AZAHAR_QT_PLATFORM=xcb` en secours) — relance validée PORT_OK ; stdout invité ≠ log hôte → perf publiées en globaux `gPortPerf{Frame,Render,Blit}Us` lus par GDB |
| 17:0x | **B3 validé** : `b3_compare.py --offset 370` (l'auto +341 était faux : ancre bytes ambiguë sur boots statiques ; vraie valeur mesurée via systemFrameCount) → **mémoire octet à octet identique** aux ticks 700/2100/3000/3500 (VRAM/palettes/OAM/IO) ; replay `300:A,700:START,900:A,1300:A` = field-select des deux côtés |
| 17:3x | **Diff pixel M2 : 0 px de différence** après 2 correctifs PPU prouvés : (1) expansion couleur `v<<3` → `(v<<3)\|(v>>2)` (mGBA) — 91 % des pixels divergeaient, delta = `v>>2` par canal ; (2) fondu BLDALPHA en 5 bits (fidèle GBATEK) → **8 bits** comme mGBA (`(a*eva+b*evb)>>4`) — panneau field-select port 120,80,40 vs oracle 127,86,41 = formule 8 bits exacte. `b3_compare.py` gagne `--offset` + dump automatique `sFrame` |
| fin | **Fin de session** — symptômes board NON traités (bille wireframe, lanceur, HUD, écran bas) : le replay n'atteint pas la board (le 2e A ne confirme pas) ; prochaine session = voir **HANDOFF §2-§4** ; repo git initialisé (66 fichiers, Refs/build/ROMs ignorés) |
