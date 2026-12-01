# 11 — Roadmap beta : de 0.5 à 1.0

*Session 2026-11-09 — clôture alpha, diagnostic beta N3DS, évaluation des
références rendu (`upstream/jvppbport/`, `upstream/pokepinballrsEU/pc/`).*
*Companions : `04` (rendu/60fps), `05` §7 (mods & langues), `03` (split/mémoire), `08` (dette).*

> **Historique — terminé jusqu'à v1.0.0 (2026-12-01).** Toutes les lanes D→R7
> ci-dessous sont terminées ; ce document est conservé pour le contexte.
> Travaux en cours : [`ROADMAP-1x.md`](../ROADMAP-1x.md). Les notes
> `SESSION-*-KICKOFF`/`-PLAN` citées ci-dessous ont été supprimées lors du
> nettoyage 1.0.

## 1. État du projet — version 0.5 (jugement utilisateur 2026-11-09)

**Acquis (validés écran/utilisateur)** :
- Base EU native = défaut du port (S3) : dex 5 langues, portraits, sprites,
  écrans — bugs de traduction morts à la racine ; `.sav` EU acceptée ;
- `.cia` installable N3DS (FBI) + `.3dsx` (Homebrew Menu) — **jouable** ;
- rendu natif par bandes 240×448 (ruby « plutôt solide »), fallback VirtuaPPU,
  94-patchs mur porté aux deux bases, oracle PPU + harness différentiel ;
- identité ROM/IPS (classes A/B/C), extraction par contenu (98,2 %), packs
  US `lang_data` (réactivables), variantes `MOD=plus_v1_1_6` (BASE=us) ;
- audio m4a complet (chaîne JVPPBPort adaptée), 30 fps constants.

**Constats beta N3DS (2026-11-09, audits sous-agents)** :
| Constat | Diagnostic | Traitement |
|---|---|---|
| **Crash au bouton HOME** | `Platform_Shutdown()` vide → `gfxExit()` tue le GSP avec la command list GPU en vol (réf. emerald 3ds_video.c : « target deletion waits for queued GPU work »). Invisible sur Azahar. | ✅ **fixé le 2026-11-09** : workers PPU joints + `Platform3DS_Presenter_Exit` (RenderTargetDelete → TexDelete → C2D/C3D) + `romfsExit`. Persistance SRAM = P1 séparée (perte de partie, pas un crash) |
| **« Grillage » des tiles qui se dessine** | H1 (forte) : 1 quad 8×8 par tuile à échelle **fractionnaire** (k=240/232) + UV aux bords sans inset → seams/liserés + backdrop qui transparaît ; Azahar (upscale) masque, LCD 1:1 montre. H2 (moyenne) : budget quads C2D dépassé (`gPortGpuDrops` à lire sur console). H3-H5 écartées par construction | **R1** (cuisson BG par bande) — le fix de fond, cf. §3 |
| Rendu « plutôt mal » globalement | pas de cuisson (tout par-tuile/par-frame), pas de filtres, pas d'options | **R1 → R2** |

## 2. Ce que les références apportent (audits 2026-11-09)

