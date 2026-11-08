# HANDOFF — Pokémon Pinball RS → 3DS · Session 2026-11-04 (clôture : fixes port + branche eu-integration)

> Lis `docs/ARCHITECTURE.md` (carte), `docs/arch/` (briques), `docs/TODO.md`
> (suivi). **Structure des branches depuis cette session :**
> - **master** = le port natif US décompilé, SANS le système de langues —
>   c'est l'état « qui fonctionne très bien, car natif » (94 patches / 0
>   échec, 3DSX 7,1 Mo).
> - **eu-integration** = TOUTE l'intégration EU/langues (B2b lang_data,
>   packs 33 fichiers, écran de langue, audit M4, lift du code EU thumb,
>   patchs texte 11 slots…) + ce handoff d'avant. Le mixup
>   nom/portrait/sprite y est documenté, NON résolu, avec les données.
>   Ne pas fusionner sans avoir résolu le séquencement d'affichage.

## 1. Résultat de la session (2026-11-02/04)
> **MAJ 2026-11-08 (commit `bc51130`) — master a évolué** : intégration
> jvppbport (D15 : canvas table 256 + échelle uniforme k=240/232 + HUD extrait
> des lignes de map BG0 + fix plans BG2CNT + fix panneaux parks 180→600) =
> **126 patches / 0 échec**, 3DSX 7,1 Mo — user : « bille/couloirs corrigée,
> board pleinement jouable ». Session audio 07-11 vendorée (chaîne m4a →
> NDSP, non sonore — session dédiée à ouvrir). Dette visuelle courante :
> `docs/TODO.md` bloc (7) — ordre **P2 popup → P3 OAM → bumpers / grotte /
> torrent**. Les sections EU ci-dessous restent valables pour
> **eu-integration**.


1. **Validation `.sav` (loadUserSav, main_3ds.c) — fait, vérifié** :
   signature `POKEPINAGB` @0x268 + checksum pliant à 0xFFFF (miroir
   `save.c`), sur les 2 copies (stride 0x2A0) ; `.sav` EU rejetée propre
   (boot normal), vérifié **in-émulateur** (US injectée bit-exact au GDB).
2. **Corruption post-partie — RACINE TROUVÉE ET CORRIGÉE** : le split
   board restait armé hors board ; les écrans menu écrivent leur tilemap
   en VRAM 0x0000 = zone détournée par `port_BoardSplit_RouteVram` →
   garbage. Fix : `port_BoardSplit_Active()` ne vaut vrai qu'en
   STATE_GAME_MAIN/GAME_IDLE. Vérifié : cycle attract + banner complet.
3. **Audit M4** (`platform/tools/audit_lang_banks.py`, sur la branche EU)
   : TOUTES les copies EU par asset → **37 banques ×5** (slot_options
   stride 0x12000, HUD 0x420, travel 0x25E0, board_action 0x2420,
   bonus_clear 0x2020 ; les `*_filler` ×5 = frontières des segments de
   langue), 28 us_only confirmés, 102 banques de chaînes candidates.
