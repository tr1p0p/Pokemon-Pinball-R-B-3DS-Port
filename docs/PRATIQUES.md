# PRATIQUES — Pokémon Pinball RS (port 3DS/DS)

> Adapté de `PRATIQUES.md` du projet T2K (Tempest 2000), réduit aux règles
> qui s'appliquent à ce port. Les règles marquées **[T2K]** sont propres à
> T2K et ne s'appliquent pas ici ; elles sont listées pour la clarté.

## Principe directeur

Le code du jeu est du **fixed-point pur** : aucun flottant dans les 77
fichiers de `src/`. C'est vérifié (voir §2). Cela simplifie énormément les
contraintes numériques : R2, R3, R4, R6, R7, R9 (les règles VFP) sont
**structurellement inapplicables** au code du jeu.

Elles restent applicables à **notre** code de port (PPU, présentation,
upscaler), qui manipule des entiers mais dont les buffers sont en pixels.

---

## 1. Faits établis sur ce projet (mesurés, pas supposés)

| Fait | Comment mesuré | Conséquence |
|---|---|---|
| Le jeu n'utilise **aucun flottant** | `grep -rE "\b(float\|double)\b" src/ include/` → 2 hits, tous des `typedef` dans `include/gba/types.h` | R2/R3/R4/R6 : inapplicables au code du jeu |
| Le jeu n'utilise **aucune division par une variable dans une boucle critique identifiée** | `nm -u` sur les 77 objets : 9 objets référencent `__aeabi_idiv`, 6 référencent `__aeabi_uidivmod` | R11 : **applicable**, voir §4 |
| Le jeu n'utilise **ni fenêtres ni affine BG** | `REG_BG2PA`…`REG_BG3Y` écrits **zéro** fois dans `src/` | Le PPU n'a pas besoin du support affine BG |
| Le jeu utilise l'**OBJ affine** | `SetMatrixScale()` écrit `gOamBuffer[].affineParam` | Le PPU doit supporter l'affine OBJ (il le fait) |
| Le jeu utilise le **mosaïque** sur BG1-3 | `BGCNT_MOSAIC` + `REG_MOSAIC` | Support mosaïque requis (présent) |
| La board fait **448 px** de haut | Dump de `ruby_board_bg3_tilemap.bin` : 4096 o = 32 col × 64 lignes, lignes 0..55 non vides | Le split se fait à 232 px |

### Les 13 objets qui paient une division entière (R11)

Mesuré par `arm-none-eabi-nm -u` sur les objets du port :

```
all_board_process4.o        __aeabi_idiv
main_board_center_capture_hole.o  __aeabi_idiv, __aeabi_uidivmod
main_board_charge_spinner.o       __aeabi_idiv
main_board_intro_mode.o           __aeabi_idiv, __aeabi_uidivmod
main_board_pichu_entity.o         __aeabi_idiv
main_board_catch_hatch_picker.o   __aeabi_uidivmod
main_board_catch_tile_logic.o     __aeabi_uidivmod
spheal_process3.o                 __aeabi_uidivmod
util.o                             __aeabi_idiv
intro.o, titlescreen.o, high_scores.o, m4a.o   (divisions hors boucle chaude)
```

**Règle pour ce projet :** on ne « nettoie » **aucune** de ces divisions.
Elles font partie du code de référence, dont le comportement est l'oracle.
Une division remplacée par une multiplication fausserait la physique.

Exception : si une division se retrouve dans une **boucle par frame** et que
le profil 3DS montre un coût réel, on l'**exempte explicitement** (voir §5),
on ne la modifie pas.

---

## 2. Règles numériques applicables

### R2/R3/R4/R6/R7/R9 (VFP) — inapplicables au code du jeu

Le code du jeu est en entier fixe. **Ne pas** introduire de flottant dans le
code du jeu : cela romprait l'égalité bit-à-bit avec la ROM de référence.

Pour **notre** code de port (PPU, vue, upscaler), la règle générale est
simple : **rester en entier**. Le PPU travaille déjà en `uint32_t` (pixels
ABGR8888). La politique de vue (`view_policy.c`) est en entier.

Si un besoin de flottant apparaît (interpolation, dégradé), le placer dans un
chemin **froid** (configuration, menu) et non dans la boucle de rendu.

### R10 — Flags de build : la baseline devkitPro

Le template 3DS de devkitPro impose :

