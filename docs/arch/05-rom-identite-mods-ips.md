# 05 — Identité ROM, mods & patchs IPS

*Doc « Partie B » sujet 1 — modifié/étendu en session 2026-10-30.*
*Companion : `06-donnees-recettes-langues.md` (couche données/langues),*
*`07-extraction-eu-gbarecomp.md` (extraction EU).*

## 1. État de départ

- Le build **ne consomme aucune ROM** : assets générés depuis les PNG/WAV du décomp
  (gbagfx/wav2agb) ; la ROM USA (`sha1 9fec81ce…`) ne sert que d'oracle.
- Le port est **recompilé depuis la décomp** : le code ARM du ROM **n'existe pas**
  dans notre binaire — conséquence directe sur la portée des patchs IPS.
- **B0 + B1 LIVRÉS (campagne F1, 2026-10-30)** :
  - `platform/common/port/upstream.lock` — décomp épinglé (commit
    `33ad42e8…`) + ROM bâtie == oracle USA, vérifié au lancement de
    **chaque** cible de `build.sh` (sauf `clean`) via
    `rom_identity.py check` ;
  - `platform/common/port/upstream_eu.lock` — **S2 (2026-11-09)** : décomp EU
    épinglé (commit `29ae6f4c…`, `upstream/pokepinballrsEU`, `make compare`
    byte-exact == `rom.EU` `b8b7881e…` vérifié) — **source de vérité
    données/langues** (`07` §0) ; même vérification stricte à chaque build,
    oracle déclaré dans le verrou (`oracle = "EU"`) ;
  - `platform/tools/rom_identity.py` — chargeur strict des deux verrous
    (schéma + SHA-1 stricts) + résolution des dumps (`roms/` d'abord,
    racine en secours) ; les outils dex/langues/index passent par lui ;
  - `platform/common/port/rom_profiles.toml` — table `mod.*` append-only
    (base/patch/sortie en SHA-1 + **verdict déclaré**, §3) ;
  - `platform/tools/apply_rom_patch.py` — pipeline IPS **et BPS** sur
    copie, cache `build/rom-patches/<patch_sha1>/`, source et patch
    **jamais réécrits**, sortie revérifiée SHA-1 à chaque réutilisation ;
  - `platform/tools/classify_ips.py` — auditeur de métriques (§3).
- `patches.json` reste le fichier des patchs **source** (94), distinct
  des patchs ROM.

## 1.bis Exécution (mode PLAYER, 2026-12)

Les contrôles de compilation ci-dessus restent nécessaires pour reconstruire le
port. Dans une version PLAYER, les données GBA intégrées deviennent des stubs à
zéro et la console les recharge depuis la ROM du joueur au démarrage
(`sdmc:/3ds/pinball/rom.gba`). L'identité est alors contrôlée **sur la console**
: taille exacte + code jeu à 0xAC (`BPPP` EU, `BPPE` USA, selon la base
compilée) + SHA-1 strict du fichier brut. Un échec affiche un écran d'erreur au
lieu de lancer le jeu.

Un fichier `rom.ips` facultatif de même nom de base est appliqué de façon
générique sur l'image d'origine ; le SHA-1 après patch déclenche une note
informativa pour les mods connus (PLUS, DX), sinon « patch inconnu accepté ».
Le **BPS n'est pas pris en charge** (`rom.bps` est refusé), et un IPS qui change
la taille de la ROM ne peut pas être représenté — voir la note `shortcut:`
dans `platform/3ds/source/rom_loader_3ds.c`.

## 2. Références étudiées (`upstream/`, sessions 2026-10-29 / 2026-10-30)

### 2.1 emerald-3ds — 4 piliers

