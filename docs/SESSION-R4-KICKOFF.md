# SESSION R4 — Parité Sapphire (prompt de démarrage)

> **Ce fichier EST le premier prompt de la nouvelle session.** Copier le bloc
> ci-dessous tel quel dans une session OpenCode neuve. **Prérequis : lane R1
> livrée** (cuisson BG par bande — jalon 0.6, `arch/11` §3).

---

## Le prompt à coller

Tu es senior dev sur le port 3DS de Pokémon Pinball R&S
(/home/tripop/Dev/Pokemon-pinball-ds, branche **eu-integration**). Cette
session exécute la **lane R4 — parité Sapphire** (`docs/arch/11-roadmap-beta.md`,
jalon 0.6) : le board Ruby est « plutôt solide », Sapphire n'a jamais été le
centre — on le rend première classe.

### État projet (30 s)

- BASE=eu défaut, builds verts (EU 78/78, US 161/0), R1 (cuisson BG par
  bande) livrée : plus de « grillage », ~10-100 quads/bande. Fallback PPU
  intact, `gPortCooked` toggle disponible.
- Le mur de patchs existe sur les DEUX bases (161 éd. US / 135+26+8 EU) ;
  les patchs parks/indicateurs sapphire sont déjà appliqués (variants S3 :
  `src/sapphire_board_indicators.c` 5 éd. adaptées).
- Déjà dans le binaire : sapphire complet (code+data décomp), boards bonus
  dusclops/kecleon/kyogre/groudon/rayquaza/spheal compilés (hors-jeu par
  dette L3/scènes — `03` §6).
- **Lane D LIVRÉE (outil transversal)** : `DEBUG=1 ./platform/tools/build.sh
  all` = build debug — warp direct vers `field=sapphire` (+ les 7 autres
  boards) et modes `mode=catch|hatch|evo|travel|jirachi|bonus_hole|boss_hole`
  via `sdmc:/3ds/pinball_debug.cfg` (trace `sdmc:/3ds/pinball_debug.log`),
  skip des boot screens, combo SELECT+↑+R = menu debug natif du jeu,
  garde `gPortSramGuard` (rien de sauvegardé en training) —
  `docs/SESSION-D-KICKOFF.md`. Sert directement pour parcourir sapphire et
  les boards bonus sans l'intro ni le field select.

### Lecture obligatoire (ordre)

1. `docs/arch/11-roadmap-beta.md` §3 (R4) + `docs/arch/03` §6 (R0, budgets,
   Q6) + `docs/arch/04` §5-6 ;
2. `docs/PRATIQUES.md`, `docs/arch/08` (dette visuelle : bumpers, grotte,
   BALL SAVE→écran bas, torrent, P2 popup, P3 OAM 16 bits — vérifier ce qui
   est sapphire-specific) ;
3. Outils de validation : `platform/tests/b3_compare.py` (différentiel port
   vs oracle mGBA/gbarecomp, mode `--split` bandes), `platform/tools/
   {a4_budget_vram.py (calibré RUBY SEULEMENT — étendre), check_dma_flags.py,
   gen_parks.py}`, probes GDB (`platform/tools/gdb/check_board_data.py`,
   `parks_audit.py`, stub :34567) ;
4. Réfs : `Refs/pokepinballrsEU/src/{sapphire_pond_and_zigzagoon.c,
   sapphire_seedot_egg_shop.c, sapphire_board_indicators.c, sapphire_
   collision.c, sapphire_process3.c}` + notes de matching du README EU
   (`UpdateSapphireHatchMachine` : bannière dans un `do{}while(0)` —
   structure à connaître si on touche ce code) ;
5. `Refs/jvppbport/JVPPBPort/src/bios.c` : **ArcTan2 au rounding exact du
   BIOS** — le cap de vitesse de balle en dépend ; vérifier notre
   `platform/common/port/gba_bios.c` (ArcTan2/Sqrt/Div) contre lui (fix si
   divergent, avec test).

### Spécification R4

1. **Jouabilité sapphire** : partie complète (menu → board → catch/hatch →
   bonus kyogre/spheal), captures Azahar vs oracle à chaque écran, écarts
   consignés puis corrigés (le mur de patchs est déjà appliqué — chercher
   ce qui reste différent : indicateurs HUD, pond/zigzagoon, seedot shop,
   machine hatch, palette partagée egg/Spoink slot 11 swappée par caméra —
   cf. JVPPB `staticview.c:452-493 FixSharedPalette`) ;
   **outillage : si le build `DEBUG=1` (lane D, `docs/SESSION-D-KICKOFF.md`)
   existe, utiliser son warp (board bonus direct + modes) pour itérer vite —
   sinon le créer en premier (c'est sa raison d'être)** ;
2. **Q6 sur base cuite** : Kyogre/Spheal réécrivent BG3 par frame → mesurer
   le coût de cuisson sur ces boards (probes avant/après), ajuster
   l'invalidation si besoin ;
3. **`a4_budget_vram.py`** : calibrer sapphire (exit 1 si écart) ;
4. **BIOS exact** : ArcTan2/Sqrt vérifiés bit-level (test unitaire vs JVPPB
   `bios.c`) ;
5. **Boards bonus** : les 6 jouables via field select, rendu vérifié (la
   présentation « fancy » est R3 — ici on valide le JEU).

### Validation / livrables

`b3_compare.py` vert sur sapphire (bandes), captures avant/après, probes
documentées, docs (`11` R4 ✅, `04`/`08` dette mise à jour, TODO/HANDOFF),
commit style dépôt + fast-forward master. Perimètre négatif : pas de R2/R3,
pas d'UI, pas de mods.

---
*(Généré 2026-11-09 — `7039c95`. État « 30 s » à rafraîchir si des lanes ont
avancé entre-temps.)*