```makefile
ARCH := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
```

**Règle pour ce projet :** ces flags doivent atteindre les commandes de
compilation **et** de linkage de la cible 3DS.

- `-mtp=soft` : sélectionne l'accès au pointeur TLS (`__aeabi_read_tp`).
  Ne pas le retirer « comme optimisation flottante » — c'est sans rapport.
- `-mfloat-abi=hard` : sûr ici, **parce que le jeu n'a aucun flottant**
  (cf. §1). L'ABI ne concerne donc que le code de port.
- **Ne pas** ajouter `-ffast-math` ni `-Ofast` : même sans flottant, ces
  flags changent l'ABI et la génération de code.

⚠️ **Point d'attention pour le port** : le code du jeu doit rester
**compatible avec l'ABI hard-float du 3DS**, tout en étant compilable
pour GBA (pour l'oracle agbcc). C'est sans conflit, car il n'y a pas de
flottant. Mais cela signifie qu'on ne peut **pas** compiler le jeu avec
`-mfloat-abi=soft` et lier avec `-mfloat-abi=hard` : les deux compilation
et linkage doivent utiliser le même ABI.

### R11 — Division entière par une valeur d'exécution

L'ARM11 n'a **pas** d'instruction de division entière : le compilateur
émet `__aeabi_idiv` / `__aeabi_uidivmod` (helpers logiciels).

**Règle pour ce projet :**

1. **Code du jeu** : on ne touche à rien (cf. §1). Le code de référence
   est l'oracle de fidélité.
2. **Code de port** : éviter la division entière par une variable dans
   une boucle par frame. Le PPU vendoré (VirtuaPPU) contient de telles
   divisions : on les a mesurées avant de décider.

Le cas typique à surveiller : la normalisation d'une coordonnée par la
largeur/hauteur de la destination, dans la boucle de blit.

Forme sûre quand le diviseur est une **constante de compilation** : le
compilateur utilise multiplication + décalage (pas de helper).

### T1 — Résoudre, ne pas chercher

Ne pas itérer vers une valeur dont on connaît la forme fermée.

Exemple réel de ce projet : la hauteur de bande affichée. On ne calcule
pas `while (h > 0) h--` ; on calcule directement
`dstH = srcH * dstW / srcW` une fois, hors de la boucle.

C'est déjà le cas dans `view_policy.c` : tous les rapports sont calculés
une fois, puis appliqués.

### T2 — Pas de comparaison flottante dans une condition de boucle

Inapplicable (aucun flottant). Pour l'équivalent entier : une condition de
boucle doit ideally avoir une **borne d'itérations** claire plutôt que de
dépendre d'une comparaison qui peut tourner une fois de trop.

---

## 3. Citra2D / GPU — les pièges documentés par T2K

> Section la plus importante pour la suite. Ces règles viennent de l
> expérience de T2K sur 3DS et ont évité de nombreux bugs.

### P1 — Cycle de vie, veille et reprise

- L'application **doit** appeler `aptMainLoop()` régulièrement et sortir
  quand il renvoie `false`. Ne pas le remplacer par une boucle infinie.
- Utiliser `aptHook` pour le travail spécifique de suspension/reprise.
- **Le jeu ne doit pas avancer pendant une suspension** : on ne laisse
  pas le temps écoulé pendant la veille faire avancer la simulation.
  → Dans notre cas : le compteur `gPortFrameCounter` est l'horloge, et
  il n'avance que d'une unité par frame présentée. Une suspension
  suspend donc naturellement la simulation. C'est le bon comportement.
- Les échecs d'initialisation et l'arrêt normal ne doivent libérer que
  les ressources **acquises**, dans l'ordre des dépendances.

### P2 — Propriété de l'état de frame Citro3D/Citro2D

- Initialiser les bibliothèques graphiques **avant** de créer ou
  d'utiliser leurs ressources ; **vérifier les appels susceptibles
  d'échouer**.
  → `C3D_Init` / `C2D_Init` avant `C3D_TexInitVRAM` (qui échoue si la
  VRAM est saturée). TMC documente ce point : l'échec de
  `C3D_TexInitVRAM` est **fatal** pour l'écran haut.
- **Un état de rendu a un propriétaire documenté.** Les workers peuvent
  préparer des données, mais ne doivent pas muter l'état Citroën3D/Citro2D
  partagé sans une conception de sérialisation vérifiée.
  → Conséquence directe pour nous : **le PPU tourne sur le thread
  principal**, il n'y a pas de worker GPU. TMC utilise un worker pour
  l'écran bas (UI procédurale) ; nous n'en avons pas besoin au
  départ.
- Dessiner **seulement après** un `C3D_FrameBegin()` réussi, et
  **apparier** chaque begin réussi avec **un** `C3D_FrameEnd()`.
  → TMC documente le piège : `C3D_FrameBegin()` **sans timeout** gèle le
  thread principal si le GPU se bloque ; `C3D_FRAME_NONBLOCK` fait
  perdre des frames (et TMC l'a abandonné : perdre des frames n'est pas
  le bon comportement).
- Si on mélange Citro2D et du rendu Citro3D custom : `C2D_Flush()` avant
  de changer d'état, `C2D_Prepare()` au retour en 2D.
  → Nous n'utiliserons **que** Citro2D (rendu 2D pur). Pas de mélange.

### P3 — Complétion GPU, visibilité du cache, pacing

- Les buffers vertex/index/textures doivent rester **valides** jusqu'à ce
  que le GPU ait fini. Ne pas écraser une ressource en vol.
  → TMC documente le piège exact : `C3D_SyncDisplayTransfer()` **ne
  bloque pas** à l'intérieur d'une frame (il ne fait que *mettre en
  file*). Le vrai point de blocage est `C3D_FrameBegin()`, qui attend la
  queue précédente. C'est ce synchronisme qui rend sûr le fait de
  réécrire le buffer d'upload pendant que le GPU lit.
- Distinguer trois obligations : propriété CPU, visibilité cache
  CPU/GPU, complétion GPU. Un lock ou un flush de cache **n'est pas** un
  fence de complétion GPU.
- `C3D_FrameEnd(0)` flush la mémoire linéaire avant l'exécution de la
  queue. Changer les flags de fin vers `GX_CMDLIST_FLUSH` change la
  politique de flush ; ça ne signifie pas que tout buffer écrit par le
  CPU est automatiquement couvert.
  → **Cache flush obligatoire** avant chaque `C3D_SyncDisplayTransfer` :
  TMC utilise `Platform3DS_CleanDataCache(pixels, pitch*h*4)`. C'est
  documenté comme **OBLIGATOIRE**.

### P4 — Synchronisation des workers et arrêt

- Documenter propriété et durée de vie des données partagées.
- `volatile` seul **n'est pas** une synchronisation.
- À l'arrêt : signaler les workers, débloquer leurs attentes, confirmer
  leur fin **avant** de libérer les données.

→ Nous n'avons **qu'un seul thread** pour l'instant (le PPU sur le thread
principal). C'est le choix le plus simple et le plus sûr. Un worker pour
l'upscaler xBRZ est envisageable plus tard (le xBRZ ×2 est coûteux), mais
alors avec un buffer de sortie distinct et un handoff explicite.