| Pilier | Mécanisme |
|---|---|
| Amont épinglé | `upstream.lock` : commit git exact + SHA-1 ROM + `[pack] schema`. `tools/bootstrap.py` : `git fetch --depth 1 <commit>` → `git apply` des patches (ordre lexicographique, digest SHA-256 pour re-patcher) → overlay port → build. |
| Pile de patches | 56 diffs `patches/pokeemerald/00NN-*.patch`, **append-only**, exportés par topic depuis l'arbre bootstrapé (`git diff` vs commit pinné, outil `public_export.py` — ⚠️ absent du checkout : le garder en-tree si on s'en inspire). |
| Données = recettes | **Aucune donnée de jeu dans le 3DSX.** `emerald3ds.recipe` décrit chaque fichier en ops `C` copie / `F` fill / `Z` LZ77 / `R` remap bits / `L` littéraux + CRC-32/fichier ; le builder (desktop/web, chez le joueur) rejoue les ops sur **sa ROM** → `emerald3ds.pak`, vérifié par un **engine ABI** (digest CRC sur `path+size+crc` de tous les fichiers) contre `romfs:/engine/abi.bin`. Littéraux plafonnés et classés (`gen_recipe.py --max-literal`) — la ROM ne voyage jamais. |
| Langue = variante de build | `GAME_LANGUAGE` compilé + une recette par langue ; choix par SHA-1 de la ROM du joueur (`ROM_PROFILES = {BPEE, BPES, BPEF, BPEI}`), refus 3 niveaux (builder, en-tête pak, console). |

**Surtout** : `README.md:169` — *"Other languages (German, Japanese) and **ROM hacks
are not supported**."* ; `rom.py` : *"Patched, hacked or bad dumps are not
supported."* — **emerald-3ds n'a aucun mécanisme IPS** : sa réponse aux hacks est le
refus (à 3 niveaux de vérification SHA-1).

### 2.2 gbarecomp — le seul à gérer IPS

- Moteur IPS/IPS32/BPS dans **recomp-ui** (externe), surface câblée par
  `src/runtime/launcher_seam.h` via `RunOptions` (`runtime.h:287-297`) :
  ```cpp
  bool launcher_enable_rom_patches = false;
  const char* launcher_source_rom_sha1 = nullptr;   // SHA-1 stock exigé
  const char* launcher_required_patch_sha1 = nullptr; // SHA-1 de sortie exact
                                                     // (build traduction) ;
                                                     // null = data-only ouvert
  ```
- **Cache `mods/rom-patches/`** : le patch est appliqué sur une copie ; le ROM
  source et le fichier `.ips` **ne sont jamais réécrits** ; `rom.cfg` mémorise la
  *source* pour re-dériver le patch à chaque lancement (pas la sortie comme identité).
- Règle : **data-only = sortie ouverte ; patch code = corpus à régénérer**
  (un build AOT est lié aux octets de code de la ROM cible).
- Identité hash-anchored : `[identity].sha1` par TOML, *one TOML per binary*,
  mélanger les TOMLs = erreur dure.

### 2.3 pokepinballrsEU — le décomp EU (intégré S2, 2026-11-09)

`upstream/pokepinballrsEU` : décompilation de la release EU (BPPP), **rebuild
byte-exact** (`make compare` == `b8b7881e…`, vérifié chez nous), 848 fonctions
en C, **aucun blob binaire** — textes/tables des 5 langues en source
(`data/src/*.inc`), symboles par langue (`_En/_Fr/…`), outils de diff/xref
maison (`tools/eu_port/`). Épinglé `upstream_eu.lock` (§1).

- **Rôle** : source de vérité des données/langues EU (`07` §0) — remplace la
  méthode M2 (lift + appariement US↔EU) et une grande partie de la RE M3.
- **À ne pas confondre** avec §2.2 : c'est une base de code, pas un exécuteur
  de patchs ; il n'implique aucun mécanisme IPS.
- **Confiance** : repo tiers (0★, pas de licence affichée) → seule la
  vérification byte-exacte + l'épinglage git font foi ; son code n'est jamais
  shippé, les packs restent extraits de la ROM.

## 3. Nos 4 modules (structure validée, étendue décisions 2026-10-30)

Les modules s'ajoutent **sans toucher** au jeu / machine GBA / hôte (`02`-`04`).

### M1 — Profil ROM (B0) : `platform/common/port/rom_profiles.toml`

```toml
[rom.USA]
sha1      = "9fec81ce2c5df589e0371a0bf2f92a5fe8db730b"
game_code = "BPPE"
size      = 8388608
oracle    = true

[rom.EU]
sha1      = "b8b7881eaa9856b5ada99078ad1053d31cb79827"
game_code = "BPPP"
size      = 16777216
langs     = ["EN", "FR", "DE", "ES", "IT"]
```