4. **Découvertes EU — lift M3 du code thumb** (les fonctions EU
   consommatrices localisées par littéraux, désassemblées
   `objdump -M force-thumb`) :
   - **5 copies des fonctions de stamping, une par langue** (littéraux
     0x948CE8/CFE/D14/D2A/D40 ×2 refs chacun : init @0x25xxx + re-stamp
     @0x511xx-512xx). **L'EU duplique le code dépendant de la langue** —
     c'est ça, les 2× de taille.
   - **2 fontes par rôle** : caught = 0x623C6C, name = 0x6249AC (52/52
     entrées différentes de l'US).
   - Encodage textes EU : ASCII game où `^`(0x5E)=é, `_`(0x5F)=espace,
     `u`(0x75)=¡ (les codes 0x75+ → entrées 52-83 de la fonte via
     `c-'A'`).
   - Phrase FR = **11 s16 « EST ATTRAPE »** ; intégrée + sprite set
     étendu 10→11 (rom_2.s) + loops coordinés.
5. **Fix build majeur** : `build.sh:assemble_data` assemblait `data/*.s`
   depuis le DECOMP (lecture seule) → **tout patch de données
   (patches.json → data/*.s) était silencieusement ignoré**. Fix :
   overlay-first. Vérifié in-ELF (count=11).
6. **Instrumentation permanente** : sondes DMA région lettres
   (`gPortLetterDmaCount/LastSrc/LastDest/LastSize`, gba_dma.c) +
   observateur GDB (v4b, `/tmp/opencode/obs/`, rotation des dumps,
   décodage texte affiché) — lecture seule, sans injection clavier.
7. **Non résolu (documenté sur eu-integration)** : le mixup
   nom/portrait/sprite au catch. Données : le nom stampé = l'attrapage
   PRÉCÉDENT (MACKOGNEUR=74 stampé pendant que currentSpecies=81
   MAGNETI) → le stamp du nom de l'événement courant n'arrive pas, et
   les groupes texte restent actifs avec des tuiles périmées. La région
   lettres (FX_BASE 704+) est un scratchpad partagé (burst 8-10 Ko,
   bandeau de mode par frame, absorb/puff) — l'US séquence ces
   affichages, notre port ne reproduit pas ce séquencement (changements
   A4 : culling/caméra/OAM 512).

## 2. Décisions & leçons (consolidé)

- **Un patch appliqué à l'overlay mais pas consommé par le build = patch
  muet** : vérifier le BINARIE (nm/objdump), jamais le patcher.
- **`$sp/$pc/$lr` = registres GDB-cible** : les écraser = crash assuré
  (payé 2×). Variables : `$game`, `$cur`, jamais les réserves.
- **`.sav/.sps` ne se committent jamais** (rattrapé : sortis du commit,
  `*.sps`+`saves/` ignorés, le `.sav` tracké supprimé du suivi).
- **`both` ≠ non traduit** : l'index M1 matchait la copie EN ; l'audit
  M4 (toutes les copies) est le seul verdict.
- **L'EU = duplication par langue** (code + fontes + data), pas du
  paramétrage : toute intégration multi-langues doit refléter ça.

## 3. Structure des branches

| Branche | Contenu | Build |
|---|---|---|
| **master** | port natif US (2026-10-29) + fixes port (.sav, split gate, docs, gba_dma probes) + **intégration jvppbport 2026-11-07/08 (D15, fixes plans/panneaux)** — SANS langues | 126 patches / 0 échec, 7,1 Mo |
| **eu-integration** | tout ce qui précède + lang_data B2b + packs 33 + écran langue + audit M4 + lift EU + patchs texte 11 | 120 patches / 0 échec, 8,8 Mo — mixup affichage NON résolu |

Pour reprendre l'EU : `git checkout eu-integration` — le dossier
`/tmp/opencode/obs/` (observateur + hist) n'est PAS conservé.

## 4. Prochaines étapes (sur eu-integration)

1. **Le séquencement d'affichage** : lever le cluster EU complet
   (fonctions 0x25D44→0x26100 ×5 + re-stamps 0x511xx + leurs appelants)
   et reproduire LEUR séquencement (stamp du nom à l'entrée du trou,
   activation/désactivation des groupes aux bons moments) — le mixup = le
   stamp manquant + les groupes laissés actifs, prouvé au log.
2. **Fontes par rôle** : caught 0x623C6C / name 0x6249AC, par langue —
   extraire les 5 copies de chacune (les littéraux EU donnent les bases).
3. **Banques d'art ×5** : catch_mode_banner @0x78EF6C+k×0x4420 (« MODE
   CAPTURE »), slot_options ×5 (0x12000), HUD ×5, travel ×5,
   board_action ×4, bonus_clear ×5 — la recette packs/redirect est
   prouvée.
4. **gbarecomp (M2)** : en réserve — la M3 ciblée a suffi jusqu'ici.

## 5. Outillage

- `platform/tools/audit_lang_banks.py` : l'audit M4 (--audit des banques).
- `platform/tools/preview_tiles.py` : décodage 4/8bpp → PNG.
- `platform/tools/build_asset_index.py` : M1 + clusters de deltas.
- Observateur : `/tmp/opencode/obs/` (jetable, à recréer — voir TODO).
- GDB : `arm-none-eabi-gdb` @ /opt/devkitpro/devkitARM/bin — JAMAIS
  `$sp/$pc/$lr` en variables.
