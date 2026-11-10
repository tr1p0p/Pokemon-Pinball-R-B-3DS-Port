# SESSION D — Build debug : warp training + menu debug natif (prompt de démarrage)

> **✅ LIVRÉ 2026-11-09** — build : `DEBUG=1 ./platform/tools/build.sh all`
> (garde dure : incompatible `MOD=`) ; cfg : `sdmc:/3ds/pinball_debug.cfg`
> (`field=ruby|sapphire|dusclops|kecleon|kyogre|groudon|rayquaza|spheal`
> ou 0-7, `mode=none|catch|hatch|evo|travel|jirachi|bonus_hole|boss_hole`,
> `lang=` (EU), `seed=`) ; **en jeu, sur board** : combo **SELECT+↓+R** =
> **menu Training in-game** (modèle `pc/ui.c` BuildTraining/BuildTrainingModes :
> liste des 8 boards → 8 entrées de mode, A = OK, B = retour/fermer ;
> lancement auto du board en mode) ; combo **SELECT+↑+R** = menu debug natif ;
> trace : `sdmc:/3ds/pinball_debug.log` ; code : `platform/common/port/
> trainer.c` + `patches_debug.json` (1 édition `main.c` dual-tree). Sans
> `.cfg` : boot standard identique.

> **Ce fichier EST le premier prompt de la nouvelle session.** Copier le bloc
> ci-dessous tel quel dans une session OpenCode neuve. **Prérequis : aucun**
> (indépendante du rendu — utile à R1/R4 et à toutes les sessions suivantes ;
> à faire tôt). Commit de référence : `e74df28` ou postérieur.

---

## Le prompt à coller

Tu es senior dev sur le port 3DS de Pokémon Pinball R&S
(/home/tripop/Dev/Pokemon-pinball-ds, branche **eu-integration**). Cette
session crée la **lane D — build debug** (`docs/arch/11-roadmap-beta.md`) :
un build du jeu qui permet d'aller **directement** dans n'importe quelle
zone — **les boards bonus surtout** — et d'enclencher les modes (Catch,
Hatch, Évolution, Travel, Jirachi, bonus hole, boss hole), pour déboguer
vite. Rien n'est sauvegardé en mode training.

### État projet (30 s)

- BASE=eu défaut, builds verts (EU 78/78, US 161/0). Le mur de patchs existe
  sur les deux bases ; patches **dual-tree** prouvés
  (`apply_port_patches.py --base`, variants `"eu"` générés).
