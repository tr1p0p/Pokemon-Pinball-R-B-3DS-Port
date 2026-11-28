# SESSION R7 — Pérennité des données de sauvegarde (prompt de démarrage)

> **Ce fichier EST le premier prompt de la nouvelle session.** Copier le bloc
> ci-dessous tel quel dans une session OpenCode neuve. **Prérequis : lanes
> R1-R6 livrées** (jalon 0.9) — ici seulement le volet sauvegarde de R7.

---

## Le prompt à coller

Tu es senior dev sur le port 3DS de Pokémon Pinball R&S
(/home/tripop/Dev/Pokemon-pinball-ds, branche **master**, remote = Forgejo). Cette
session exécute la **lane R7 — conservation des données de sauvegarde uniquement**
(`docs/arch/11-roadmap-beta.md`) : les données du jeu doivent survivre à une
session. Le reste de la lane (transport `.pak`/SD, doc joueur, mesure de parité) est
HORS périmètre — il reste dans la roadmap.

### État projet (30 s)

- Shim SRAM : `patches.json:184-188` redéfinit `#define SRAM 0x0E000000` →
  `((u32)gPortSram)` (+ littéral brut `patches.json:256-258` : titlescreen.c `SRAM +
  0x544`) ; `gba_ram.c:145-153` `u8 gPortSram[0x10000]` = 64 Ko BSS, RAM, jamais
  persistant — écritures SRAM directes (`WriteAndVerifySramFast` ×3), sans séquence
  flash ni piège runtime.
- Le load au boot EXISTE : `loadUserSav()`/`savCopyIsValid()` (`main_3ds.c:48-116`)
  lit `sdmc:/3ds/pinball.sav`, valide les 2 copies à `+0x4 + copyNum*0x2A0` (sig 10
  octets `POKEPINAGB`, US @0x268 / EU @0x26C, somme u16 = 0xFFFF), rejet → memset 0.
  `main_3ds.c:83-84` : copie froide à chaque boot, persistance = cette session.
- RIEN n'écrit : aucun chemin d'écriture `.sav` ; RSF `pinball_cia.rsf:24-28`
  n'accorde que `DirectSdmc` (lecture) — **`DirectSdmcWrite` doit être ajouté** (le
  commentaire l'anticipe) ; RSF unique (`build.sh:636`).
- Garde : `gPortSramGuard` (`gba_ram.c:155-159`, posée par `trainer.c` ApplyWarp) —
  tout flush DOIT tester `== 0` (« nothing saved in training mode »,
  `SESSION-D-KICKOFF.md:37-39,94-95` : `.sav` inchangé après une partie training).
  GC en build non-DEBUG (`trainer.o` vide, `TODO.md:400-407`) → flush = gardien du
  symbole (0 = autorisé).
- Réutilisation : `Config3DS_Save()` (`config_3ds.c:118-145`) : `CFG_PATH ".tmp"` →
  fopen/fprintf/fclose → `rename()` (modèle sram.c de JVPPBPort) ; réserve : pas de
  contrôle fwrite/fclose — P5 (`PRATIQUES.md`) exige de distinguer save OK et
  write/close échoué : le flush DOIT vérifier.
- Sortie prête, non consommée : `Port_TitleExitRequested()`
  (`title_layout_3ds.c:16,130,213-243`, « no SRAM write here »). Sommeil : aucun
  `aptHook` dans `platform/` — `aptMainLoop()` via `Platform_PumpServices()`
  (`platform_3ds.c:270-295`) ; `Port_FrameHook` longjmp à main() si pump = 0
  (`game_loop.c:110-138`) ; `Platform_Shutdown()` (`platform_3ds.c:258-268`) ; prior
  art `upstream/emerald-3ds` `3ds_platform.c:24-45`.
- TAILLE tranchée : flush **0x8000 octets** — toutes les fixtures font 32 Ko :
  `saves/pokemon-pinball-ruby-and-sapphire.34836.sav` (US, sig @0x268),
  `...34767.sav` (EU, sig @0x26C), seeds live `~/.local/share/azahar-emu/sdmc/
  3ds/pinball.sav` + carte LOTUS `platform/tools/lotus-data/sessions/cards/
  pinball/sdmc/3ds/pinball.sav` ; 64 Ko restent en RAM (sur disque = non standard).