| Réf. | Ce qu'elle est | À reprendre | À NE PAS reprendre |
|---|---|---|---|
| **JVPPBPort** (PC/Android SDL2, rendu logiciel, vue table entière) | le port le plus abouti « feature-wise » | **kit de hooks vue table** : streaming des 56 rangées de tiles + re-journal des lumières board réappliqué immédiatement (LE fix anti-clignotement), OAM 16 bits, caméra simulée −2048, HUD arraché du BG0, prolongement des bords, palette egg/Spoink privée, wobble ; **options intégrées à l'écran Options du jeu** (boxes style-GBA dessinées avec l'art du jeu, tabs, capture de touches) ; **pokédex pleine hauteur** (capture de pages rejouées + portraits décodés + tiroir tout-affiché + barre longue) ; **boards bonus** = écran GBA + table atténuée + cadre (zéro code spécifique) ; field select 2 miniatures ; photos de tables cuites (à refaire **in-process**, pas de fork) ; sortie propre : snapshot-save + SRAM atomique `.tmp`+rename ; tactile « cabinet » | ppu.c tel quel, couche SDL/android, filtres CPU lcd.c (LCD grid sur écran 3DS = non-sens), fork() pour cooks, suppositions PC (512 sprites, CPU infini). **Aucun gyro/3DS-keys** — à inventer |
| **pokepinballrsEU `pc/`** (build natif Windows du décomp EU) | la référence « exactitude + options » | **rasteriseur par scanline** (aucun tile-objet → **aucune couture possible**) ; cache de lignes (rowKey : ne refetcher que les lignes sales) ; **interpolation de positions uniquement** (scroll BG + sprites, seuils de coupe MAX_BG_STEP 40 / MAX_SPRITE_STEP 32, tiles/palettes jamais interpolées) ; frame pool 2-5 + publish horodaté ; lowLatency (appliquer les registres d'affichage au début de la V-Blank = 1 frame gagnée) ; struct d'options plate + menu à pages/hints (ui.c) ; **menu/overlay dessinés avec l'art du jeu** (écran Options + fonte dex) ; side panels + minimap (1 frame/8) ; rumble → table de patterns transposable (gyro 3DS) | multi-worker (mono-thread chez nous), whole-table à 4 ré-exécutions/frame (hors budget 3DS), HLSL (Pica ≠ D3D), replay déterministe |

**Convergence des deux références** : le « 1 quad par tuile » est le point faible commun
identifié — leur réponse est le même geste : **composer des couches en buffers, plus jamais
échantillonner par tuile**. C'est exactement la cuisson BG planifiée (`04` §6 levier 2).

## 3. Lanes de la beta → 1.0

| Lane | Contenu | Sources | Taille | Dépend |
|---|---|---|---|---|
| **D — build debug/training** (outil transversal) ✅ | warp direct vers les 8 boards (field 0-7, `FIELD_BONUS_START 2`) + modes Catch/Hatch/Évo/Travel/Jirachi/bonus/boss hole (port du « Training » de `upstream/pokepinballrsEU/pc/hooks.c` : `SetTrainingHeader`, `StartTrainingMode`), menu debug **natif du jeu** armé (MODE_CHANGE_DEBUG), skip boot screens ; `DEBUG=1` build.sh + `patches_debug.json` dual-tree ; config `sdmc:/3ds/pinball_debug.cfg` ; garde SRAM « nothing is saved » (respecté par R7) ; kickoff `docs/SESSION-D-KICKOFF.md` | EU `pc/hooks.c`/`ui.c`, debug menu du décomp | ~1 s | aucune — **livrée 2026-11-09** (`platform/common/port/trainer.c` ; usage : `DEBUG=1 ./platform/tools/build.sh all`, cfg `field=`/`mode=`/`lang=`/`seed=`, **menu Training in-game SELECT+↓+R** (boards → modes, modèle `pc/ui.c` BuildTraining), combo SELECT+↑+R = menu debug natif, trace `sdmc:/3ds/pinball_debug.log`) |
| **R0 — quick fixes** (0.6) | ✅ sortie propre + boost N3DS (`CpuSpeed 804MHz`, `L2`, `core2` dans le RSF ; `osSetSpeedupEnable` à évaluer) ; la note « lire `gPortGpuDrops`/`gPortGpuStats` sur console » **clôturée le 2026-11-19** : lue en direct via le stub gdb (`gPortGpuDrops=0`, stats qui circulent) — arbitrage H1/H2 sans objet depuis que R1 est livrée | audit 3 | ~¼ s | — |
| **R1 — cœur rendu : cuisson BG par bande** (0.6) | 1 texture par couche×bande (256×232 / 256×216), composée aux sémantiques GBA exactes (modèle scanline EU `FetchTextRow`), **invalidée par écriture VRAM** (mécanique memcmp+`palVersion` existante, étendue aux bandes ; garde **Q6** : Spheal/Kyogre réécrivent BG3 par frame) ; 1 quad/couche/bande (~10-100 au lieu de ~1700) ; scroll = offset texel entier. Tue le grillage + débloque 60fps **✅ livré (`bg_cook_3ds.c/h`, cf. HANDOFF)** | EU `pc/ppu.c` (rowKey, per-line IO), emerald offscreen, JVPPB streaming rows | 2-3 s | R0 |
| **R2 — options, filtres, touches 3DS** (0.7) | struct plate d'options (modèle `settings.c`) ; **menu intégré à l'écran Options du jeu** à la JVPPBPort (boxes GBA avec l'art du jeu, fonte dex) ; touches : Circle Pad (bille ? non — bidons), C-Stick/ZL/ZR mappables, **gyro = tilt/nudge** (HID New3DS, option toggle) ; filtres réalisables Pica : NEAREST / linéaire / « sharp » via TEV + grille LCD légère optionnelle ; overlay texte (fonte dex) — **+ corr. 12/11 : priorité modes rendu écrans type TMC (stretched / pixel-perfect / upscale — `upstream/zelda-tmc-3ds`), TOUS les menus sous logique JVPPBPort canvas 2 écrans (Options fixe sur 2 écrans), bug texte panneau noté ; partie 1 livrée cf. `SESSION-R2-PLAN.md` ; **partie 2 code livré 2026-11-13** (modes ECRAN TMC, canvas Options forcé, box + bugs 3.1/3.2/3.3, filtres + grille LCD, touches ZL/ZR/C-Stick/tactile, gyro, rumble, showfps — EU 137/0, US 177/0) **; partie 3 (board) livrée 2026-11-14 : ECRAN = 4 valeurs ACTUEL/PIXEL-PERFECT/STRETCHED/GBA+ appliquées au board — STRETCHED VALIDÉ à l'écran (« couloirs alignés » : centrage par écran = coords device, coupe 320/208 = colonnes 24..232 = bordure gauche + gouttière, gouttière rognée sauf pendant le lancement) ; GBA+ cassé à l'écran → réparation retenue = le rendre avec la logique PPU émulateur et pas le natif/Citro2D (cf. `SESSION-R2-PLAN.md` §4B) ; reste la validation §4A (filtres/gyro/rumble/showfps) puis R2 ✅ + ff master** | JVPPB `screenmenu.c`+`ppu.c:849-1078`, EU `ui.c`/`settings.c` | 2-3 s | R1 |
| **R3 — écrans UI** (0.7) | pokédex pleine hauteur (capture pages + portraits décodés + tiroir + barre longue) ; présentation boards bonus (GBA plein + table atténuée + cadre) ; field select 2 miniatures ; high scores empilés ; side panel bas d'écran (score/minimap 1 f/8) — **état 2026-11-15 : pivot sur le MOTEUR DE LAYOUT JVPPBPort, 2 écrans validés à l'écran** — au lieu de caler 4 modules maison, `platform/3ds/source/layout_engine_3ds.{c,h}` porte leur modèle (`PortLayout` = fill + images + tiles + pieces, canvas **256×448** verbatim centré ox 72/32, piece = écran GBA rendu en offscreen avec calques masqués puis blit sous-rect, fill = tuilage `GPU_REPEAT`) ; chaque écran devient une **table transcrite de `layouts.c`**. **Corrections de moteur payées une fois pour toutes** : convention UV `v = 1 − y/texH`, `z` hors `[0,1]` dans `C2D_DrawRectSolid` (quad invisible), couleurs `0xAARRGGBB`→`0xAABBGGRR` (`lvArgb`), et surtout **`lvBlit` non proportionnel** (source Y en 1:1 au lieu de `× th/ch` → bas vide + photos en tranche). **R3b field select validé à l'écran** (table pure, miniatures sur l'art vanilla `gFieldSelectMiniFields_Gfx` recadré 60×105 = ratio 4/7 exact du cadre, `LvImage.fromScreen`). **R3d pokédex : capture repassée au moteur GPU** (`dexPixel` supprimé → `dexRender()`, 6 cibles VRAM 256×128, capture déplacée dans la frame) — le dex s'affiche avec **9 rangées au lieu de 5** (objectif pleine hauteur atteint) ; reste : tiroir, portraits de rangée, déplacement de 2 sprites. **Bilan 2026-11-15 : les 3 écrans restants portés en tables pures et intégrés au présentateur** — titre = 3 pieces verbatim (`layouts.c` L123-130, sans toucher `Spread`/`ShiftY`) + la rangée EXIT R3a conservée ; bonus = un `LvLayout`, fenêtre photo `(68,0,264×462)` de la table 512×512 = **ratio 4/7 exact, table entière, zéro distorsion** ; scores = un `LvLayout` + **deux bugs latents corrigés** (`C3D_TexInit(240,318)` non-pow2 → `Init` false → l'écran était mort sur le chemin vanilla ; le cook écrivait un buffer linéaire de côté que le GPU ne lit jamais → désormais Morton dans `tex.data`) ; pokedex = upload de portraits corrigé (même bug `tex.data`/Morton) + `START:TRANSMISSION`/médaille parkés par id. **5/5 écrans présents via le moteur, build `eu DEBUG=1` vert 147/26/0 · 78/78 C · ELF 12M · `.3dsx` 9.8M**. **Validation à l'œil 2026-11-16 (utilisateur aux commandes) : titre + rangée EXIT ✅, field select ✅, dex 🟡 (rangées + portraits corrects, **texte du tiroir vide**), scores 🟡 (bas d'écran correct), board bonus en jeu ❌ (table sur l'écran du haut, bas noir), écran Options ❌ (texte en chevauchement sur le canvas du bas) → R3 NON validée ✅ : 4 bugs ouverts + la side panel jamais commencée (score/minimap 1 f/8, différée) restent dans `TODO.md`.** Commits `f690b81` → `4e58023` → `fb2767e` → `ab847d5` (master seul), détail `SESSION-R3-PLAN.md`** **2026-11-19 : le fix bottom-up du tiroir commité avec la ronde R5 (dans tous les builds — validation à l'œil du texte du tiroir toujours en attente, une save tout-UNSEEN ne dessine rien par conception ; vérifier sur une save CAUGHT) et titre re-validé ✅ sous PLUS** | JVPPB `layouts.c`/`pokedex.c:2575-2790` | 2-3 s | R1 (cook), R2 (options) |
| **R4 — parité Sapphire** (0.6) | pass complète board sapphire (indicateurs, Zigzagoon, Seedot shop, machine hatch, boards bonus kyogre/spheal) avec harness `b3_compare` vs oracle ; ajuster `a4_budget_vram` (ruby-only aujourd'hui). **✅ validé à l'œil le 2026-11-23 (utilisateur) : Sapphire s'affiche avec la même fidélité que Ruby — le port transcrit le code GBA de façon identique sur les deux boards, « tout est bon » ; la lane est clôturée rétroactivement (aucune session dédiée n'a été nécessaire)** | notre base | 1-2 s | R1 recommandé |
| **R5 — mods/IPS** (0.8) | cf. `05` §7 : premier mod data → recettes (base-agnostique) ; variants `eu` des piles capacity ; arbitrage pack mod-text. **✅ livré le 2026-11-19 (passage à l'œil)** : PLUS boot de bout en bout sur MOD US (`191/0/0 · 77/77`) — présentation du titre corrigée ×2 (backdrop du fill index-0, pièce logo `fillUnder`), stride dex US `0x23C` + désynchronisation `NUM_BONUS_SPECIES` corrigés (les deux assertés), écran de langue au boot supprimé ; recettes/interception/conventions multi-mod/synthèse EU commitées (`faca129`, `106356d`, `ea13594`). **Reste** : décision Option A (**MOD ⇒ `BASE=us` seulement**, recommandée — les mods sont US-natifs), arbitrage pack mod-text (interim = EN-partout), intégration espèces **F4** (tirets par conception d'ici là), validation à l'œil du texte du tiroir ; variantes EU construites mais à l'écart | `05` §7, F2/F3 | 2-4 s | — |
| **R6 — 60fps + interpolation** (0.9) | présentation à chaque tick (budget libéré par R1) + interpolation balle/caméra façon EU `pc/video.c` (seuils de coupe, off = exact) ; tiers N3DS/O3DS | `04` §6, EU `pc/video.c` | 1-2 s | R1 |
| **R7 — pérennité & 1.0** | persistance SRAM (P1 : flush `.sav`, RSF `DirectSdmcWrite` — **le flush DOIT tester `gPortSramGuard`** (`platform/common/port/gba_ram.c`) et ne pas écrire quand il vaut ≠ 0 : garde posée par le warp training lane D, « rien n'est sauvegardé en mode training ») ; engine ABI (06 §3) → `.pak`/SD ; doc joueur ; parité F5 (captures console vs oracle) ; packaging final | `06` §3, `05` §5 | 2 s | tout |

**Jalons** : **0.6** = R0+R1+R4 (rendu propre + sapphire jouable) → **0.7** = R2+R3
(options/filtres + écrans) → **0.8** = R5 mods → **0.9** = R6 60fps → **1.0** = R7.
~12-17 sessions. Règle anti-dispersion : **une lane à la fois**, chaque lane livrée =
build vert + verdict écran utilisateur + doc à jour ; pas d'intersection R1×R3 avant 0.6.
**Statut 2026-11-23** : 0.6 **COMPLET** (R4 validée à l'œil le 2026-11-23 : Sapphire s'affiche avec
la fidélité de Ruby selon le jugement de l'utilisateur — la lane sautée est clôturée
rétroactivement, aucune session dédiée nécessaire), 0.7 en attente du passage à l'œil partie A de R2 (filtres/gyro/rumble/showfps
jamais formellement consignés) + les 4 bugs ouverts de R3, **0.8 ATTEINT 2026-11-19** modulo les trois décisions R5
ci-dessus ; ensuite = F4 + les décisions R5 (ou clôturer 0.7).