- Table **append-only** : tout ajout (Europe, révision, hack data) = une ligne.
- **SHA-1 strict, jamais d'acceptation par défaut** : mismatch → message lisible
  (« ROM modifiée/patchée/hackée non supportée — dump propre exigé », modèle
  `rom.py` d'emerald), affichable en console.
- Fait aussi office de table des **deltas par segment** EU↔USA (voir `07` §3) pour
  la validation de l'extraction.

### M2 — Pipeline IPS (B1) : `apply_rom_patch.py` + `classify_ips.py` — **livré**

- Format : **IPS / IPS32 / BPS** appliqués sur **une copie** du baserom, en
  cache `build/rom-patches/<patch_sha1>/` (convention `mods/rom-patches/` de
  gbarecomp adaptée au build) — source et patch **jamais réécrits**.
- Portes SHA-1 : **base** = profil `rom.*` (dump propre exigé) ; **patch** =
  `mod.*.patch_sha1` ; **sortie** = `mod.*.output_sha1 + output_size`. Cache
  existant revérifié avant réutilisation, corrompu → réappliqué (jamais de
  fiabilité silencieuse sur la sortie).
- **Le verdict A/B/C n'est pas déduit automatiquement** — il est **déclaré** dans
  `rom_profiles.toml` (`mod.*.verdict` + `verdict_note`, champs stricts).
  Démontré le 2026-10-30 : une mesure d'octets ne sépare pas B d'un fork C
  (les k-mers `.text` de DX sont retrouvés en **plus forte** proportion que
  ceux de PLUS — 71 % vs 57 % — alors que DX est le fork annoncé). La classe
  est une **analyse sémantique** (provenance, fiches auteur, incohérence du
  hack sans son code), figée en TOML avec sa note.
- `classify_ips.py` = **auditeur** : applique (portes SHA-1 incluses), puis
  publie les métriques qui outillent F2/F4 et vérifie la cohérence :
  - **layout** : blocs 4 Ko encore à leur offset → « préservé » (A) /
    « reconstruit » (B/C) — classe A déclarée avec layout reconstruit = `[!]` ;
  - **contenu** : chunks 2 Ko de la base retrouvés dans la sortie
    (même-offset/déplacés/absents) → faisabilité de l'extraction par contenu ;
  - **code** : k-mers 8 o du `.text` vanilla présents (index aligné 4) →
    volume de code conservé pour la voie S ;
  - infos : écritures IPS ∩ `.text` vanilla, entry point ARM.

| Classe | Sens | Traitement |
|---|---|---|
| **A — data-only, layout préservé** | écritures hors code, offsets stables | ✅ extraction d'octets (M3) |
| **B — data + rebuild** (rebuild, traductions) | layout reconstruit, contenu retrouvable | ⚠️ matching par contenu + recettes par segment (`07`) + voie S ciblée si code |
| **C — fork de code** | le hack est incohérent sans SON code | ❌ fork source ou rien (documenté, pas promis) |

### M3 — Extraction data par offsets/recettes (B2)

Voir `06-donnees-recettes-langues.md` (tier C) : recettes `{asset ↔ offset+taille
+ CRC}` contre la ROM (ou ROM patchée) — les octets extraits **overrident** les
assets générés par le décomp.

### M4 — Squelette mods source (B4) — **décision : documenté seulement**

```
mods/<hack>/
  patches/*.patch    # pile de patches SOURCE contre le décomp pinné (port à la main)
  recipes/*.recipe   # recettes d'extraction des données du hack
  README.md          # portée, classe (A/B/C), état
```

**Aucun travail tant qu'aucun hack n'est explicitement prioritaire** → condition
**levée pour PLUS** par l'arbitrage 2026-10-30 (§5) : le squelette
`mods/plus_v1_1_6/` sert de conteneur aux recettes (F2) et patches source (F4),
posé au premier livrable F2. Un IPS **code** ne sera jamais exécuté — au mieux,
il sert de **spécification** à porter en patches source (modèle
`patches/pokeemerald/` d'emerald-3ds).

## 4. Portée honnête & refus documentés

- ✅ **data-only** (graphics, palettes, tilemaps, textes, tables) : direct si
  layout préservé (**A**), et aussi en **rebuild (B)** — le matching par
  contenu de `07` retrouve les octets à leur nouvel offset.
- ❌ **patches code ARM** : notre exécutable est du C recompilé, un patch
  d'instructions n'a aucune prise.
- **Mesures corrigées (2026-10-30) — le faux positif « classe C » de RS PLUS** :
  - mesures anciennes : 96 813 records, ~15,2 Mo écrits, extension 8 → 16 Mo,
    entry point bougé, diff par blocs 4 Ko USA↔PLUS = **99,8 % des 8 premiers
    Mo** → concluait « C — code+data rebuild » ;
  - **le diff à offset fixe ne prouve pas une réécriture** : il ne mesure qu'un
    **déplacement**. Par contenu : **91,8 % des chunks 2 Ko de la base sont
    retrouvés dans la ROM PLUS** (déplacés), blocs intacts à leur offset = 0,3 %
    → c'est un **rebuild depuis la même décomp**, pas un patch d'instructions.
    L'entry point `0xEA00002E → 0xEA000031` = croissance de l'en-tête, pas du
    code pirate (le `b start` vise toujours juste après l'en-tête).
  - **DX, lui, est un vrai fork** : source officiellement
    « built on the open-source **pret/pokepinballrs** decompilation »
    (romhacking.net, hack 10087) avec « **full code rewrite** » déclaré par
    l'auteur (audio engine 13 379 → 21 024 Hz, save format v3, suppression
    intro/e-Reader, minigames/menus neufs) → incohérent sans son code.
  - **Aucun fork source public** n'a été trouvé pour PLUS ni DX (distribs en
    patchs : Discord/HackDex/romhacking) → la voie S passe par la
    **RE ciblée**, pas par un `git diff` du mod.
  - **Verdicts actuels** : `mod.plus_v1_1_6` = **B** ; `mod.dx_v1_2_1` = **C**
    (champs `verdict`/`verdict_note` stricts de `rom_profiles.toml`).
- Décision utilisateur (2026-10-29) : priorité aux **hacks data / tweaks
  graphiques / traductions**. Arbitrage (2026-10-30) : **PLUS en intégration
  complète** (campagne F1-F5, §5) ; RS PLUS/DX restent « documentés » au plan
  tant que les étapes ne sont pas passées.

## 5. Stratégie d'intégration (décidée 2026-10-30)

Arbitrage de session : **cible = PLUS v1.1.6 en intégration complète**, sans
source publique (extraction + RE ciblée). Trois couches **cumulables**, pas
alternatives — la voie « extraction par comparaison avec la ROM pure US » est
la couche D, elle ne remplace pas l'identité ni le port du code :

| Couche | Principe | Portée | État |
|---|---|---|---|
| **I — identité** (M1+M2) | SHA-1 stricts, pipeline IPS/BPS, cache, verdicts | conteneur obligatoire | ✅ **F1 fait** |
| **D — data** (M3) | patch appliqué → extraction **par contenu** (méthode EU déjà prouvée : `07`, `09`) → recettes tier C′ contre la ROM patchée, octets qui **overrident** les assets générés | dex, sprites, portraits, cries, tables de spawn, art des boards | **F2 ✅ 1ʳᵉ couche** (pack dex_extra + portraits, `extract_mod_packs.py`) ; F2.3 ▷ (13 assets modifiés) |
| **D+ — capacity patches** | constantes d'engine débordées par le mod (dex 205 → N, pools, tiers de balles) élastiquies **dans nos propres patchs source**, vanilla bit-exact sans pack | débloque la data volumineuse | **F3 ✅ a** (dex 205→249, variante `MOD=`) ; F3b portraits ▷ |
| **S — code** (M4) | la ROM patchée est un **rebuild de la même décomp** → diff **fonction par fonction** vs vanilla (map = table de noms : 215 fct bit-identiques prouvent la fiabilité du diff), portage par **décompilation ciblée** (R1 : désassemblage assisté Ghidra → C re-typé avec nos structs) + patch appendé dans `patches.json` | boards bonus, PokéNav, modes, logique dex | **F4/B3** (méthode R1 retenue 2026-10-31) |
| **R0 — exécuter la ROM patchée** (recomp type gbarecomp/Pinball-NS) | le code du mod tourne tel quel | tout… mais **le split 240×448 n'existe que dans notre mur source** (94 patchs logique/culling/caméra) → à ré-implanter en hooks **par binaire**, et l'oracle PPU/l'injection data disparaissent | ❌ écarté pour les boards (évaluation mesurée `03` §6) — documenté comme projet distinct type « Pinball-NS GBA » |

- **Verdicts** : PLUS = **B** → F2 + F3 puis F4 ciblé ; DX = **C** → fork,
  documenté, pas promis ; futurs hacks data = **A** → immédiat (D seul).
- **Mode de sélection** : **variante de build par mod** — un mod contenant du
  code impose son propre binaire (pas de chargement runtime de code), le pack
  runtime multi-langues ne vaut que pour la data pure (EU).
- **Double base de code (décision 2026-11-09, S2 → S3 exécuté)** : **le
  build par défaut est EU** (`BASE=eu`, `build.sh` — multilingue natif, zéro
  pack, écran de langue du jeu) ; **US reste en `BASE=us`** : mur de patchs
  complet (161/0), variante `MOD=` (obligatoire avec `MOD=`), banc de
  non-régression (`07` §0 détail S3, `upstream_eu.lock`). Règle inchangée :
  **pas de RE quand la source existe** — lire `upstream/pokepinballrsEU/`
  d'abord (chars, tables, ordre des banques, structs save).
- **Contraintes connues** : nos 94 patchs 3DS touchent les mêmes fichiers
  board que le mod (règle de fusion par fichier dès le premier item F4) ;
  les MAJ du mod invalident les recettes d'offsets → rejet propre par SHA-1
  puis ré-extraction (la méthode par contenu survit aux déplacements).
- **Invariant payé (F3, 2026-10-31)** : `struct SaveData.pokedexFlags` vit
  dans `struct Main` dont le layout est **verrouillé** (`_Static_assert`
  `spriteGroups@0x2F8` + alias `.ld` codés en dur) → le SAVE dex reste
  ancré à 205 en variante mod (compatibilité de save préservée) ; les flags
  des espèces ajoutées = UNSEEN persistants, gPokedexFlags EWRAM seul est
  étirable. Toute croissance d'un champ de `struct Main` casse les alias
  d'assemblage — jamais sans ré-aligner `spritegroup_aliases.ld` (F4).
- **Estimation campagne** : 8-12 sessions (F1 ✅, F2 ✅, F3a ✅, reste F2.3/
  F3b/F4/F5).
- **Re-lanage boards-first (2026-10-31)** : la priorité utilisateur = les
  boards sur deux écrans — l'ordre devient **B1 boards vanilla (déjà dans le
  mur, zéro RE) → B2 perf 60 → B3 boards PLUS (S/R1)** ; les items data
  (F2.3, F3b, numéros dex) deviennent side quests. Voir `01` §4 + `03` §6.