### P5 — RomFS, accès SD, streaming

- Si on utilise RomFS : l empaqueter pour chaque format livré, le monter
  avec `romfsInit()` **avant** accès, le libérer après.
- Chemins explicites (`romfs:/...`).
- Distinguer un asset complet d'une lecture courte ; distinguer une
  sauvegarde réussie d'une écriture/fermeture échouée.
- **Un chemin `romfs:` n'est pas la preuve que l'accès est gratuit ou
  resident.**

→ Pour ce projet : les assets sont **re-liés dans l'ELF** (décision D6 du
plan), donc pas de RomFS pour l'instant. Le RomFS ne servirait qu'à la
sauvegarde et aux fichiers de configuration.

### P6 — Preuves pour les changements de chemins plateforme

| Zone modifiée | Preuve requise |
|---|---|
| Build / math | Commandes de build propres, versions des outils, désassemblage pertinent, contrôles de fidélité |
| Rendu / synchro | Pacing en scène chargée, réutilisation de buffer sous charge, démontage propre des ressources |
| Cycle de vie / workers | Retour HOME, veille/reveil du lid, pause/reprise répétés, sortie propre, pas d'attente bloquée |
| Fichiers / streaming | Assets empaquetés dans chaque format, gestion des erreurs de lecture |

→ **En particulier pour nous :** la preuve du rendu doit être une
**capture d'écran lue à l'œil**, pas « le build est vert ». T2K l'écrit
explicitement : « Treat a green `.3dsx` as a perf pass. OG profile,
looked-at frame. »