**0.9 ATTEINT le 2026-12-01 (`4bc2e6b`)** : v0.9.0 publiée — mode d'exécution PLAYER (ROM GBA découverte sur la SD par taille + code du jeu + SHA-1, cache `sdmc:/3ds/pinball/gamedata.bin` + barre de chargement, UID CIA `0xFF000`) ; R4 (parité Sapphire) et R6 (60 i/s) livrées.

**Prompts de démarrage** — les notes `docs/SESSION-*-KICKOFF.md` / `-PLAN.md`
qui accompagnaient ces lanes ont été supprimées lors du nettoyage 1.0 (toutes
les lanes sont terminées). Travaux en cours :
[`ROADMAP-1x.md`](../ROADMAP-1x.md).

## 4. Découvertes de session (à ne pas perdre)

- Le streaming des rangées de tiles GBA (22 rangées rotating sur 56, wrap `(r+10)%22`)
  et le re-journal des tuiles « allumées » (JVPPB `staticview.c`) expliquent des
  comportements jusqu'ici mystérieux du board — à réutiliser pour R1/R4 ;
- les registres IO **par scanline** (blend/mosaic mid-frame) existent dans ce jeu
  (panneau boutique, barres de cutscene) : toute cuisson doit capturer par ligne et
  couper les bandes aux changements (EU `gba_bios.c CaptureLine`) ;