## 6. Plan de déploiement (état)

| Étape | Contenu | ~Taille | Dépend | État |
|---|---|---|---|---|
| **B0** | `upstream.lock` + `upstream_eu.lock` (commit décomp US/EU + sha1 ROM + schéma) + `rom_profiles.toml` (rom + **mod** + verdicts) + chargeur strict `rom_identity.py` + hook `build.sh` | ~200 l. | — | ✅ 2026-10-30 → **✅ 2026-11-09 (S2, double amont EU)** |
| **B1** | Pipeline IPS/BPS (copie/cache, sha1 base/patch/sortie) + `classify_ips.py` (auditeur) | ~400 l. | B0 | ✅ 2026-10-30 |
| **F2** | Extraction data PLUS (recettes tier C′ contre la ROM patchée) | — | B1, `06`/`07` | ✅ 2026-10-31 : `extract_mod_packs.py` + `plus_regions.toml` (gates sha1) → pack `build/mod_packs/plus_v1_1_6/` (dex_extra 44 × 0x23C + portraits 255 × 768, frontières ancrées) + recettes `mods/plus_v1_1_6/recipes/` + couverture **98,2 %**. ▷ F2.3 : 13 assets modifiés (ancrage), shiny-pals |
| **F3** | Capacity patches (dex/pools) — nos propres patchs source | — | F2 | ▷ |
| **F3** | Capacity patches dex — variante `MOD=` (pile `patches_mod_plus.json`, `-DPORT_MOD_PLUS`, `rom_1.s` régénéré avec incbin du pack) | — | F2 | ✅ 2026-10-31 : 108 patchs/0, ELF+3dsx mod verts, vanilla 94/0 bit-exact. ▷ F3b : portraits/pals/galeries étendus |
| **F4** | Voie S : diff fonctionnel + RE ciblée → patches source | — | F2/F3 | ▷ |
| **F5** | Parité de jeu (captures Azahar vs oracle) + doc finale | — | F2-F4 | ▷ |
| **B4** | Squelette `mods/<hack>/` (recettes + patches source) | squelette | B0 | ▷ déclenché par F2 (PLUS prioritaire, §3 M4) |

