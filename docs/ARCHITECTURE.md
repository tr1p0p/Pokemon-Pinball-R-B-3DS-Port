# Architecture — Port 3DS de Pokémon Pinball (Ruby & Sapphire)

*Document d'index — refactorisé en session 2026-10-30 : chaque brique de
l'architecture a son fichier dans `docs/arch/`. Ce fichier = carte du projet.*
*Références : `docs/PLAN.md` (décisions D1-D13), `docs/TODO.md` (suivi),*
*`docs/PRATIQUES.md` (règles du code), `docs/HANDOFF.md` (passage de session).*

## 1. Le projet en une phrase

**Port natif 3DS** (pas un émulateur) : la décompilation pret `upstream/pokepinballrs`
est recompilée pour l'ARM11 ; la couche `platform/` remplace le hardware GBA
(mémoire, DMA, entrées, rendu GPU Pica200) et compose la table 240×448 sur les 2
écrans 3DS (split à Y=232).

## 2. Carte des documents

| Doc | Brique |
|---|---|
| [`arch/01-vision-et-decisions.md`](arch/01-vision-et-decisions.md) | Vision, principes, décisions D1-D13, invariants, ordre de travail |
| [`arch/02-jeu-overlay-patchs.md`](arch/02-jeu-overlay-patchs.md) | Le jeu : décomp → overlay → `patches.json` (94 subs), invariants de layout |
| [`arch/03-memoire-split-board.md`](arch/03-memoire-split-board.md) | Machine GBA : `gba_mem`/`gba_ram`, split board, monde absolu, parks, culling, NoSplit |
| [`arch/04-rendu-presentation.md`](arch/04-rendu-presentation.md) | Pipeline de frame, rendu natif GPU (Axe R), fallback VirtuaPPU, présentation, perf |
| [`arch/05-rom-identite-mods-ips.md`](arch/05-rom-identite-mods-ips.md) | **Partie B/1** : identité ROM (profils SHA-1), pipeline IPS, taxonomie des hacks, mods source |
| [`arch/06-donnees-recettes-langues.md`](arch/06-donnees-recettes-langues.md) | **Partie B/2** : couche données (tiers A/B/C), recettes, engine ABI, langues runtime, séquencement B0-B4 |
| [`arch/07-extraction-eu-gbarecomp.md`](arch/07-extraction-eu-gbarecomp.md) | **Partie B/3** : extraction ROM Europe par décompilation gbarecomp vs base US (mesures + workflow) |
| [`arch/08-etat-dette-et-outils.md`](arch/08-etat-dette-et-outils.md) | État, journal des sessions, dette ouverte, outils |
| [`arch/09-session-2026-10-30-extraction-eu.md`](arch/09-session-2026-10-30-extraction-eu.md) | **Session 2026-10-30 (Partie B)** : extraction EU réalisée → 5 packs de langues générés, outils, structures EU mesurées, hypothèses, **plan d'intégration B2b** |
| [`arch/10-plan-couverture-traductions-eu.md`](arch/10-plan-couverture-traductions-eu.md) | **Plan de reprise** : couverture réelle des traductions EU (banques par langue), bugs ouverts (corruption, mélange d'espèces, `.sav` US/EU), étapes 1→5 — *largement supplanté par la base EU native (S3)* |
| [`arch/11-roadmap-beta.md`](arch/11-roadmap-beta.md) | **ROADMAP 0.5 → 1.0** (2026-11-09) : état beta N3DS, diagnostics (crash HOME fixé, grillage → R1 cuisson BG), évaluations JVPPBPort / pokepinballrsEU `pc/`, lanes R0-R7 + jalons 0.6/0.7/0.8/0.9/1.0 |

## 3. Les deux moitiés du projet

**Partie A — le port (statut : ~95 % rendu stabilisé, 30 FPS)**
Jeucode inchangé (overlay `02`) → machine GBA + split (`03`) → rendu GPU natif
(`04`) avec fallback PPU. *Priorité déclarée 2026-10-31 : **les boards sur les
deux écrans** (D14,* `03` *§6) — ordre en cours :* **B1 boards vanilla sur
split** (spheal/kecleon/dusclops + légendes déjà compilés, field select L3,
Q6 BG3/frame) → **B2 perf 60 FPS** (mesure + cuisson BG, `04` §6) → **B3
boards PLUS** (décompilation ciblée) ; side quests : numéros dex, save
persistance, N1 magasin, straddle, R4 blend, A7 HUD, son — suivi
`docs/TODO.md`.

**Partie B — gestion de ROM, mods & langues (démarrée le 2026-10-30, F1-F3a
livrés ; le code des mods se porte via les lanes B1-B3 de la Partie A)**
Modules s'ajoutant **sans toucher** au jeu ni au rendu :

```
B0 identité ROM (rom_profiles.toml stricte, upstream*.lock US+EU)  → 05 §M1   [✅ 2026-10-31 : upstream.lock + rom_identity.py hook build.sh → ✅ 2026-11-09 S2 : upstream_eu.lock, décomp EU = source vérité 07 §0]
B1 pipeline IPS/BPS build-time + classify_ips (verdicts A/B/C)  → 05 §M2   [✅ 2026-10-31 : apply_rom_patch.py + classify_ips.py]
B2 extraction par recettes + engine ABI (hook build.sh)         → 06 §3-4   [PARTIEL : build_asset_index + recettes ; reste hook build.sh + ABI]
B2b couture lang_data (buffers textes/art, fallback anglais)    → 06 §5.2   [✅ 2026-11-01 : lang_data + écran de langue + packs en romfs → ℹ️ neutralisée en base EU (S3) : le jeu lit ses 5 langues nativement]
B3 extraction EU → 5 packs de langues runtime                   → 07        [✅ supplanté par S3 (2026-11-09) : build sur la décomp EU native (BASE=eu, défaut) — bugs de traduction corrigés à la racine ; le pattern lang_data reste disponible pour les packs « mod text » (05 §7)]
B4 squelette mods/<hack>/ (recettes + patches source)           → 05 §M4    [✅ squelette ouvert pour PLUS : mods/plus_v1_1_6/]
```

> **État Partie B après sessions 2026-10-30/31** : la campagne **PLUS v1.1.6**
> (classe **B**) est lancée : **F1** identité + pipeline IPS/BPS (cache,
> SHA-1 stricts) ; **F2** pack data (`extract_mod_packs.py` : dex_extra 44
> espèces + portraits 255, couverture 98,2 %, recettes) ; **F3a** variante
> `MOD=plus_v1_1_6 ./build.sh all` (dex 205→249, 108 patchs/0, vanilla
> 94/0 bit-exact). **DX v1.2.1 = classe C (fork déclaré)** — documenté, pas
> promis. Resterait F2.3/F3b (data) et le portage code (boards = lane B3).

Principes Partie B (décisions 2026-10-30, complétées 2026-10-31) :
- **Hybride build-time + ABI** : assets de base embarqués (build sans ROM,
  inchangé) ; extraction ROM optionnelle au build ; format de recettes +
  engine ABI d'emerald-3ds adoptés (migration future `.pak` = transport seulement).
- **Langues = packs runtime** (un seul build, langue système 3DS + surcharge ;
  fallback anglais bit-exact).
- **Hacks** : le verdict A/B/C est **déclaré** (analyse sémantique, jamais
  déduit d'une mesure d'octets — prouvé le 2026-10-30) ; data = recettes ;
  code = **port source** (décompilation ciblée), jamais exécuté. PLUS = **B**
  (rebuild, campagne en cours) ; DX = **C** (fork, non promis).
- **Une ROM n'est jamais réécrite** ; SHA-1 strict, échec lisible, jamais
  d'acceptation par défaut.

## 4. Pipeline de frame (rappel)

```
jeu (décomp, logique inchangée)
  │ écritures RAM GBA (gba_mem.c) → dirty + shadow keys
  ▼
  ACTIF  : gpu_render_3ds.c — quads natifs Pica200      (04)
  FALLBK : VirtuaPPU 2 passes CPU (232/216) → GX
  ▼
presenter_3ds.c : 2 cibles Citro2D (haut 400×240 / bas 320×240)   (04)
```

## 5. État & dette

Voir [`arch/08-etat-dette-et-outils.md`](arch/08-etat-dette-et-outils.md) —
dette de tête : N1 barre magasin, field select, parks non convertis, straddle
Y=232, validation saphir.