---

## 4. Structure du code (héritage T2K, langage)

**Règle :** C pur, sans exceptions, sans RTTI, sans virtual, sans
`std::function`/`std::bind`, sans templates définis par le projet.

Le code du port est du **C** (compatible C11/gnu11), pas du C++.

Raisons (adaptées) :
- le code du jeu est du C décompilé ; l'interop est directe ;
- pas d'héritage : la séparation des responsabilités se fait par
  **fichiers**, pas par hiérarchie ;
- `volatile` seul n'est pas une synchronisation (cf. P4) : on préfère des
  primitives explicites.

Les comments, les noms explicites, les structures simples et les fonctions
libres restent permis et encouragés.

**Stack des threads 3DS :** si on ajoute un worker, on respecte la pile
donnée. Pas de récursion, pas de grands tableaux locaux dans un worker.

---

## 5. Format d'exemption

Si une règle doit être suspendue pour un site donné, on utilise exactement
cette forme en ligne :

```c
/* @vfp-exempt R11 — <raison>. measured <cout ou n/a>. Verified <YYYY-MM-DD>. */
```

Dans ce projet, la seule règle susceptible d'être exemptée est **R11**
(division entière). Exemple :

```c
/* @vfp-exempt R11 — division par la largeur de l'ecran, une fois par
 *   frame, pas par pixel. measured 0.02 ms/frame. Verified 2026-10-26. */
```

Une exemption **n'est pas** un TODO : elle enregistre une raison examinée.

---

## 6. Ce qu'on ne fait PAS

- On ne modifie pas les maths du jeu pour « optimiser » : le code de
  référence est l'oracle, et le profil n'a pas encore été capturé.
- On n'introduit pas de flottant dans le code du jeu.
- On ne remplace pas `ArcTan2`/`Sqrt`/`LZ77` par des approximations : ils
  sont **bit-exacts** par rapport au BIOS GBA (393 216 points, 0 écart).
- On ne « nettoie » pas les divisions entières du jeu.
- On ne lit pas `mode1_memory.io_mem` directement pendant le rendu : il
  faut passer par `virtuappu_mode1_io_read16/32`, qui honorent le
  snapshot par thread (piège documenté par TMC).
- On ne perd pas de frames pour « éviter un blocage » : mieux vaut
  bloquer proprement.

---

## 7. Vérifications rapides

```bash
# 1. Le jeu n'a toujours pas de flottant (doit sortir 2 hits : les typedef)
grep -rE "\b(float|double)\b" upstream/pokepinballrs/src/ upstream/pokepinballrs/include/

# 2. Les tests hotes passent
gcc -O2 -Wall -Wextra -std=c11 -o /tmp/t_bios -I platform/common \
    platform/tests/test_gba_bios.c platform/common/port/gba_bios.c \
    platform/common/port/gba_lz77.c platform/common/port/gba_mem.c \
    platform/common/port/fatal.c && /tmp/t_bios

gcc -O2 -Wall -Wextra -std=c11 -o /tmp/t_view -I platform/common \
    platform/tests/test_view_policy.c platform/common/view/view_policy.c && /tmp/t_view

# 3. Les drapeaux DMA du port sont synchronises avec le decomp
python3 platform/tools/check_dma_flags.py

# 4. La chaine de reference est toujours bit-identique
cd upstream/pokepinballrs && make -j$(nproc) && sha1sum pokepinballrs.gba
# attendu : 9fec81ce2c5df589e0371a0bf2f92a5fe8db730b
```

---

## 8. Références

- `PRATIQUES.md` (projet T2K) — source de ce document.
- `upstream/3dbrew/` — documentation hardware 3DS (ARM11, GPU, HID, DSP).
- `upstream/zelda-tmc-3ds/docs/` — pitfalls PICA200/Citro2D mesurés sur
  le terrain (`OLD3DS-HANDOFF.md`, `perf-render-threads-*.md`,
  `gpu-rasterizer-parity-notes.md`).
- `upstream/pokepinballrs/DEBUG.md` — chaîne de débogage GBA.
- `retrointernals/gba-bios-reference` — comportement bit-exact du BIOS GBA
  (`ArcTan`, `ArcTan2`, `Div`, `Sqrt`, `LZ77`).