## 7. Mods & langues — couche à concevoir (beta+, consignée 2026-11-09)

La beta tourne sur **BASE=eu** (multilingue natif). Les mods communautaires
(PLUS, DX, futurs) sont construits sur la décomp **US** et portent du texte
EN. Trois mécanismes à arbitrer avant la campagne mods :

1. **Data (couche D)** — **base-agnostique dès aujourd'hui** : l'extraction
   par contenu (`extract_mod_packs.py`, gates SHA-1 sur la ROM **du mod**)
   ne dépend pas de notre base de build. Les octets extraits overrident les
   assets des deux bases pareil. Rien à faire.
2. **Capacity/code (F3/F4)** — écrits aujourd'hui contre le **texte US**
   (`patches_mod_plus.json`) : chaque pile mod devra gagner ses **variants
   `eu`** (mécanisme prouvé par S3 : sauts + variants générés, `patches.json`
   dual-tree). **R5 (2026-11-17) : la pile PLUS tourne sur les DEUX bases** —
   ses patterns correspondent aux deux arbres au verbatim (EU : 162 appliqués
   / 26 ignorés / 0 échec), les entrées dex EU sont synthétisées par
   `gen_mod_dex_eu.py` (texte EN dans chaque slot de langue) et les ancres
   portraits sont identiques ; la garde `MOD=` exige `BASE=us` est
   **levée** (`build.sh`, plus les conventions `regions_<mod>.toml` /
   `patches_mod_<mod>.json` / `classify_ips.py --gate` —
   `platform/tools/README_mod.md`). Le mur de patchs est désormais complet sur les
   DEUX bases (S3 : 135+8 sur EU) → la voie S/R1 (boards, code mods) peut
   viser l'une ou l'autre ; les diffs fonctionnels des mods restent calculés
   contre l'US (référence commune de la scène, cf. 215 fct bit-identiques).
