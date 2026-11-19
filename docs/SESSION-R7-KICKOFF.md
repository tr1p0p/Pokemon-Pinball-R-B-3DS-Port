# SESSION R7 — Pérennité & 1.0 : SRAM persistante, engine ABI, parité, packaging (prompt)

> **Ce fichier EST le premier prompt de la nouvelle session.** Copier le bloc
> ci-dessous tel quel dans une session OpenCode neuve. **Prérequis : lanes
> R1-R6 livrées** (jalon 0.9) ; c'est la lane finale vers 1.0.

---

## Le prompt à coller

Tu es senior dev sur le port 3DS de Pokémon Pinball R&S
(/home/tripop/Dev/Pokemon-pinball-ds, branche **eu-integration**). Cette
session exécute la **lane R7 — pérennité & 1.0** (`docs/arch/
11-roadmap-beta.md`) : la donnée ne doit plus se perdre, le transport
`.pak`/SD devient possible, le joueur a une doc, la parité est mesurée.

### État projet (30 s)

- BASE=eu défaut, R1-R6 livrées (cuisson BG, options/filtres/gyro, écrans
  UI, mods, 60fps). La sortie HOME est propre (fix 2026-11-09) mais
  **aucune donnée n'est persistée** : `loadUserSav` lit `sdmc:/3ds/
  pinball.sav` au boot, rien n'est écrit (P1 dette assumée).
- Le `.cia` (RSF `platform/tools/pinball_cia.rsf`) n'accorde que
  `DirectSdmc` (lecture) — **`DirectSdmcWrite` requis pour P1**.

### Lecture obligatoire (ordre)

1. `docs/arch/05` §5 (couche I), `docs/arch/06` §3-4 (recettes + **engine
   ABI** : digest CRC sur path+size+crc de tous les fichiers de données,
   embarqué `abi.bin`, vérifié au chargement — « divergence = échec
   explicite »), `docs/arch/11` §3 R7 ;
2. **Prior art persistance** — `Refs/jvppbport/JVPPBPort/src/{sram.c:86-112
   (écriture atomique .tmp+rename), save_and_restore_game.c:246-297
   (PortSaveGameInProgress : snapshot l'état live, simule le unpause du
   SAVE, écrit SRAM, RESTAURE l'état live — pour sauver une partie en
   cours), platform.c:428-468 (InBackground : save au passage en
   arrière-plan)}` ; notre `platform/3ds/source/main_3ds.c`
   (`loadUserSav`, `Platform_Shutdown` appelé avant `gfxExit`) ;
   `platform/common/port/gba_ram.c` (`gPortSram`), le jeu écrit le save
   dans `gPortSram` via le patch `SRAM → gPortSram` ;
3. Lifecycle 3DS : `aptHook` ONSUSPEND/ONSLEEP/ONEXIT (modèle emerald
   `3ds_platform.c:24-45` — non câblé chez nous, optionnel mais utile à
   P1) ; checksum/signature du save : le jeu re-valide lui-même (save.c).
   **Harnais de debug (ajouté 2026-11-19)** : `docs/LOTUS.md` — les outils MCP
   LOTUS (logs/events/perf/backtrace/state_hash, `run_until`, captures,
   `lotus_gdb`) sont actifs dans chaque session ; pour P1 l'écriture atomique
   `.tmp`+rename et le contrôle `gPortSramGuard` se sondent via
   `lotus_debug {read_memory}` / gdb sans attacher notre vieux stub.

### Spécification R7 (ordre interne)

1. **P1 — flush `.sav`** : écrire `gPortSram` (0x10000) vers
   `sdmc:/3ds/pinball.sav` (a) à la sortie (HOME — AVANT
   `Platform3DS_Presenter_Exit`), (b) au sommeil (APT hook), (c) périodique
   léger (ex. toutes les 30 s si saveChangeCounter a bougé — le compteur
   existe dans le save) ; écriture **atomique `.tmp`+rename** ; RSF
   `DirectSdmcWrite` ; re-tester les deux formats de load (US/EU par base) ;
2. **Save d'une partie en cours au HOME** (option, si P1 vert) : port
   `PortSaveGameInProgress` via patches dual-tree (le HOME = sauvegarder
   comme le SAVE du pause puis quitter — choix produit, le documenter) ;
3. **Engine ABI** (`06` §3) : générateur du digest (build-time, sur tous
   les fichiers de données embarqués/extraits), `abi.bin` embarqué,
   vérification au boot → échec explicite lisible ; prérequis du transport
   `.pak`/SD (mods text packs futurs) ;
4. **CI légère** : script qui build les deux bases + `MOD=` et exécute les
   checks existants (`rom_identity check`, `a4_budget_vram`, fixtures
   IPS/BPS corrompues pour `apply_rom_patch.py`, tests `strict_profiles`) ;
5. **Parité F5** : captures console (screenshot.sh) vs oracle sur les écrans
   clés, matrice écrite ;
6. **Doc joueur** : README install (.cia via FBI / .3dsx via Homebrew
   Menu), `.sav` (US pour BASE=us, EU pour BASE=eu), contrôles par défaut +
   mapping options, options expliquées ; release note.

### Validation / livrables

Une partie sauvegardée survit à un kill/relaunch (test HOME + sommeil +
batterie), `.sav` GBA portable (injectable dans un émulateur), ABI échoue
proprement si on corrompt un fichier, CI verte, doc joueur relue, docs
(`11` R7 ✅, `05`/`06` état, TODO/HANDOFF), commit + ff master. Périmètre
négatif : pas de nouvelle feature de jeu, pas de netlink, pas de replay
(enregistrement/rejeu — option future documentée seulement).

---
*(Généré 2026-11-09 — `7039c95`.)*