- **La donnée n'est pas persistée aujourd'hui** (P1 pas fait : `loadUserSav`
  lit `sdmc:/3ds/pinball.sav`, rien n'écrit) → « nothing is saved » est
  gratuit ; on pose quand même le garde pour que R7 (flush) le respecte.
- Le jeu contient **déjà un mode debug natif** : bit `MODE_CHANGE_DEBUG`
  (x4) de `gMain.modeChangeFlags` + menu debug (déplacement de balle,
  vitesse — `debugMenuCursorIndex`).

### Lecture obligatoire (ordre)

1. `docs/arch/11-roadmap-beta.md` §3 (où s'insère D) + `docs/PRATIQUES.md` ;
2. **Le modèle à porter** — `Refs/pokepinballrsEU/pc/hooks.c` :
   `SetTrainingHeader` (L212-228 : `sPending.field`, `isBonusField = field >=
   FIELD_BONUS_START`, langue forcée si UNSET), enum `TRAIN_*` (L225-227 :
   TRAIN_CATCH/HATCH/EVOLUTION/TRAVEL/JIRACHI/BONUS_HOLE/BOSS_HOLE),
   `StartTrainingMode` (L229-262 : `RequestBoardStateTransition
   (MAIN_BOARD_STATE_*)` ; Évolution **injecte un party** : Ralts + target
   depuis `gSpeciesInfo`), garde SRAM `Host_SetSramGuard` (posé au start,
   retiré dans `EndRun`), `RunCommand`/`CMD_TRAINING`/`CMD_PLACE_BALL`
   (L364-432) ; menu associé : `pc/ui.c` `BuildTraining`/`BuildTrainingModes`
   (L399-413 — pour la future box R2) ;
3. **Le debug natif du jeu** —
   `Refs/pokepinballrsEU/src/all_board_mode_change_and_debug_menu.c`
   (L42-127 : `MODE_CHANGE_DEBUG`, menu balle/vitesse) +
   `include/main.h` (commentaire struct Main : « x4 debug mode »,
   `debugMenuCursorIndex` @0x10) — **chercher où `MODE_CHANGE_DEBUG` est
   levé normalement** (combo retail ?) pour l'armer proprement ;
4. **Anchors d'insertion** : `Refs/pokepinballrsEU/src/main.c` L42/44/51/56
   (les `PcHook_SkipBootScreens/_AfterBoot/_LoopTop/_AfterKeys` du build EU)
   — **NE PAS définir `PLATFORM_PC`** (leurs blocs `#ifdef PLATFORM_PC`
   contiennent des réécritures x86 : DmaSet, sections RAM, waits VCOUNT —
   faux pour nous) : écrire nos propres inserts `Port_*` aux mêmes ancres,
   en variants `eu`+`us` ;
5. Notre couture : `platform/common/port/game_loop.c` (`Port_FrameHook`),
   `platform/3ds/source/main_3ds.c` (`Platform_UpdateInput` → REG_KEYINPUT),
   `platform/common/port/gba_ram.c` (`gPortSram` — le jeu y écrit le save
   via le patch `SRAM → gPortSram`), constants `include/constants/fields.h`
   (`FIELD_RUBY 0 … FIELD_SPHEAL 7`, `FIELD_BONUS_START 2`).

### Spécification D

1. **`DEBUG=1`** dans `build.sh` (composable `BASE=eu|us` ; incompatible
   `MOD=` au début — garde dure) → `-DPORT_DEBUG` + pile
   `platform/common/port/patches_debug.json` (dual-tree, motifs à écrire
   pour les deux arbres — `main.c` EU ≠ US) ;
2. **Warp training** (`platform/common/port/trainer.c`, ~150-250 l) : au
   boot du jeu (première frames, avant/à l'écran titre), lire
   `sdmc:/3ds/pinball_debug.cfg` (`field=kyogre|ruby|…0-7`, `mode=none|
   catch|hatch|evo|travel|jirachi|bonus_hole|boss_hole`, `lang`,
   `seed` éventuel) ; poser `gMain_saveData.language` (skip l'écran de
   langue), `selectedField`, `isBonusField`, l'état vers le jeu, puis
   `RequestBoardStateTransition` au moment board-ready (⚠️ **vérifier que
   `RequestBoardStateTransition` existe dans nos deux arbres** — sinon
   répliquer via `gMain.modeChangeFlags`/transitions équivalentes, en le
   documentant) ; trace console lisible ;
3. **Menu debug natif armé** : combo de touches (proposition : SELECT+↑+R)
   → `MODE_CHANGE_DEBUG` (patch 1-2 edits) ;
4. **Skip boot screens** : 1 patch à l'ancre main.c (intro sautée) ;
5. **Garde SRAM** : `gPortSramGuard` (port) posé en training — et déjà
   respecté par le futur flush R7 (note dans `arch/11` R7) ;
6. Combo clavier en secours si le `.cfg` est absent (nothing configured =
   boot normal identique au build standard).

### Plan de travail

0. Lire docs+refs ; grepper `RequestBoardStateTransition`/`MODE_CHANGE_DEBUG`
   dans les deux arbres ; mini-plan dans le rapport ;
1. `build.sh DEBUG` + pile dual-tree minimale (skip boot d'abord — gain
   immédiat) ;
2. trainer.c + cfg + warp field-only (les 8 boards) ;
3. modes de training (catch/hatch/evo/travel/jirachi/bonus/boss) ;
4. menu debug natif armé ;
5. Validation : `DEBUG=1` vert aux 2 bases, warp de chaque board + chaque
   mode sous Azahar (captures), `.sav` inchangé après une partie training,
   build standard strictement inchangé (DEBUG unset), verdict console
   utilisateur ; docs (`11` lane D ✅ + note R7, kickoffs R1/R4 pointent vers
   l'outil, TODO/HANDOFF), commit style dépôt + ff master.

### Périmètre négatif

Pas de replay/savestates (option future), pas d'overlay debug (ball/collision
— EU `pc/ui.c` L1357-1417, noté comme extension), pas de R2/R3/R5/R6, pas de
toucher au rendu (la session R1 parallèle le fait), pas de `PLATFORM_PC`.

---
*(Généré 2026-11-09 — après `e74df28`. État « 30 s » à rafraîchir si des
lanes ont avancé entre-temps.)*