3. **Texte des mods (couche à concevoir)** : dans la base EU native, le
   texte apporté par un mod (noms dex, menus, art) arrive EN — pas de
   traduction FR/DE/… pour le contenu ajouté. Deux options :
   - **a) pack « mod text »** (pattern `lang_data` réanimé, `06` §5.2) :
     buffers + pack par langue, **fallback = texte EN du mod** ; coût :
     réactiver le chargeur en base EU pour les seuls symboles touchés par
     le mod ;
   - **b) simple 1.0** : variante mod = `BASE=us` (EN pur, zéro travail),
     l'EU multilingue reste la variante vanilla.
   **Décision prise au premier mod beta (PLUS, R5 2026-11-17) : le fallback
   de a, au niveau data** — `gen_mod_dex_eu.py` synthétise les entrées EU du
   mod avec le texte EN dupliqué dans chaque slot de langue (pas de chargeur
   réactivé, pas de traduction) ; l'art titre PLUS est appliqué aux 5
   variants de langue EU pour la même raison. L'option b est morte :
   `BASE=eu MOD=` compile et boot. Un vrai « pack mod text » par langue
   (option a proper) le supprime quand un mod livre du contenu non-EN.

**Portée de ce doc** : identité + IPS + taxonomie + mods. La couche données
(ops, CRC, ABI) : `06`. L'extraction EU : `07`.