- ArcTan2 au rounding exact du BIOS conditionne le cap de vitesse de balle
  (JVPPB `bios.c`) — notre `gba_bios.c` à vérifier sur ce point (R4) ;
- nos probes perf + stub GDB :34567 restent le banc de mesure ; re-mesurer sur
  board après R1. **LOTUS ajouté le 2026-11-19** (`docs/LOTUS.md`) : mêmes
  sondes (perf/logs/events/backtrace/state_hash), `run_until` au frame exact,
  captures écran et serveur gdb RSP désormais disponibles en outils MCP dans
  chaque session — sur workers upstream (mémoire #46) ; `azahar_debug.sh`
  reste notre harnais sur notre émulateur ;
- **pièges de présentation des mods de contenu (2026-11-19, titre PLUS)** : une
  capture *fill* de layout doit composer le backdrop (`lvRender` a gagné un flag
  `backdrop`) — l'atlas met à zéro l'index 0 de la palette BG (convention OBJ),
  donc sans le backdrop ces pixels tombent en alpha-0 sur la cible noire du fill
  = rayures plein écran ; et une pièce transcrite du vanilla avec `fillUnder=0`
  pose un rect noir sous sa source — l'art de mod utilisant l'index 0 clignote
  en noir au travers (contrôler ces choix de transcription par mod :
  `PORT_MOD_PLUS`, comme fait pour la pièce logo du titre) ;
- **toute macro dérivée de `SPECIES_NONE` est une bombe à retardement pour les mods** : `NUM_BONUS_SPECIES
  = SPECIES_NONE − SPECIES_CHIKORITA` est silencieusement devenue 48 quand le mod a
  fait passer `SPECIES_NONE` 205→249, cassant l'invariant de scroll du dex `selected = position +
  cursorOffset` de 44 exactement (la désynchronisation rapportée à l'œil) — épingler
  les formules relatives à la base ; `_Static_assert`s gardent désormais les deux piles ;
- **les mods IPS sont US-natifs** (code patché, tables de texte et offsets d'assets
  supposent le décomp US) : les exécuter sur la base EU casse le rendu et le dex —
  l'option A (MOD ⇒ `BASE=us` seulement) est la politique recommandée.
