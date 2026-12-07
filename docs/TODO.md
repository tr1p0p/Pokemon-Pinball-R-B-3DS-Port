# TODO — suivi de session

**État : v1.2 (2026-12-07).** Optimisation **FPS** livrée et validée sur N3DS :
L1 cook BG actif, L2a speedup New 3DS, L2b flush noyau direct-SVC, L2c tas
linéaire 16 Mio, L3 décode 4bpp par paires — **59 i/s** (avant ~18 i/s, signalé
par l'user). Icône .cia sur fond blanc ; titre CIA bumpé **v1.2.0 (0x420)** via
le fix du bug makerom `VER_MINOR` (piège consigné plus bas).

**Historique v1.0.1 (2026-12-01)** : version 1.0 livrée et propre — mode PLAYER,
persistance SRAM, 60 i/s, parité Ruby/Sapphire, polish de présentation.

**Suite** : [ROADMAP-1x.md](ROADMAP-1x.md) — tests/QA, meilleur gyro, vrai mode
étiré, étude exploratoire de l'écran 3D et étude de faisabilité DS/DSi.

**Ce qui suit est de l'historique** — les notes de kickoff
`SESSION-*-KICKOFF`/`-PLAN` et `arch/10` mentionnées plus bas ont été supprimées
lors du nettoyage 1.0.

Légende : `[ ]` à faire · `[~]` en cours · `[x]` fait · `[!]` bloqué / décision requise

---

## Session 2026-12-07 — optimisation **FPS / rendu** (Citro2D/3D + CPU) 🚧

> Constat terrain (N3DS, build PLAYER/`rom.gba`, mesuré via `showfps`) : **~18 i/s en mode
> normal**, ~40 avec `interpolate` — **jeu au ralenti, pas de saccades** (signalement user).
> Le travail par frame dépasse le budget 16,7 ms (période 59,7275 Hz). `interpolate` est une
> **surface de config morte** (commit a5e59b3, « config surface only ») : le 18→40 est un
> artefact de mesure (`showfps` = 1e6/`gPortPerfFrameUs`, moyenne 120 f incluant les frames de
> menu bon marché ouvertes via le panneau). Le PPU logiciel est **skippé** en release (GPU natif
> actif, `presenter_3ds.c:787-788`) : ce n'est PAS « 2 écrans GBA émulés » qui coûte.

**Recherche close (3 piliers)** : audit repo complet · rendu **jvppbport** (port PC/SDL,
patterns *pre-bake/cache par rangée*, zéro GPU — transposable = bake/cache, pas de pipeline) ·
**Citro2D / 3dbrew / emerald / zelda-tmc** ancrés sur les arbres locaux. Leviers classés :
**L1** cook BG actif sur le board · **L2** speedup + flush noyau + tas linéaire · **L3**
micro-opts décode (TMC) · **L4** `GpuStartEarly` (`C3D_FrameSplit`, 2 guards) · **L5** thread
bande 1 sur core1/2. À NE PAS faire : atlas→VRAM (TMC a mesuré-rejeté), `SYNCDRAW` global
(fix R6, re-pine 29,9 Hz), refonte du pacing.

- [x] **Phase 0 — mesurer** ✅ (LOTUS headless) : `gPortCookMade/Checked`, `gPortGpuDrops`,
  sous-étapes perf instrumentées, heap réel via `linearSpaceFree()` → `gPortLinFree`.
- [x] **L2a — speedup New 3DS** ✅ : `osSetSpeedupEnable(true)` (×2-3 CPU gratuit sur N3DS).
  Sûr pour le pacer : `svcGetSystemTick` reste à 268 MHz sous speedup — preuve : zelda-tmc-3ds
  `platform_3ds.c:147-152` pace avec `SYSCLOCK_ARM11` puis active le speedup, et
  `Platform3DS_TicksPerSecond()` (:351) renvoie toujours `SYSCLOCK_ARM11`.
- [x] **L2b — flush noyau** ✅ : wrapper `--wrap=GSPGPU_FlushDataCache` → `svcFlushProcessDataCache`
  (`cache_flush_3ds.c`). Vérifié LOTUS plateau : `gPortFlushDirect=3586`, `gPortFlushSvc=0`
  (100 % noyau, zéro repli service), `gPortFlushLinear=3538`. Recette emerald `3ds_video.c:79-128`.
- [x] **L2c — tas linéaire** ✅ : `__ctru_linear_heap_size=16 Mio` + `__system_allocateHeaps`
  version Emerald. Mesuré plateau : `gPortLinFree=8,63 Mio` libre → **7,4 Mio utilisés / 16**
  (marge large ; garder 16 — réduire ne ferait que −25 % sur le flush pour un risque board).
- [x] **L1 — cook BG** ✅ : déjà actif et efficace (`cookPrepare` ne re-cuit que les lignes
  changes ; `CookMade` faible = cache chaud, normal). 1 quad/couche vs ~1000 tuiles.
- [x] **L3 — décode** ✅ (partiel, seul opt applicable) : décode 4bpp par paires d'octets dans
  `getTileSlot` (`gpu_render_3ds.c`) — branche c256 hors boucle, plus de div/shift variable.
  **3 autres NON applicables** : bucketing OAM (sprites déjà batchés sur l'atlas, même
  depth/blend → un seul `C3D_DrawElements`, ordre prio load-bearing) ; index buffer statique
  (interne citro2d, alloué une fois à `C2D_Init`) ; `Arm11FastMemcpy` (copies 32-64 o déjà
  optimales + dépendance non justifiée).
- [ ] **L4 — `GpuStartEarly` (`C3D_FrameSplit`)** : NON retenu — Emerald l'a retiré
  (commit 63b91299e) et `gPortGpuWaitUs≈3` ici (frame CPU-bound, le GPU n'attend pas).
- [ ] **L5 — thread bande 1 (core1/2)** : NON retenu — l'enregistrement citro3d est mono-thread
  (goulot = génération de géométrie, pas le décode déjà cache) ; TMC ne threadait que le décode.
- [x] **Mesure après + validation finale** ✅ : LOTUS ✅ (build stable de bout en bout,
  plateau rendu, 0 drop) **et build PLAYER réel validé sur le N3DS de l'user : 59 i/s**
  (règles #74/#86) — **sans interpolation**. Livré en **v1.2**.
- [x] **Piège makerom payé (v1.2, 2026-12-07)** : le binaire CTR MAKEROM v0.19.0 zeroit
  toujours la version *mineure* du titre CIA. Cause racine = **collision macro/enum** :
  `version.h` définit `#define VER_MINOR 19` (la version de l'app makerom elle-même) qui
  **masque** l'enum `title_ver_index { VER_MINOR=1 }` de `user_settings.h` dans
  `user_settings.c` → `titleVersion[VER_MINOR]` écrit en index **19** (hors bornes du
  tableau `[3]`) et le minor reste 0. Symptômes : `-major 1 -minor 2 -micro 0` →
  **0x400** (v1.0.0) au lieu de 0x420 ; `-major` seul ignoré tant que `-micro` n'est pas
  présent. **Fix** : renommer les macros de version de makerom (`VER_MAJOR/MINOR/PATCH` →
  `MAKEROM_VER_*`) et rebuilder ; binaire patché installé dans `~/.local/bin/makerom`
  (backup `makerom.bak-v0.19-buggy`). Encodage titre = `(major<<10)|(minor<<4)|micro` ;
  v1.2.0 = **0x420**. **Vérifier la version dans la TMD du CIA (`TMD+0x1DC`, après la
  signature 0x140), jamais dans le NCCH** (le NCCH ne porte pas la version du titre).
- [ ] **Phase 2 — décision `interpolate`** : supprimer la ligne INTERP + la clé (lean) ou la
  câbler pour de vrai. Décision user.
- [ ] **Phase 3 — hygiène** : stub mort `port_DelayFrame`, les 2 TODO (`docs/TODO.md` +
  `docs/doc_eng/TODO.md`) qui dérivent.

| Heure | Étape |
|---|---|
| — | Build référence PLAYER OK (ELF 12M / 3DSX 9,9M). Recette Emerald (heap+flush) lue. Speedup validé sûr pour le pacer (preuve TMC). |

## Session 2026-11-19 (2) — **harnais de debug LOTUS intégré** ✅

> Référence : **`docs/LOTUS.md`** (miroir EN `docs/doc_eng/LOTUS.md`) · split de
> capacités probe live → mémoires #44/#46 · HANDOFF §8.

- [x] **MCP câblé** (`platform/tools/lotus_mcp.sh` + section `mcp` dans
  `~/.config/opencode/opencode.json`) : les 23 `tools.lotus.*` natifs dans
  chaque session — GDB (`lotus_gdb` loopback + `target remote`), sondes
  (`perf`/`logs`/`events`/`backtrace`/`state_hash`), `load_symbols` +
  `symbolize`, `run_until` (pause au frame exact), `lotus_capture` (2 écrans en
  artefacts). Smoke E2E vérifié après câblage.
- [x] **`-g1` dans `CFLAGS_COMMON`** (`platform/tools/build.sh`) : les frames du
  port résolvent file:line (était `??:?` — le DWARF de libctru masquait le
  trou). `DEBUG=1 build.sh all` frais vert, ELF 12M / 3DSX 9,8M.
- [x] **Card `pinball` ensemencée** (`pinball.cfg` + `pinball_debug.cfg` + `.sav`
  EU copiés dans le `sdmc/3ds/` de la card) — sans eux les warps sont
  silencieusement ignorés (mémoire #2).
- [x] `.gitignore` : `platform/tools/{*.AppImage,lotus/,lotus-data/}`.
- **Épinglé** : les artefacts `.bgra` sont en réalité **RGBA** (ordre des canaux
  à re-calquer sur une golden frame avant tout `frame_hash`).
- [ ] **Non adopté volontairement** : scénarios/matrix/fork/rewind/movie,
  `gpu_draws` (réserve : armer `gpu_configure` avant de jouer). Non testés :
  `surface` (adresse FB connue requise), `disassemble` (besoin `llvm-objdump`).
- [ ] **Règle de recoupement** : workers LOTUS = builds upstream à pins figés,
  pas notre `azahar.appimage` (mémoire #46) — recouper chaque constat LOTUS
  chez nous avant de le croire ; validation visuelle = utilisateur (règle #16).

## Session 2026-11-19 — lane **R5 : vérification au boot de PLUS** ✅ (title + dex corrigés ; US MOD 191/0/0 · 77/77, régression EU 146/27/0 · 78/78)

> Mené par du probing gdb Azahar en direct (stub 127.0.0.1:34567) + de la
> forensique offline de bytes (dumps ELF/ROM, décodage Morton des textures,
> diffs pack-vs-écran). Les données ont d'abord été prouvées byte-perfect de
> bout en bout ; les 2 bugs du title étaient dans la couche de présentation.

- [x] **title screen — 2 causes racines, toutes deux en présentation** :
  1. `layout_engine_3ds.c` `lvFill` capturait le fill avec le backdrop supprimé
     → palette BG **index 0** (le décode atlas le met à zéro, convention OBJ ;
     sémantique correcte des couches : idx 0 passe à ce qui est derrière)
     se retrouvait en alpha-0 par-dessus la cible noire du fill → **bandes
     noires plein écran** (PLUS tuile 0 = blanc via idx 0 ; vanilla tuile 0
     utilise des gris ≥8 → jamais atteint). `lvRender` a reçu un flag
     `backdrop` : la capture du fill composite le backdrop (sémantique GBA),
     les pièces gardent 0.
  2. `title_layout_3ds.c` logo piece `fillUnder=0` → rect noir sous la pièce ;
     les lignes idx-0 de la source de la pièce sont transparentes → **cadre
     noir autour de la bande du logo**. `fillUnder=1` est gated
     `PORT_MOD_PLUS` (vanilla pixel-identique).
- [x] **Écran de langue au boot supprimé** (`main_3ds.c`, consigne utilisateur)
  : `Port_LangDataLoad(LANG_EN)` directement — les builds US sont EN-only et
  les builds mod doivent garder leurs assets embarqués (les lang packs romfs
  ne doivent jamais les écraser). `LangSelect_Run` reste dans l'arbre,
  débranché.
- [x] **Correctif de stride `PokedexEntry` US** (`patches.json`,
  `"eu": "skip"` + `_Static_assert`) : GCC dimensionnait la struct à 0x23A
  contre 0x23C dans la ROM (`dex.inc` `.align 2` pad chaque entrée à 4) →
  dérive de 2 octets/entrée → les rangées de liste US affichaient `000` dès
  l'entrée 1 (le disasm gdb a prouvé la multiplication par la stride 570).
- [x] **Correctif de désynchronisation de la liste dex** (pile mod +
  `_Static_assert`) : `NUM_BONUS_SPECIES = SPECIES_NONE − SPECIES_CHIKORITA`
  est silencieusement devenu **48** quand le mod a monté `SPECIES_NONE` à 249
  → le wrap de scroll cassait `selected = position + cursorOffset` de
  exactement **44** (correspond au rapport des yeux). Épinglé à la formule
  indépendante de la base (= 4).
- [x] **Validé à l'œil** : title ✅ (panneau blanc + logo + menu + PRESS
  START), header = curseur ✅, chiffres rendus ✅. Chiffres dex atypiques
  (894/895, extras 001–009) = **le design propre du mod** — la ROM du mod
  duplique elle-même les numéros dex (bloc vanilla byte-identique + les
  extras portent les numéros nationaux) ; `.dexNum` n'a que 2 consommateurs
  d'affichage, aucun mapping inverse n'existe.
- [~] **Correctif bottom-up du tiroir dex** (le rewrite de
  `pokedex_layout_3ds.c` de la session précédente) est dans l'arbre et dans
  chaque build — **œil encore en attente pour le texte du tiroir lui-même** :
  une sauvegarde neuve est toute UNSEEN, le tiroir ne montre donc rien
  légitimement ; il faut une sauvegarde avec une espèce CAUGHT.
- [ ] **F4 = l'intégration « mod » restante** (ce qui a encore l'air non
  intégré) : un-anchor de la sauvegarde (`pokedexFlags[205]` dans le
  `struct Main` layout-locked) + extension `gSpeciesInfo` → noms / portraits
  / cris / persistance des espèces du mod. Jusqu'à F4 : UNSEEN forcé =
  tirets partout, par conception (commentaire de la pile).
- [ ] **Décisions ouvertes reportées** : Option A (**MOD ⇒ `BASE=us`
  seulement**, recommandé — les mods sont US-natifs, mémoire #39 ; EU MOD =
  parké/expérimental) et la **mod-function-layer** (édits de comportement →
  hooks `Port_*` d'une ligne + `mod_config.h` + gate de surface touchant le
  décomp, per `platform/tools/README_mod.md`).

---

## Session 2026-11-14/15 — lane **R3, 2ᵉ passe : le moteur de layout JVPPBPort** ✅ (2/5 écrans validés)

> Détail, méthodo GDB et pièges payés : **`docs/SESSION-R3-PLAN.md`**.
> Commits : `f690b81` (code des 4 pièces, non validé) → `4e58023` (moteur +
> field select) → `fb2767e` (R3d capture GPU). **`master` = branche unique.**

- [x] **Consolidation git** (demandée) : `eu-integration` ff-mergeé puis
  supprimé, 6 worktrees + 7 branches `hexiel/*` supprimés, rapport R3c
  (779 l.) archivé hors git dans `.hexiel/`.
- [x] **Moteur de layout porté** (`layout_engine_3ds.{c,h}`) : canvas
  **256×448 verbatim** centré (ox 72/32), `pieces` = écran GBA rendu en
  offscreen avec calques masqués puis blit sous-rect, `fill` = tuilage
  `GPU_REPEAT`, `images` = blit/rect, ordre `base → fill → tiles → images →
  pieces` = `LayoutBegin`. **Un écran = une table transcrite de `layouts.c`.**
- [x] **5 corrections de moteur, valables pour tous les écrans** : convention
  UV `v = 1 − y/texH` (blanc généralisé) · `z` hors `[0,1]` dans
  `C2D_DrawRectSolid` (quad invisible, preuve par GDB) · `0xAARRGGBB` vs
  `0xAABBGGRR` → `lvArgb` · **`lvBlit` source Y proportionnelle (`× th/ch`)** —
  causait à la fois « cadre pas rempli » ET « photo en tranche » · API
  citro2d (cibles offscreen pow2 via `TexInitVRAM`+`CreateFromTex`, pas de
  `C3D_TargetClear`).
- [x] **R3b field select ✅ validé à l'écran** : table pure de
  `layouts.c:254-382`, miniatures sur **l'art vanilla** du jeu
  (`gFieldSelectMiniFields_Gfx`, recadré 60×105 = ratio 4/7 exact du cadre,
  étiquette `y 32..40` exclue pour éviter le doublon), `LvImage.fromScreen`.
- [x] **R3d pokédex : capture repassée au moteur GPU** — `dexPixel` (un
  **deuxième** décodeur GBA, cause du fond noir) supprimé → `dexRender()`
  **dans** la frame, 6 cibles VRAM 256×128, replay conservée dans le hook.
  **9 rangées au lieu de 5 = objectif « pleine hauteur » atteint.**
- [~] **R3d reste** : texte du tiroir — **correctif dans l'arbre depuis le
  2026-11-19** (commité avec la passe de vérification R5) ; **œil en attente
  pour le texte lui-même** : une sauvegarde toute UNSEEN n'affiche aucun texte
  de tiroir par conception, vérifier sur une sauvegarde avec une espèce
  CAUGHT · portraits de rangée
  non branchés (`dexDecodePortrait` existe ; référence : `DEX_PORTRAIT_X 178`)
  · déplacer `START:TRANSMISSION` + médaille en bas à gauche (la référence
  les **masque** simplement).
- [ ] **À porter sur le moteur puis valider** : **titre (OBSOLETE : rangée EXIT
  supprimée dans `17986d0`)**, **bonus** (photo déjà réparée par `lvBlit`),
  **high scores** (R3c).
- [ ] Captures Azahar des 5 écrans + régressions (intro, jeu, pause),
  `arch/11` R3 ✅. Périmètre négatif : pas de 60 fps (R6), pas de mods (R5).

---

## Session 2026-11-14 — lane R2 **partie 3 : modes ECRAN sur le board** ✅ (GBA+ en réparation)

> Détail + protocole : **`docs/SESSION-R2-PLAN.md` §4B**.
> Commits : `f43fd1b` (modes board) · `d9ed577` (GBA+) · `86f5368`
> ( centrage device + coupe 24/24 ) — builds EU **137/26/0 · 78/78**,
> US+MOD **177/0/0 · 77/77**.

- [x] **Ligne ECRAN = 4 valeurs** (`view=0..3`, cfg + panneau + trainer) :
  ACTUEL / PIXEL-PERFECT / STRETCHED / GBA+.
- [x] **STRETCHED validé à l'écran par l'utilisateur** (« les couloirs
  sont alignés, le mode stretched semble très bien ») :
  `sx = 320/208 ≈ 1,538` en jeu → le bas ne garde que les colonnes
  **24..232** = la bordure décor de gauche + la gouttière de lancement
  (les 2 seules zones rognables de `Refs/img`) ; **dynamique pendant le
  lancement** (`ballInLaunchChute`/`launcherCharging` → `320/256`, rien
  de rogné, coulisseur visible) ; `sy = VIEW_K` commun, clear noir.
- [x] **PIXEL-PERFECT** : table 1:1 centrée **par écran** (72 haut /
  32 bas) — dérivé de la leçon ci-dessous.
- [x] **LEÇON D'ARCHI (payée, à ne plus refaire)** : l'alignement à la
  charnière se calcule en **coordonnées DEVICE** — les 2 LCD étant
  centrés sur le boîtier, leurs centres coïncident → **centrer la table
  sur chaque écran** (formule déjà utilisée par ACTUEL :
  `VIEW_TOP_OX`/`VIEW_BOT_OX`) ; `ox=0` commun décale la table de 40 px
  sur l'écran bas = couloirs cassés (bug de la 1re version, corrigé dans
  `86f5368`).
- [~] **GBA+ (valeur 3) : implémenté mais cassé à l'écran** — patch A4
  conditionnel à `gPortCameraNative` (caméra native restaurée), branche
  `Fill` des 2 bandes sans `RestageOam` + fenêtre GBA étirée 400×240 en
  haut + écran bonus C2D en bas (SCORE/HIGH/CAUGHT) — mais le render
  **natif/Citro2D** suppose des coordonnées écran que la caméra
  restaurée ne garantit pas (sprites en double, fragments de bannière).
  **Fix retenu (verdict utilisateur) : rendre GBA+ avec la logique PPU
  émulateur** (`virtuappu_mode1_render_frame`, la vraie sortie GBA) puis
  presenter le `sFrame` étiré en haut — le repli PPU existe déjà, il
  suffit de forcer `gPortNativeGpu = 0` pour ce mode ; l'écran bonus C2D
  reste tel quel.
- [x] **Test utilisateur** : Options naviguables, STRETCHED validé ;
  Azahar relancé sur chaque livraison (`azahar_debug.sh run`).
- [ ] **Reste** : réparation GBA+ (chemin PPU ci-dessus) · validation
  des items `SESSION-R2-PLAN §4A` (filtres 1/2, gyro sur console,
  rumble, showfps) · `arch/11` R2 ✅ + **ff master**.

---

## Session 2026-11-13 — lane R2 **partie 2** : code livré ✅ (validation en attente)

> État détaillé + protocole de reprise : **`docs/SESSION-R2-PLAN.md` §4/§4A**.

- [x] **Modes ECRAN** (modèle TMC `top_view_3ds.c`) : `gPortView`
  **0 UPSCALE** (360×240 uniforme 1,5× = l'ancien FIT ⇒ **défaut inchangé**)
  / **1 PIXEL-PERFECT** (240×160 1:1 centré, bas noir) / **2 STRETCHED**
  (400×240 déformé) — panneau, `pinball.cfg`, exemple de cfg et docs à jour.
- [x] **Menus en canvas 2 écrans fixe** (§1.2) : `mainState == STATE_OPTIONS`
  → canvas continu forcé (ancienne branche vue 2), gate `gPortView != 2`
  supprimé du panneau ; ECRAN ne s'applique plus qu'aux autres scènes.
- [x] **Bugs 3.1 / 3.2 / 3.3 corrigés à la racine** : panneau descendu aux
  lignes tuiles 20..23 (la **ligne 19 porte l'art du cadre vanilla** → la
  fenêtre reste vanilla-exacte), **BOX opaque** lignes 20..31 (tuile port
  #288 en idx2 = `gOptionsBackground_Pals[2]`), glyphes **opaques** (le
  vidage en tuile 31 laissait transparaître le rose du backdrop), et
  `GBA_CONT_DRAW_H = height-8` contre le `H = height + 8` de
  `BgCook_Render` qui débordait d'une tuile et **wrappait sur la ligne 0**
  (racine du fragment « OPTIONS » sur l'écran bas).
- [x] **Filtres GPU** : `C3D_TexSetFilter` **par texture** dans
  `BgCook_Render` → seules les couches cuites sont lissées (atlas texte/
  sprites intact) ; NET = défaut inchangé ; **grille LCD** = overlay tuile
  8×8 alpha en WRAP REPEAT (2 draws/frame, pas 320 rects), chemin natif
  seul. Pas de shader Pica (limite assumée).
- [x] **Touches** : **ZL→B, ZR→A**, **C-Stick→D-pad** via les bits
  `KEY_CSTICK_*` déjà dans `hidKeysHeld()` (`hidCstickRead` absent de la
  libctru), **tactile→A** — `buildKeyInput()` (`platform_3ds.c`).
- [x] **Gyro** (`hidAccelRead` accéléro ±3 px sur `wobX/tiltY`,
  hystérésis, service HID activé seulement si ON, défaut OFF) ·
  **Rumble** (hook `patches.json` → `Port_RumblePattern` sur `PlayRumble`,
  variante `eu` obligatoire, secousse visuelle à la table frames de
  `pc/input.c`, défaut OFF) · **showfps** (5e rangée du panneau + clé cfg +
  overlay citro2d police système : `fps` + `drops`).
- [x] **Builds verts** : EU standard **137/26/0 · 78/78** ; EU `DEBUG=1`
  138/26/0 ; **US+MOD 177/0/0 · 77/77**. La régression **US était cassée
  depuis la partie 1** (`gOptionsCursorPositionTable_Default` n'existe
  qu'en EU, tableau US en ROM constante) → écritures/restore guardées
  `#ifdef PORT_BASE_EU` : **relancer `BASE=us MOD=... build.sh` après tout
  patch touchant un symbole du décomp**.
- [x] **Doc** : `SESSION-R2-PLAN.md` (§3 bugs, §4 fait, §4A reprise),
  `arch/11` ligne R2, `arch/04` §4 (filtres/gyro/overlays), `arch/08`
  MAJ 13/11.
- [~] **Validation visuelle NON FAITE** — l'émulateur était occupé par
  l'utilisateur en fin de session (consigne : ne pas le lancer) :
  captures A/B « options off = vanilla exact » (le board + les autres
  scènes ; l'écran Options est volontairement en canvas), box/texte/
  fragment, curseur sur 5 rangées, filtres, gyro sur **console**.
  Knob de test : `DEBUG=1 build.sh` + `options=1` dans
  `sdmc:/3ds/pinball_debug.cfg`.
- [ ] **Clôture** : captures, `arch/11` R2 ✅, **commit + ff master**.

---

## Session 2026-11-09 — S2 : décomp EU intégré ✅

- [x] **Vérification byte-exacte** : `make compare` dans `Refs/pokepinballrsEU`
  → `pokepinballrs_eu.gba` = `b8b7881e…` = `rom.EU` (848 fct C, textes/tables
  des 5 langues en source, outils `tools/eu_port/`).
- [x] **Épinglage B0 étendu** : nouveau `platform/common/port/upstream_eu.lock`
  (commit `29ae6f4c…`, `oracle = "EU"`) + `rom_identity.py` généralisé à
  **2 verrous** (oracle déclaré par verrou ; mismatch = erreur dure —
  test négatif OK) → le hook `build.sh` vérifie les deux décomps.
- [x] **Docs** : `arch/07` §0 (M2 remplacée, gbarecomp → forks fermés),
  `arch/05` §1/§2.3/§5/§6 (double base : US = build 1.0, EU = source de
  vérité), `arch/06` §1/§4, `arch/10` (note S2), `ARCHITECTURE.md` B0.
- Décision : **pas de RE quand la source EU existe** — ordre des banques,
  e-reader, `gSpeciesInfo`, structs save se lisent au lieu de se sonder.
- Non commité : 5 docs + `build.sh` + `rom_identity.py` + `upstream.lock` +
  `upstream_eu.lock` (nouveau). `Refs/` jamais committé (agbcc copié depuis
  le décomp US, ignoré par le `.gitignore` EU).

---

## Session 2026-11-09 (2) — S3 : build sur BASE=eu (décomp EU intégré) ✅

- [x] **Commutateur `BASE`** (`build.sh`) : **`eu` = DÉFAUT** ; `us` =
  variante `MOD=` (obligatoire, garde d'erreur sinon) + banc de non-régression ;
  overlay/objets par base (`overlay-$BASE` / `obj-$BASE`) + `-DPORT_BASE_EU`.
- [x] **Pile dual-tree** : `apply_port_patches.py --base us|eu` + 34 éditions
  marquées `"eu"` dans `patches.json` — **26 sauts** (19 redirections
  `lang_data` + 7 was-caught 11 c = natifs EU : `CAUGHT_TEXT_LENGTH 11`,
  `LANG5_…`) + **8 variants** (boucle `main.c`/Port_FrameHook + 7 parks
  monde), générés par simulateur dans l'ordre d'application (ancrage
  first/last canonique `\\`, mapping de lignes) auto-vérifié rejeu US +
  comptages EU → EU **135 appliqués / 26 sautés / 0 échec**, US **161/0**.
- [x] **Layout EU +4** : `sizeof(SaveData)` 0x274→0x278 (u8 `language`) →
  `spriteGroups` **0x2F8→0x2FC** (probe offsetof) → assert `gba_ram.c`
  sous `#ifdef PORT_BASE_EU` + `spritegroup_aliases_eu.ld` (généré
  `gen_spritegroup_aliases.py --base eu`, table main.h EU périmée = annotations
  US non renumérotées → vérité = `sym_ewram` EU).
- [x] **`.sav` EU compatible sans code** : `savCopyIsValid` compile les
  offsets par base (sig @0x268 US / @0x26C EU, stride 0x2A0 identique,
  save.c EU = save.c US + `language = LANGUAGE_UNSET`) — diagnostic des
  2 formats au rejet.
- [x] **`lang_data` neutralisé en base EU** : stub `Port_LangDataLoad`,
  écran de packs sauté (`main_3ds.c`), romfs packs exclus du 3dsx.
- [x] **Builds verts** : EU **135/26/0 → 78/78 → ELF 11M → 3DSX 9,7M** ;
  régression US **161/0 → 77/77 → 8,9M**. 3dsx EU conservé
  `build/3ds/pinball-eu.3dsx`.
- [x] **Verdict runtime (utilisateur, 2026-11-09)** : **succès total** —
  dex 5 langues correctes, portraits/sprites/écrans OK, bug « traduction
  cassée » et mixup espèces disparus **à la racine** (base EU native).
  **Alpha → beta.** Restent des bugs d'affichage graphique ponctuels
  (dette `08`).
- [x] **.cia livrée** (`build/3ds/pinball.cia` 4,5 Mo — cible
  `./platform/tools/build.sh cia`, makerom + `platform/tools/pinball_cia.rsf`,
  format gist jakcron via `Refs/3dbrew`) : installable via FBI sur N3DS ;
  placer la `.sav` EU en `/3ds/pinball.sav` sur la carte SD. Repli :
  `.3dsx` via Homebrew Menu.
- [ ] **Beta sur le temps long (N3DS)** : consigner au fil de l'eau les
  bugs d'affichage restants (dette `08`) et régressions éventuelles
  (captures + notes session). L'émulateur reste le banc de reproduction.
- [ ] **Prochaine couche : mods/IPS** (`05` §7, consignée) — D
  (data par contenu) = base-agnostique ; capacity/code : PLUS validé sur
  les DEUX bases en R5 (dex EU synthétisé EN-partout par
  `gen_mod_dex_eu.py`, garde levée, conventions dans
  `platform/tools/README_mod.md`) ; reste = contrôles visuels + un futur
  « pack mod text » par langue quand un mod livre du contenu non-EN.
- [ ] **Lane 60fps** (`04` §6, étapes 0-3) : mesure sur board (sondes
  existantes), cuisson BG par bande, interpolation balle/caméra
  (prior art `Refs/pokepinballrsEU/pc/video.c`), tiers N3DS/O3DS.

---

## Session 2026-11-09 (4) — lane D : build debug / warp training ✅

- [x] **`DEBUG=1`** (`build.sh`) : macro `-DPORT_DEBUG` + pile
  `platform/common/port/patches_debug.json` (dual-tree : motifs `eu`/`us`
  pour `src/main.c`, 136 éd. EU / 162 US, 0 échec). Garde dure :
  `DEBUG=1` incompatible avec `MOD=` (ils partagent le 3e argument
  d'`apply_port_patches.py`).
- [x] **Warp training** (`platform/common/port/trainer.c`, inert sans la
  macro) : au boot (ancre `main.c` après `InitGame()`, insert `Port_DebugBoot`
  — jamais `PLATFORM_PC`), lecture `sdmc:/3ds/pinball_debug.cfg`
  (`field=` nom ou 0-7, `mode=none|catch|hatch|evo|travel|jirachi|
  bonus_hole|boss_hole`, `lang=` EU, `seed=`) → pose
  `selectedField`/`tempField`/`isBonusField`/`continueFromSave` (modèle
  `ApplyRunHeader` de `pc/hooks.c`) + `SetMainGameState(STATE_GAME_MAIN)` =
  skip boot screens. Demande de mode au board-ready (condition exacte de
  `PcHook_LoopTop` : `subState==1` + `MAIN_BOARD_STATE_DEFAULT` + champs
  principaux), port de `StartTrainingMode` (Évolution injecte Ralts).
  `.cfg` absent = retour 0 → boot normal strictement identique.
- [x] **Menu debug natif armé** : combo SELECT+↑+R →
  `gMain.modeChangeFlags ^= MODE_CHANGE_DEBUG` (bit x4, jamais levé par le
  retail), pollé par `Port_DebugPoll()` depuis `Port_FrameHook` — donc sans
  patch supplémentaire. **Fix racine au passage** : `gIoMem` (KEYINPUT)
  initialisé à `0x03FF` (« rien pressé ») — memset 0 = « toutes touches
  pressées » sur la frame 1, le combo s'armait tout seul au boot (et les
  écrans « appuyez sur une touche » voyaient une frappe fantôme universelle).
- [x] **Garde SRAM** : `gPortSramGuard` (`gba_ram.c`), posée au warp ;
  **R7 devra le tester avant d'écrire le `.sav`** (note posée dans `arch/11`
  R7).
- [x] **Trace** : console (`printf`) + `sdmc:/3ds/pinball_debug.log`
  (Azahar ne route pas l' stdout de l'app — limite connue du repo).
- [x] **Builds verts** : `DEBUG=1` EU 78/78 + US 77/77 ; build standard
  (DEBUG unset) = 135 éd. (sans la pile debug) et **zéro symbole debug dans
  l'ELF** (`trainer.o` vide, `gPortSramGuard` GC-d ; `game_loop.o` disassembly
  identique à HEAD).

---

## Session 2026-11-09 (3) — beta N3DS : diagnostics + roadmap `arch/11` ✅

Retour du terrain (.cia N3DS) + audits sous-agents (JVPPBPort, EU `pc/`,
notre chaîne présentation) → **`docs/arch/11-roadmap-beta.md`** (0.5 → 1.0,
lanes R0-R7, jalons 0.6/0.7/0.8/0.9/1.0).

- [x] **Crash HOME diagnostiqué ET fixé** : `Platform_Shutdown()` vide →
  GPU tué avec command list en vol (réf. emerald). Fix : workers PPU joints
  (`virtuappu_mode1_shutdown_workers`, premier appel de son histoire) +
  `Platform3DS_Presenter_Exit` (RenderTargetDelete attend le GPU → TexDelete
  → C2D/C3D) + `GpuRender_Exit` (atlas) + `romfsExit`. Builds verts, cia
  régénérée — **à re-tester sur console**.
- [x] **Boost N3DS du .cia** : RSF `CpuSpeed 804MHz` + `EnableL2Cache` +
  `CanAccessCore2` (ignoré par O3DS).
- [x] **« Grillage » diagnostiqué** : H1 forte = seams de quads par tuile à
  échelle fractionnaire (k=240/232, UV sans inset) ; H2 = budget quads.
  Fix de fond = **R1 cuisson BG par bande** (convergence des 2 refs :
  composer des couches, ne jamais échantillonner par tuile). H2 à trancher
  en 1 min sur console (`gPortGpuDrops`).
- [x] **Évaluations références** consignées dans `11` §2 : JVPPBPort
  (port PC/Android — kit hooks table entière, options intégrées à l'écran
  Options, pokédex capture/relayout, bonus = GBA+table atténuée) ; EU `pc/`
  (scanline sans tiles-objets, interp positions-only + seuils de coupe,
  options plate, menu avec l'art du jeu).
- [x] **Prochaine lane = R1 — ✅ livrée** (cuisson BG par bande,
  `bg_cook_3ds.c/h`) ; R4 (Sapphire) ✅ livrée aussi → jalon **0.6**.

---

## Session 2026-11-02 — Étape 1 + RACINE de la corruption post-partie ✅

- [x] **Étape 1a — validation `.sav`** (`loadUserSav()`, `main_3ds.c`) :
  signature `POKEPINAGB` @`0x268` + checksum pliant à `0xFFFF` (miroir
  `save.c`), sur les 2 copies (stride `0x2A0`) ; refus propre = log + SRAM
  à zéro + boot normal ; `.sav` EU identifiée (signature @`0x26C`).
  Vérifié hors cible ET en émulateur (US injectée bit-exact ; EU rejetée).
- [x] **Corruption post-partie CORRIGÉE (racine trouvée)** : le split
  board (`port_BoardSplit_Set(1)` à l'init Ruby/Sapphire) n'était jamais
  désactivé hors board → les écrans menu suivants (high score surtout)
  écrivent leur tilemap en VRAM `0x0000` = zone détournée par
  `port_BoardSplit_RouteVram` → avalée dans le store du split, presenter
  en 2 bandes sur maps board périmées = garbage dès l'affichage.
  Correctif `board_split.c` : split actif seulement en
  `STATE_GAME_MAIN`/`STATE_GAME_IDLE`. Vérifié : cycle attract complet
  (intro/titre/démo/high score) + re-entrées = tout propre. **Ni packs
  ni `.sav` en cause** (le plan disait « bug d'écran préexistant »).
- [~] **Parties de contrôle post-correctif** : A (EN + `.sav` US) démarrée
  (menus + board Ruby propres ; `mainState=02` = mode joueur — la remarque
  « init board → mode démo » n'est PAS reproduite sur l'état de jeu).
  Bloquée : entrée B (lancement/roulette) non reçue à
  `BOARD_INTRO_SUBSTATE_WAIT_FOR_LAUNCH` alors que A/START passent —
  piste suivante : `gMain.buttonConfigs` (la `.sav` pilote
  `SetButtonConfigInputs(buttonConfigType)`) vs masque `JOY_HELD`.
  B (FR sans `.sav`) non faite.
- [~] **Étape 2 (mixup espèces) — 2 causes sources corrigées 2026-11-02
  (nuit)** :
  1. **Mauvaise extraction (racine du mixup original)** :
     `extract_lang_packs.py` construisait `gSpeciesInfo.bin` en lisant les
     offsets US **dans la ROM EU** (octets non-coïncidents) →
     `catchIndex`/`eggIndex`/`evolutionTarget`/`speciesIdRS` garbage →
     sprites OOB (`gCatchSpriteGfxPtrs[garbage/5]`,
     `gMonHatchSpriteGroupGfx[garbage/6]`), sélection biaisée (marche
     `evolutionTarget` u8 jamais négative), crisp/cries faux. Correctif :
     record = ROM **USA** (sha1 vérifié) + nom = slot EU de la langue.
     Validé hôte : 5 packs, `bad_rest=0 bad_name=0` ; runtime GDB :
     `gLangSpeciesInfo` = ARCKO/MASSKO + têtes US.
  2. **`save_and_restore_game.c` sans redirection** (insert 112) : le
     dispatcher FX (`FX_MON_SELECTION_NAME`/`FX_MON_WAS_CAUGHT_CUTSCENE`)
     re-tamponnait les lettres depuis la table US embarquée pendant que
     `main_board_to_be_split.c` tamponnait depuis le pack FR.
  3. **RACINE UNIQUE (2026-11-09, captures gdb sur fill/restore)** :
     `sizeof(struct PokemonSpecies)` = **22 chez GCC15** (align 2) alors
     que les tables (US 205×24 = 0x1338 mesuré, pack EU 24 o) sont
     alignées 4 o par agbcc → **tous les `gSpeciesInfo[i]` lisaient en
     stride 22 = décalage 2×i**. Symptômes unifiés : `eggIndex` garbage
     (169 → `gMonHatchSpriteGroupGfx/Pals[OOB]` → pointeur mort → slot13
     zéroée = **cadre noir**), `catchIndex` garbage (→ `0x8007F54`
     unmapped = **SIGSEGV dans `LoadCatchSpriteGraphics` (restore)**),
     nom lu à cheval sur une autre fiche (cs=145 → nom lu fiche 133 =
     « VACILYS » à l'écran) alors que le portrait indexe `cs` direct →
     **portrait/nom/sprite incohérents**. Correctif : `aligned(4)` sur la
     struct (insert types.h, calque OamDataSimple/ReplayInputFrame) —
     stride 24 vérifié dans l'ELF (`24×cs`, +17/+18). Vanilla 161/0,
     MOD 175/0. **Validé écran 2026-11-09 (succès utilisateur)** : plus de
     mixup sprite/nom/portrait, cadre noir disparu, plus de crash restore.
     - SÉQUENCE (méthode) : captures gdb Azahar (`target remote :34567`,
       breakpoints = OK, dumps d'octets offline → résolution arithmétique
       des tableaux OOB → élément isolé = stride struct) — voir HANDOFF.
     - **Les portraits « ? » sont VANILLA** (pas une régression) : seul
       chemin dessinant le "?" = `PORTRAIT_STATE_EVO_PREVIEW` +
       `pokedexFlags == SPECIES_DEX_UNSEEN` (portrait_gfx index 205) —
       avant le fix, `evolutionTarget` garbage masquait les vrais flags.
  - Suspects **écartés par lecture code + données** : poids `.sav`
    full-dex bénins (`gCommonAndEggWeights=[10,10,15,15,2,0]`, flags 4 →
    poids 2, pas de div-by-0 ; `gEggLocations[...][25]` = PICHU =
    slot rare légitime) ; `gSpeciesInfo` = 205 exact (buffer pile) ;
    noms FR 100 % A-Z (lookup `c-'A'` sûr) ; ordre pick→load sprites
    correct (substates séquentiels) ; restore = post-copie snapshot.
  - Reste à confirmer **en jeu normal** (sans protocole) : cohérence
    nom/sprite/portrait sur Ruby FR ; le texte du bandeau was-caught
    (« CLTCH!!Q » vu en 02:57, avant l'insert 112) ; note : la boucle
    attract (démo) joue sur le MÊME board avec le même pipeline FR —
    ne pas confondre entité de démo et entité joueur.
- [x] **Mixup sprite/portrait — 2 mécanismes VRAM partagée corrigés
  (2026-11-02, nuit, `patches.json` 113-114)** :
  1. **Entité catch == portraits** : `CATCH_MON_ENTITY_TILES` =
     `PORTRAIT0_TILES` = tuile 101 (macros US identiques !) — la région
     101-136 appartient au dernier chargeur ; l'entité n'est (re)chargée
     que par le DMA gated `revealFrameId>2` / frames exactes du flash
     (20/24/200) / `randomSpriteVariantSeed==5` → gate manqué = l'entité
     affiche le contenu **périmé** (entité/portrait de la démo attract :
     Pichu, Torchic…). Correctif : DMA palette+tiles **dès l'activation**
     du groupe (`PlayCatchMonAppearsAnimation`).
  2. **Lettres du nom == FX_BASE** : `MON_NAME_TEXT_CHAR(0)` =
     `FX_BASE` = `TILE_INDEX(1,6,0)` (tuiles 704+) — scratchpad partagé
     avec l'art du **bandeau de mode** (re-DMA par frame,
     `all_board_banners.c:175`), burst (8-10 Ko), absorb, puff → le
     stamp unique d'`InitWasCaughtBanner` écrasé entre frames («
     CLTCH!!Q », « Vacilys » persistant au hatch suivant = tuiles du
     banner précédent). Correctif : re-stamp des 20 lettres **chaque
     frame** dans `AnimateWasCaughtBanner`.
  - Vérifié lectures code : DMA port = memcpy immédiat (ordre OK) ;
    walker hatch = re-DMA par frame (déjà robuste) ; `gEggLocations[25]`
    = PICHU (slot rare légitime) ; poids full-dex bénins.
- [!] **Divergence layout agbcc/GCC15 trouvée (non corrigée)** :
  `struct ReplayInputFrame` (3×u8) = stride **4** dans les données
  (`replay_input_*.bin` = 3600 frames × 4, octets de pad à 0) mais **3**
  compilé → le replay de la démo lit des entrées décalées/garbage. Même
  famille qu'`OamDataSimple` (`types.h`) → correctif = `aligned(4)` via
  `patches.json`. Aussi : blocs parasites sur les vignettes FIELD_SELECT
  (+ vignette Sapphire noire) et coutures blanches jonction des bandes
  board — bugs séparés à comparer aux refs.
- [x] **Piste écartée** : `sizeof(struct PinballGame)` = `0x1410` =
  correct (`game_state_*.bin` = 0x1410 utiles + 20 o padding zéro) — la
  piste « sizeof vs fenêtre SRAM `0x544` » du plan est écartée.
- [x] **RACINE « EST ATTRAP » (2026-11-04, nuit)** : `build.sh:assemble_data`
  assemblait `data/*.s` depuis le **DECOMP (lecture seule)** — les patchs
  de DONNÉES (patches.json → `data/rom_2.s`) étaient **silencieusement
  ignorés** (le sprite set 11 n'a jamais atteint le binaire, count=10
  vérifié in-ELF). Fix : `assemble_data` préfère `overlay/data/*.s` quand
  il existe. Vérifié : **count=11 in-ELF**. Leçon : un patch appliqué à
  l'overlay mais pas consommé par le build = patch muet — vérifier le
  binaire, pas le patcher.
- [~] **Suspect restant (si le 11e slot manque encore)** : budget OAM du
  restage A4 (239 candidats > 128 slots, éjection en fin d'index — les
  sprites ajoutés en fin de groupe sautent). L'observateur v3 expose
  maintenant `gPortOamBandCount` (oa0/oa1) + les flags actifs des groupes
  name/caught/entity → données pendant 1 catch + 1 hatch.
- Note Étape 4 : `Refs/board-sprites-fr-ref/` = **ROM EU officielle**
  (confirmé utilisateur) — extraction libre.
- [x] **Étape 3 — outil d'audit M4** (`platform/tools/audit_lang_banks.py`,
  2026-11-04) : TOUTES les copies EU pleine-taille par asset (fini le
  leurre `both`) → **37 banques ×5 détectées** (slot_options stride
  0x12000, HUD 0x420, travel 0x25E0, board_action 0x2420, bonus_clear
  0x2020, spheal_results 0x800 ; les `*_filler` ×5 = frontières des
  segments de langue) ; `us_only` = 28 confirmés ; **102 banques de
  chaînes candidates** (bruit graphique à filtrer). Sortie :
  `build/lang_banks_audit.json`.
- [x] **Étape 4 — 1ère vague intégrée (packs 30 → 33 fichiers, build 120/0)** :
  1. **Récap fin de ball** (`gBonusSummaryTextTemplates`, rom_2.s
     0x6B0128) : EU = 5 sections ×0x1A4 @0x94BFFC, ordre **décodé direct
     EN,FR,IT,DE,ES** (IT avant DE — règle « ordre par banque » encore !).
     Redirect + buffer 3D s8[7][3][20]. Vérifié runtime (FR chargé).
  2. **Phrase was-caught** (`gCaughtTextChars`) : **design EU DÉCODÉ du code
     (thumb @0x25D44, lift M3 ciblé sur littéraux)** : le stamp EU lit
     **11 s16** par langue (`cmp #10/ble`) depuis le début de section,
     mapping **`c-'A'`×64 sur la fonte 84 entrées**, sections partageant
     leur padding. FR = **« EST ATTRAPE » (11)** — la 1ère extraction (13,
     espaces de séparation inclus) affichait « EST ATTRA » sur 10 slots.
     Intégration coordinée corrigée sur 11 : redirect s16[11] + 4 loops
     de stamp + 3 loops de positionnement + sprite set rom_2.s 10→11.
     La catégorie d'accents = codes ASCII réutilisés 0x75+ → entrées
     52-83 de la fonte (le 'u' de l'ES = '!'/'¡' — entrée 52 rendue
     visuellement : deux barres verticales).
  3. **Fonte board EU** (`gAlphabetTilesGfx`) : 84 entrées = 52 US +
     **32 accents appendus = la catégorie spéciale FR/ES** (intuition
     utilisateur confirmée par la mesure). Commune aux 5 packs.
  - **Convention d'encodage des textes EU** (documentée) : ASCII game où
    `^` (0x5E) = é, `_` (0x5F) = espace (special-case code), `u` (0x75) =
    ¡ (ES) — les accents passent par le mapping fonte, pas par des codes
    >127.
- [x] **Vague 2 `catch_mode_banner` intégrée (2026-11-08)** : 5 copies EU
  @0x78EF6C+k×0x4420, ordre **décodé par rendu des tiles** (k0 EN ≡ US, k1 FR
  « MODE CAPTURE », k2 DE, k3 IT, k4 ES = identité LANGS) — plus d'« ordre à
  valider écran » ; pal unique EU 0x7A440C = bit-exact US. Rendu vérifié
  écran à faire par l'utilisateur (démarrage Catch 'Em mode).
- [~] **Vagues suivantes (détectées par l'audit, non intégrées)** :
  slot_options ×5 (0x12000), HUD ×5, travel ×5, board_action ×4,
  bonus_clear ×5/×15, spheal_results ×4 ; tri des 102 banques de chaînes.

---

## Session 2026-11-01/02 — packs de langues (B2b) + écran de langue + audit EU ✅
(détail : `docs/HANDOFF.md` §1-2 · plan de reprise : `docs/arch/10`)

- [x] **B2b `lang_data`** : buffers (19) + chargeur de packs (romfs, pack
  atomique, repli US embarqué bit-exact) + redirection par macros
  (`lang_data_redirect.h`, 17 inserts `patches.json`). `EN` = aucun pack.
- [x] **Écran de langue** (citro2d, à chaque boot, curseur = langue
  système) + circle pad (jeu + écran). Packs embarqués `3dsxtool --romfs`.
- [x] **Corrections d'extraction** : ordre réel des sprites titlescreen
  `[de,en,fr,it,es]` (`lang_order`), `realign_menu_words()` (grille OAM US),
  garde-fous `--verify` (CRC) + feuille de glyphes.
- [x] **`gSpeciesInfo.name`** (noms de board) extrait + intégré (packs =
  30 fichiers) — mais mélange d'espèces en hatch à diagnostiquer.
- [x] **Chargeur `.sav`** (`sdmc:/3ds/pinball.sav`, validée par le jeu) —
  le hack « dex complet » supprimé à la demande.
- [x] **Audit EU** : +8,4 Mo de couches non packagées (art par banques de
  5 langues, chaînes, tables) — leçon : `both` ≠ non traduit.
- [ ] **Étape 1** (`arch/10`) : validation de format `.sav` dans le
  chargeur + 2 parties de contrôle (EN avec `.sav` / FR sans `.sav`) →
  isole la **corruption post-partie** (bug ouvert).
- [ ] **Étape 2** : diagnostiquer le **mélange d'espèces** hatch/catch
  (sprite Pichu / nom Raichu / portrait Stalgimin).
- [ ] **Étape 3** : outil d'audit « banques par langue » (M4) → inventaire
  complet (art + chaînes + tables, ordre par banque).
- [ ] **Étape 4** : extraction + intégration par écran (modes de jeu + fin
  de ball d'abord, puis board, high score, options).
- [ ] **Étape 5** : docs (`07` leçon `both`, `README_lang_packs` matrice de
  couverture, `PIEGES.md` : 0x544 état de partie / `.sav` US-EU / `both`).

---

## Session 2026-10-30/31 — campagne PLUS (F1-F3a) + évaluation boards ✅
(détail : `docs/HANDOFF.md` §1-2 · arch/01 D14 · arch/03 §6 · arch/04 §6 · arch/05 §5-6)

- [x] **F1 identité + pipeline** : `upstream.lock` (décomp épinglé + ROM
  bâtie == oracle, hook `build.sh`), `rom_identity.py` (chargeur strict),
  `rom_profiles [mod.*]` (base/patch/sortie SHA-1 + **verdicts déclarés**),
  `apply_rom_patch.py` (IPS+BPS, cache `build/rom-patches/`, source et patch
  jamais réécrits), `classify_ips.py` (auditeur de métriques). Découverte :
  le « classe C » de PLUS était un **faux positif** (rebuild : 91,8 % des
  chunks retrouvés déplacés) → la classe est **déclarée**, jamais mesurée :
  PLUS = **B**, DX = **C** (fork « full code rewrite » déclaré).
- [x] **F2 pack data PLUS** : `extract_mod_packs.py` + `plus_regions.toml`
  (gates sha1 + frontières revalidées par ancres) → dex_extra 44 espèces
  (`0x900A20`, format US 0x23C) + portraits 255×768 (`0x550E40`, 45 neufs)
  + recettes `mods/plus_v1_1_6/recipes/` + couverture assets **98,2 %**.
- [x] **F3a capacity dex** : `MOD=plus_v1_1_6 ./platform/tools/build.sh all`
  (`patches_mod_plus.json` 14 edits, `gen_mod_rom1.py`, `-DPORT_MOD_PLUS`)
  → dex 205→249, **108 patchs/0** mod, **94/0** vanilla bit-exact, pack
  bit-exact dans l'ELF, boot Azahar OK.
- [x] **Bug trouvé & corrigé** : 5 boucles `saveData.pokedexFlags[i<NUM_SPECIES]`
  = overflow de struct SaveData en mod (corruption save) → bornées
  `NUM_SPECIES_SAVE`. Invariant payé : **struct Main verrouillée** (alias
  `spriteGroups@0x2F8`) → save dex ancré 205, saves vanilla↔mod compatibles.
- [x] **Évaluation boards (D14)** : split = sandwich logique(mur)/jeu/
  présentation, orthogonal au board — mais les 94 patchs logique vivent dans
  le mur → exécuter les ROM patchées (R0) **écarté pour les boards** ;
  display 100 % code pur écarté → retenu : **contrat GBA + GPU natif +
  décompilation ciblée (R1)**. Découverte : **6 boards bonus déjà compilés
  dans le mur** (spheal/kecleon/dusclops + légendes). Chemin 60 FPS chiffré
  (cuisson BG statiques = levier 30→60).

**Lanes actives (ordre utilisateur : boards sur deux écrans d'abord) :**

- [ ] **B1 — boards vanilla sur split** : L3 field select → exposer
  spheal/kecleon/dusclops (`*_process3` déjà compilés, data présente) →
  scènes légendes groudon/kyogre/rayquaza → **Q6** (BG3 réécrit par frame
  sur Spheal/Kyogre = le cas dur du split). Zéro mod, zéro RE.
- [ ] **B2 — perf 60 FPS** : probes `gPortPerf*` (budget 16,7 ms) →
  cuisson BG statiques par bande (versionnée VRAM, `04` §6) → réévaluer
  présentation à chaque tick sim (59,73 Hz déjà en place).
- [ ] **B3 — boards PLUS** : anatomie ROM patchée (art non-LZ à identifier,
  dispatch + `*_process3` neufs) → **décompilation ciblée** (R1) → portage
  en patches sur le mur (le split tombe tout seul).
- [ ] Side quests (non bloquants) : numéros dex glitchés (`PrintSelectedMonDexNum`
  /`PrintDexNumbersFromListPosition` = réécrits par PLUS, couverture k-mers
  21 %/9 % → portage + F3b portraits) ; P1 persistance save + P2 `craft_sav`
  (injecter `roms/(USA).sav` = testeur dex) ; F2.3 (13 assets modifiés) ;
  N1 barre magasin.
- [ ] Surveillance : parks famille (HANDOFF §6), wipe (`watch &sOrig3`
  muet), saphir (gates inversées + FX 44-47).

## Session 2026-10-29 (2) — lanciers board ✅ (détail : `docs/HANDOFF.md` §2)

Validation utilisateur : « Les blinks marchent ! Charge pikachu normale,
cadre des terrains au bon endroit, capture fonctionne ! C'est un succès ! »
— 94 patchs / 0 échec.

- [x] **L1 lanceur « sprite alpha » CLOS** : coupure x=240 = légitime GBA
  (X OAM identiques oracle/port) ; racine réelle = palette **slot 11
  partagée** (`PAL_IX_HATCH_EGG == PAL_IX_SPOINK == 11`) + 2 patchs
  `YV<170 → TRUE` déguisés en culling → restauration. Glitch ~1 s
  pendant l'envol = GBA-pur (oracle identique, visible chez nous car
  2 écrans) → **accepté par l'utilisateur**.
  **2026-12-01**: la vue table entière donnait à chaque sprite le mauvais
  slot 11. Le chemin GPU natif (`gpu_render_3ds.c`) assigne maintenant deux
  banques OBJ privées (cave/egg vs Spoink, + variante 2/5 pause) selon le
  groupe propriétaire — mécanisme `FixSharedPalette` de jvppbport.
- [x] **Grille capture** : seuil culling `baseY >= 200` (écran GBA
  160 px) en coord monde → `>= 448` sur **13 sites** (portrait/catch×2/
  launcher) — les cases (Y monde 292-333) étaient parkées à 600.
- [x] **Blinks board** : `build.sh` data assemblait avec l'include
  décomp **non patché** → macro anneau morte `0x6008xxx` ; fix includes
  overlay + guards `__ASSEMBLER__` (3 surcouches) + macro sans suffixes
  C (GAS) — **149 clés `0x0602xxxx` dans `rom_2.o`** (preuve).
- [x] **Jauge pikachu** : park GBA `baseY=180` (OAM y=164 ≥ 160 = caché)
  manqué par le sweep A4 → repos `180 → 600` ; `parks_audit` élargi
  `{160,164,168,180,184,200,244}`.
- [x] **Outillage** : `b3_compare.py` sFrame = pointeur à déréférencer ;
  recettes watch GDB légères (jamais watch sur champs qui oscillent à
  chaque frame).

- [ ] **N1. Barre UI magasin (evo shop) collée sur l'écran bas** — reste
  jusqu'à un événement « clean » (catch'em) → side quest (lanes B1-B3
  prioritaires, bloc 2026-10-30/31) ; scene à faire reproduire par
  l'utilisateur.
- [ ] **L2 placements Y restants** : famille des parks non convertis
  (liste HANDOFF §6) en surveillance via parks_audit élargi.
- Partie B IPS/data/mods → **bloc 2026-10-30/31** ci-dessus (F1-F3a
  livrés, lanes B1-B3).

---

## Session 2026-10-29 — stabilisation visuelle ✅ (détail : `docs/HANDOFF.md` §2)

Verdict utilisateur : « Quasi tout est réglé, la board s'affiche bien et
le jeu se joue, plus de ghost, évolution massive » — 30 FPS constants,
capture `session_finale_2026-10-29.png`.

- [x] **Bruit BG** : racine = `flipH`/`flipV` non-GBA dans `board_split.c` → flips GBA réels (preuve : `check_board_data.py`)
- [x] **FPS 30→20** : `ApplyBg1Art` O(dirty×cellules)×4 fills → inversé O(cellules)
- [x] **Sprites manquants** (lanceur/boxer/linoone) : gates `cameraYViewport` de `ruby_process3_entities.c` (+ saphir ×7 dont formes inversées) ouverts
- [x] **Softlock catch + cases absentes** : gel `cameraYViewport=80` supprimé (scroll bannières + seuil >138 bloqués) — positions vérifiées indépendantes de YV
- [x] **Ghosts (FX de mode en position template)** : force-TRUE A4 supprimé → sémantique GBA d'origine + culling ouvert (process0 ×14, indicateurs ×81 `hudSpriteBaseY`, edge/lanceur)
- [x] **Wipe VRAM smash BSS** (`sOrig3` zéro) : `gba_ResolveCopyDest(addr,size)` — routé seulement si ça tient dans la zone
- [x] **Durcissement pool** : 1023 / slot 0 transparent / OOM sentinelle / re-capture par zone + invariant `ZoneMapsPristine` (binaires 2 champs)
- [x] **Outils permanents** : `platform/tools/gdb/{dump_board,check_board_data,obj_state,parks_audit,dma_obj_watch}` ; 82 patchs / 0 échec

- [x] **L1. Lanceur « sprite alpha » CLOS** (session 2) : x=240 = légitime GBA ; racine = palette slot 11 + gates `YV<170` restaurées
- [ ] **L2. Placements d'éléments/animations** : certains en haut au lieu d'en bas (Y monde / straddle 232)
- [ ] **L3. Field select : éléments manquants** — scène non-split, jamais investiguée
- [x] **L4. Traînées FX_BASE** : **sans objet — plus de traînées** (constat utilisateur, session 2) ; mix DMA inter-champs = surveillé via le même outil si régression
- [ ] **L5. Validations** : cycle end-of-ball sans `sOrig3` muet (watch) / `RECAP=0` ; saphir (gates + FX 44-47)
- [ ] Puis suite plan : straddle 232 → blend R4 → HUD A7 → view_policy/xBRZ → son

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
- [x] **A3. Premier rendu** ✅ : rendu branché dans `Platform_PresentFrame()`, intro affichée **droite et aux bonnes couleurs** (rotation LCD corrigée), puis **0 pixel de diff vs mGBA** (B3 : field-select + titre)
- [x] **A4. 2 bandes** (232 + 216) + géométrie — **opérationnel** (split restagé dans la frame native, `RestageOam` 2 phases : sign-extension `yOffset` + cap dynamique 2026-10-28 ; reste straddle couture)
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
- [x] **P3. Pacer frameskip** (modèle TMC `old3ds_frame_pacer.c:92-160`) — fait, cf. P3 ci-dessus
- [x] **P4. Sprites manquants + glitches restants** ✅ **(2026-10-27, cause racine corrigée)** — symptômes utilisateur (bille = pictogramme, lanceur absent) : **`struct OamDataSimple` faisait 6 o sous GCC 15 vs 8 o agbcc** → `SpriteGroup` 0x8A au lieu de **0xB8** → les tables asm `spriteGroupAddrs` (pas littéral 0xB8 dans `data/rom_2.s`) lisaient au milieu des groupes voisins = « mix » de sprites. Fix : 10e patch (`patches.json` → `include/types.h`) `__attribute__((aligned(4)))` sur `OamDataSimple` (reproduit le pad agbcc) + **4 `_Static_assert`** dans `gba_ram.c` (8 o / `oam@0x08` / 0xB8 / `spriteGroups@0x2F8`) qui font échouer le build si un upgrade GCC recloue le layout. Validé par l'utilisateur : **« 95 % de rendu correct, plus rien de glitché, tout ce qui manquait est apparu »**.
  - [ ] **Résidu P4** : pendant le *ball save*, la bille passe **derrière le cadre** → problème de priorité de calques (OBJ vs BG / fenêtre) sur ce point précis — à traiter avec A4/A7 (ordre des couches).
- [ ] **P5. Répartition des éléments sur les 2 écrans + retouche du code** (titre logo en haut / press-start+menu en bas, HUD 3 modes — **Phase C faite**, fondations prêtes)

Mesures courtes : FPS = barre de statut Azahar (« App: N FPS ») sur `azahar_debug.sh shot`.

## Phase C — Présentation 2 écrans (Citro2D) ✅ 2026-10-27

- [x] `platform/3ds/source/presenter_3ds.c` réécrit : `C3D_Init` + `C2D_Init(128)` + `C2D_Prepare`, cibles **`C2D_CreateScreenTarget`** (haut/bas — coordonnées paysage gérées par la projection tiltée citro2d), texture `C3D_TexInitVRAM` **512×256** RGBA8 + sous-texture 240×160 (formule TMC `top=1…`), transfert `C3D_SyncDisplayTransfer(GX_BUFFER_DIM(512,256))` **à l'intérieur** de la frame (`C3D_FrameBegin(C3D_FRAME_SYNCDRAW)` → `C3D_FrameEnd(GX_CMDLIST_FLUSH)`), **TEV ABGR 3 étapes** (`configureAbgrTexEnv`, copié TMC), cache CPU `svcStoreProcessDataCache(CUR_PROCESS_HANDLE,…)` avant le DMA GPU.
- [x] **Écran bas = miroir du board** (choix utilisateur — remplacé par le HUD en A7/D8). Repli conservé : si l'init GPU échoue → ancien blit CPU (message `PHASE_C` sur stdout, jamais d'écran noir muet).
- [x] `platform/tools/build.sh` (`link_elf`) : `-lcitro2d -lcitro3d` avant `-lctru` (devkitPro citro2d 1.7.0 / citro3d 1.7.1, headers dans `libctru/include` avec `citro2d.h`/`tex3ds.h`).
- [x] **Piège payé** : `sFrame` en `.bss` (codebin à 0x0091B200) → échec **à chaque** transfert GX (`Unknown virtual address @ …`, Azahar `gpu.cpp VirtualToPhysicalAddress`) → texture vide → **les 2 écrans noirs**. Fix : `linearMemAlign(…,128)` (heap linéaire = le seul que GX sait traduire — même choix que TMC `linearMemAlign`).
- [x] Mesures : `blit_us` **23 500 → 7 866-12 858 µs** (le restant est majoritairement l'attente GPU/vsync), `render_us` 4 106-4 137 (P2 intact), `frame_us=33441` = cadence **30 FPS verrouillée** (vs 20-31 avant = non-régression ; le verrouillage à 2 variances de vsync est à creuser avec P5).
- [x] Validé Azahar (shots `phase_c_01→03`) : les 2 écrans rendent, texte droit (« SAVER »), couleurs justes (TEV OK), 0 erreur GX, 30 FPS.

## Phases suivantes (rappel du plan)
- ~~**C** : présentation 3DS (citro2d, 2 textures 512×256, TEV ABGR)~~ — **✅ faite (section ci-dessus)**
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
| 21:5x | **Constat utilisateur (reprise)** : terrain corrigé entre-temps par D1/D2/couleur/fondu — « **85 % du jeu rend correctement ; il manque juste la bille (pictogramme = swap) et le lanceur** » → P4. **Instruction : passer à la suite du plan, fini l'instrumentation/oracle — l'utilisateur fait foi.** `.gitignore` : `Refs/` retiré de l'ignore (demande utilisateur — visible pour ses prompts ; projet pas encore poussé) |
| 22:0x | **Phase C ✅** : `presenter_3ds.c` réécrit (citro2d : `C2D_CreateScreenTarget` 2 écrans, texture 512×256, transfert GX `GX_BUFFER_DIM(512,256)` dans la frame, TEV ABGR 3 étages TMC, `svcStoreProcessDataCache` avant DMA), `build.sh` `-lcitro2d -lcitro3d`, écran bas = **miroir** (choix utilisateur). **Piège payé** : `sFrame` en `.bss` codebin → `Unknown virtual address` à chaque transfert GX → 2 écrans noirs ; fix = `linearMemAlign` (GX ne traduit que le heap linéaire). Mesures : blit **23 500 → 7 866-12 858 µs**, render 4 106-4 137 (P2 intact), cadence 30 FPS (vs 20-31 avant). Validé Azahar : 2 écrans, texte droit, couleurs justes, 0 erreur GX (shots `phase_c_01→03`) |
| 22:3x | **P4 ✅ cause racine corrigée** : 4 `_Static_assert` ajoutés (`gba_ram.c`) → **`OamDataSimple` = 6 o chez GCC 15 vs 8 o agbcc** → `SpriteGroup` 0x8A vs **0xB8** → tables asm `spriteGroupAddrs` (pas 0xB8) au milieu des groupes voisins = « mix bille/pictogramme ». Fix = 10e patch `include/types.h` `__attribute__((aligned(4)))` ; build 77/77. **Validé utilisateur : « plus rien de glitché, tout ce qui manquait est apparu » → 95 % de rendu**. Résidu noté : bille **derrière le cadre pendant le ball save** (priorité de calques) |
| 23:0x | **A4 analysé, code non commencé** (contexte de session épuisé) : cartographie complète (5 sites caméra, culling seuils, VCountIntr HUD, budget OAM 364>128, formule OAM uniforme `y = yOffset + baseY`) → **brief d'implémentation complet = `docs/HANDOFF.md` §6** ; prochaine session = A4 dans l'ordre 1→6 du brief |