- Côté jeu (`upstream/pokepinballrsEU` @29ae6f4 `src/save.c`) : 2 copies stride
  0x2A0 ; `SaveFile_WriteToSram()` incrémente `saveChangeCounter` puis réécrit les
  deux ; `SaveGameToSram()` écrit `gCurrentPinballGame` @SRAM+0x544 ; `hasSavedGame`
  @0x544 → titre sans save si absent. Déclencheurs : high_scores.c, options.c:621,
  language_select.c:198, pokedex.c:937/971, field_select.c:248, suppression du save
  au titre, pause SAVE→CONTINUE (`all_board_pinball_game_main.c:828`) ;
  `saveChangeCounter` ∈ `gMain_saveData` → déclencheur flush périodique.
- Vérification : LOTUS PRIMARY = carte `sdmc/` invitée persistante
  (`docs/LOTUS.md:24-29,42-47`, seedée) ; `lotus_run_until`, `lotus_debug`,
  `lotus_gdb`, `load_symbols` — symboles résolus dans l'ELF.

### Lecture obligatoire (ordre)

1. `docs/arch/11-roadmap-beta.md` §3 — ligne R7 : périmètre dedans/dehors ;
2. `docs/SESSION-D-KICKOFF.md` — rationale de la garde + acceptation training ;
3. `platform/3ds/source/main_3ds.c` — `loadUserSav()` (côté load) ;
4. `platform/common/port/gba_ram.c` + `patches.json` — shim SRAM, garde ;
5. `platform/3ds/source/config_3ds.c` — modèle `Config3DS_Save()` ;
6. `platform/tools/pinball_cia.rsf` — `DirectSdmc` actuel, write à ajouter ;
7. `upstream/pokepinballrsEU/src/save.c` — copies, checksum, compteur ;
8. `docs/PRATIQUES.md` P5 + `docs/LOTUS.md` (harnais).

### Spécification R7 (ordre interne)

1. **Flush `.sav`** : écrire **0x8000 octets** de `gPortSram` vers
   `sdmc:/3ds/pinball.sav`, atomique `.tmp`+rename modèle `Config3DS_Save()`,
   contrôles fwrite/fclose/rename selon P5 — échec d'écriture observable (log min.).
   64 Ko restent en RAM.
2. **Points de flush** : (a) sortie propre — consommer `Port_TitleExitRequested()`,
   flusher à la sortie HOME AVANT dépose du présentateur ; (b) sommeil — câbler
   `aptHook` OU poller APT dans `Platform_PumpServices()` — choix à justifier ; (c)
   périodique — ~30 s, si `saveChangeCounter` a bougé depuis le dernier flush.
3. **Garde** : conditionner tout flush à `gPortSramGuard == 0` ; faire du flush
   gardien du symbole (builds non-DEBUG arrêtent de le GC'er ; 0 = autorisé) ;
   training n'écrit jamais — `.sav` octet-identique après une partie.
4. **RSF** : ajouter `DirectSdmcWrite` à `FileSystemAccess` de
   `platform/tools/pinball_cia.rsf` (RSF unique — usage par `build.sh`).
5. **Côté load** : garder `loadUserSav()` ; re-tester les deux formats (US @0x268 /
   EU @0x26C selon BASE) ; `.sav` corrompu/étranger rejeté proprement (chemin
   existant : rejet → zéro → save neuf).
6. **Vérification** (concrète) : LOTUS primary — jouer jusqu'à un save réel (high
   score/pause-SAVE) → HOME/sommeil → relire l'hôte `.sav` (diff av/après) →
   relancer, CONTINUE avec l'état attendu ; aller-retour `.sav` via émulateur, deux
   sens ; octet corrompu → rejet propre ; training → `.sav` inchangé. Sonder
   `gPortSramGuard` via `lotus_debug {read_memory}` (symboles résolus dans l'ELF
   courant — debug vs normal).

### Validation / livrables

Une sauvegarde survit à kill/relance (HOME + sommeil), `.sav` 32 Ko GBA portable
(aller-retour émulateur, 2 sens), rejet propre si corrompu, training n'écrit jamais,
écritures échouées détectables, docs à jour (arch/11 R7-P1 fait — **uniquement P1,
pas toute la ligne R7** ; entrées TODO/HANDOFF ; `docs/MANUAL.md:30-40` reformulé
UNIQUEMENT si la feature atterrit), commit + push Forgejo. Périmètre négatif : pas
de transport `.pak`/SD, pas de réécriture du manuel sauf l'avertissement
persistance, pas de parité, pas de nouvelle feature, pas d'extdata (`UseExtSaveData`
reste false), pas de netlink.

---
*(Généré 2026-11-28 — `231113a`.)*
