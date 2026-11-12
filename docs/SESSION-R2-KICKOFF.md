# SESSION R2 — Options, filtres, touches 3DS + gyro (prompt de démarrage)

> **Ce fichier EST le premier prompt de la nouvelle session.** Copier le bloc
> ci-dessous tel quel dans une session OpenCode neuve. **Prérequis : R1
> livrée** (textures par couche → les filtres deviennent un choix de
> sampling) ; idéalement R4 (parité Sapphire).

> ## ÉTAT 2026-11-12 — partie 1 livrée, SCOPE CORRIGÉ
> **Lire `docs/SESSION-R2-PLAN.md` AVANT le prompt** : partie 1 déjà livrée
> (vues `gPortView`, `pinball.cfg`, panneau intégré à l'écran Options +
> navigation validée) et **3 corrections de scope de l'utilisateur** :
> (1) priorité aux **modes d'affichage type TMC** (stretched/pixel-perfect/
> upscale — `Refs/zelda-tmc-3ds`), (2) **tous les menus sous logique
> JVPPBPort canvas 2 écrans**, écran Options fixe sur les 2 écrans,
> (3) bug texte du panneau (valeur en cache qui se chevauche) noté §3 du
> plan. La spec ci-dessous reste valable pour tout le reste.

---

## Le prompt à coller

Tu es senior dev sur le port 3DS de Pokémon Pinball R&S
(/home/tripop/Dev/Pokemon-pinball-ds, branche **eu-integration**). Cette
session exécute la **lane R2 — options/filtres/touches 3DS/gyro**
(`docs/arch/11-roadmap-beta.md`, jalon 0.7).

### État projet (30 s)

- BASE=eu défaut, R1 livrée (cuisson BG par bande, toggle `gPortCooked`),
  R4 sapphire paritaire. Présentation : textures par couche×bande + 1
  quad/couche (sampling NEAREST actuel), sprites quads atlas.
- L'audio m4a tourne dans le jeu (m4a_port CPU) ; pas de ndsp.
- Le `.cia` est N3DS-boosté (804 MHz/L2/core2, RSF `pinball_cia.rsf`).

### Lecture obligatoire (ordre)

1. `docs/arch/11-roadmap-beta.md` §2 (sources) + `arch/04` (présentation) ;
2. **Modèle d'options** — `Refs/pokepinballrsEU/pc/settings.c` : struct plate
   `PcOptions` (host.h L71-95), table clé→champ `sEntries` (L11-39), défauts
   (L46-58), options vidéo appliquées instantanément ;
3. **Menu dans l'écran Options du jeu (style JVPPBPort)** —
   `Refs/jvppbport/JVPPBPort/src/screenmenu.c` (boxes L1-35 : PINBALL KEYS /
   SCREEN / MENU KEYS, `PortOptionsRowChange` L306-375) +
   `JVPPBPort/src/ppu.c:849-1078` (`DrawOptionsPanel` reconstruit le panneau
   depuis les backgrounds de l'écran Options eux-mêmes : bandeau, onglet
   coupé à la longueur du nom, rayures prises paires/impaire pour se
   raccorder, bas arrondi — `PanelSource` L906-967 ; texte en fonte du jeu,
   flèches, main-curseur parquée hors écran par `options.c` et redessinée
   `ppu.c:1051-1076`) + hooks `options.c` (L36-42 `CURSOR_POS_PORT_SCREEN`,
   L231-260, L525-560 capture de touches) ;
4. **Rumble** — `Refs/pokepinballrsEU/src/gbplayer.c` `PlayRumble` (L201-213)
   + `pc/hooks.c` `PcHook_Rumble` (L129-133) + `pc/input.c` L349-370 (table
   pattern→(moteur, frames)) : transposable ;
5. Notre entrée : `platform/3ds/source/main_3ds.c` (`Platform_UpdateInput`
   → `REG_KEYINPUT`), `platform/common/port/game_loop.c`, patches dual-tree
   (`platform/tools/apply_port_patches.py --base`, mécanisme S3 prouvé) ;
6. Gyro 3DS : vérifier dans libctru installée (`/opt/devkitpro/libctru/
   include/3ds/services/hid.h` — `hidGyroRead`/`hidAccelRead`/`hidCstickRead`)
   et l'exemple `Refs/3ds-examples` si présent.

### Spécification R2

1. **Options persistantes** : `sdmc:/3ds/pinball.cfg` (clé=valeur, modèle
   `sEntries`), écriture **atomique `.tmp`+rename** (modèle
   `Refs/jvppbport/JVPPBPort/src/sram.c:86-112`) ; lecture au boot, défauts
   = comportement vanilla exact (aucune option ne change le jeu par défaut) ;
2. **Menu intégré à l'écran Options du jeu** (pas d'overlay séparé) :
   boxes style-GBA dessinées avec l'art de l'écran Options (port JVPPBPort
   via patches dual-tree — **attention : `options.c` EU diffère de l'US
   (entrées langue), générer les variants `eu` avec le mécanisme S3**) ;
   entrées : AFFICHAGE (FILTRE <NET/LINEAIRE/GRILLE>, SCALE si utile),
   CONTRÔLES (mapping Circle Pad/ZL/ZR/tactile), GYRO <OFF/ON> (sensibilité),
   RUMBLE <OFF/SECOUSSE> (traduction patterns → secousse visuelle brève, off
   par défaut) ;
3. **Filtres** : NEAREST (défaut) / LINEAIRE / LINEAIRE+grille LCD légère
   (overlay quad alpha généré — subtil, borné, style `lcd.c` JVPPBPort mais
   côté GPU) ; sur textures par couche (R1) le sampling est un choix par
   quad — pas de shaders D3D (Pica ≠ D3D, limite assumée et documentée) ;
4. **Gyro = tilt** : incliner la console → action tilt/nudge du jeu (seuil +
   hystérésis, option ON/OFF + sensibilité) ; le jeu a une action tilt
   boutons (JVPPB `input.c` la mappe clavier) → synthétiser REG_KEYINPUT ;
5. **Touches 3DS mappables** : Circle Pad (menu/nav), C-Stick, ZL/ZR ;
   captures de touches dans le menu (modèle `options.c` L525-560) ;
6. Toggle debug existant (probes) exposé dans le menu (showFps).

### Validation / livrables

Menu navigable au pad, options persistées et rechargées, gyro tilt
fonctionnel (console ou Azahar ? noter la limite d'émulation — tester sur
console), filtres visibles sans dégrader la lisibilité, **défaut = vanilla
exact** (captures avant/après identiques options off). Docs (`11` R2 ✅,
`04` §filtres, `08`, TODO/HANDOFF), commit + ff master. Périmètre négatif :
pas de pokédex/écrans (R3), pas de 60fps (R6), pas de changement gameplay.

---
*(Généré 2026-11-09 — `7039c95`.)*
