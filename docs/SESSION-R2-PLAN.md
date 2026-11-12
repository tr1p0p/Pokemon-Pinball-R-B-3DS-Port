# SESSION R2 — PLAN + ÉTAT (lane R2 : options/filtres/touches 3DS/gyro)

> **Doc de relais R2.** Lecture obligatoire avec `docs/SESSION-R2-KICKOFF.md`
> (spec d'origine). **État au 2026-11-12 — partie 1 livrée, partie 2 à
> faire** ; le scope a été **corrigé par l'utilisateur** (voir §1).
> Session de référence : 2026-11-10/12 (commits R2 sur `eu-integration`).

---

## 1. SCOPE CORRIGÉ (verdict utilisateur, 2026-11-12 — **prioritaire** sur
   la spec d'origine du kickoff)

1. **L'option la plus importante de la lane = le mode d'affichage/rendu des
   écrans**, pas les filtres. Modèle exact : `Refs/zelda-tmc-3ds/` —
   `src/port/port_runtime_config.h` (`PortAspectMode` : stretch/fixed-ratio,
   `WindowScale` entier 1..N = pixel-perfect/upscalé, `InternalScale`,
   `UpscaleMethod`) + `port_imgui_display_tab.inc` (UI). Donc la ligne
   **ECRAN** du panneau doit offrir : **STRETCHED / PIXEL-PERFECT / UPSCALE**
   (et non juste FIT/GBA/2ECRANS) ; les filtres (NET/LINEAIRE/GRILLE) passent
   en option secondaire.
2. **Tous les menus DOIVENT suivre la logique JVPPBPort** : canvas continu
   sur les **2 écrans** (modèle PC = double affichage relié « no-split »,
   `PortRenderBegin/End` + `portMenuSize` dans `Refs/jvppbport/JVPPBPort/src/
   ppu.c`). L'écran Options est **fixe sur 2 écrans** (pas de bascule de
   vue). Ce qui « importe » pour l'affichage, c'est le **board / centre du
   gameplay** (split existant, intact).
3. **Bug connu texte** : le texte des valeurs du panneau garde en mémoire
   l'ancien choix et **se chevauche** — cf. §3 (bug 1).

## 2. LIVRÉ (partie 1 — session 2026-11-10/12)

- **Vues de présentation** (`presenter_3ds.c`, ~40 l.) : `gPortView` 0/1/2
  sur scènes non-split — 0 = FIT+miroir historique (vanilla exact, défaut),
  1 = fenêtre GBA 1:1 centrée haut, 2 = canvas à cheval (haut 0..239,
  continuation 160..239, bas 240..255 des cartes BG ; ancrage re-aligné
  « continu à travers la charnière »). Board (split/VOFS/wobble) **jamais
  touché**.
- **Config persistante** (`platform/3ds/source/config_3ds.c/h`) :
  `sdmc:/3ds/pinball.cfg` lu au boot (`Config3DS_Load`, avant
  `Platform_Init`), écriture atomique `.tmp`+rename (`Config3DS_Save`) —
  clés `view= filter= gyro= rumble=` (dernières 2 inertes, step 4).
- **Panneau options intégré à l'écran Options du jeu**
  (`platform/3ds/source/options_panel_3ds.c`) : 4 rangées (FILTRE/ECRAN/
  GYRO/SECOUSSE) dans les lignes tuile BG0 19..22 (y152..183, sous la box
  BUTTON CONFIG vanilla), fonte string-art JVPPBPort (CC0) convertie en
  tuiles 4bpp (contour auto, base tuile 192 — au-delà des 192 tuiles du
  texte cuit, max référencé 148), palette 0 (idx1 blanc / idx2 contour =
  look texte du jeu), slots curseur 7..10 repositionnés chaque frame.
  Un seul hook : `patches.json` → `src/options.c` `case OPTIONS_STATE_MAIN`
  → `PortOptionsPanel_Frame()` (prototype dans la surcouche
  `platform/common/port/include/gba/gba.h`).
- **Nav complète validée en session** : DOWN@6 entre au panneau, DOWN dans
  le panneau = intercepté (vanilla **inerte** sur slots 7..10 en STATE_MAIN
  : `cursorPosition++` borné `<6`), UP = vanilla (7→6), B = vanilla
  (inconditionnel), A/←→ = cycle valeur + `Config3DS_Save`, A@CREER =
  sous-écran EDIT vanilla (table restaurée + cellules vidées, état 3
  vérifié contre l'enum), A@rangées vanilla 0..5 = vidage panneau avant
  sous-écran BGM/SE.
- **Fichier modèle commenté** : `platform/3ds/pinball_debug.cfg.example`
  (view/filter/gyro/rumble/showfps + field/mode/lang/seed training).

### Mécanismes à connaître ( coût de redécouverte élevé )

- **Source de vérité d'affichage = `gPortView`** (probe volatile,
  presenter). `gPortConfig.view` = copie persistée. Panneau/label lisent
  `gPortView`, `Config3DS_Save` persiste `gPortView`. Le knob debug
  (`trainer.c`) ne touche que `gPortView`.
- **2 fichiers cfg, 2 portées** : `pinball.cfg` = tous les builds
  (`config_3ds.c`) ; `pinball_debug.cfg` = **seulement `DEBUG=1`**
  (`trainer.c`, inert sinon). Azahar lit `~/.local/share/azahar-emu/sdmc/`
  (pas le sdmc réel de la console).
- **Vanilla `options.c` navigation** (EU) : slots 0=BGM 1=SE 2..5=TYPE A-D
  6=CREER 7..12=sous-écran EDIT (libres en STATE_MAIN) 13/14=rumble GBP ;
  DOWN ne dépasse jamais 6 ; UP = `--` ; enum `stateMain` MAIN=0 BGM=1
  SE=2 BTNCFG_SELECT=3 BTNCFG_INPUT=4.
- Builds : `DEBUG=1 ./platform/tools/build.sh` (training) vs sans (normal) ;
  harnais `azahar_debug.sh run/shot` + stub GDB `:34567` (prints via
  `x/wd &gPortView`).

## 3. BUGS CONNUS (ordre de traitement conseillé)

1. **Texte panneau qui « garde l'ancien choix » et se chevauche** :
   `PanelText()` écrit les cellules de la chaîne **sans vider la fin de la
   région** → passer de LINEAIRE (9 car.) à NET (3 car.) laisse les 6
   dernières glyphes. Fix futur : vider la zone valeur (ex. cols 12..31 de
   la rangée) avant écriture, ou `PanelText` génère sur largeur fixe.
2. **Fond rose** derrière le panneau (la continuation montre le « hors
   écran » GBA, idx du BG1) — pas encore de **box** style JVPPBPort
   (`DrawOptionsPanel` : bandeau + rayures + bas arrondi depuis l'art de
   l'écran Options). Attendu par « affichage propre ».
3. **Fragment « OPTIONS » sur l'écran bas** en vue 2 (capture du 12/11) :
   les lignes BG 30..31 (y240..255) semblent contenir un doublon/du wrap —
   à investiguer (dump VRAM tilemap lignes 30-31 via GDB) ; le plafond
   `GBA_CONT_H 256` existe pour éviter le wrap 32×32 des clones.
4. (Mineur) `pinball_debug.cfg` sans `view=` n'écrase plus rien — OK, mais
   l'ordre boot est `Config3DS_Load` → `Port_DebugBoot` (debug prioritaire
   si présent) : à garder en tête pour les tests.

## 4. RESTANT (partie 2 — ordre proposé)

1. **Modes rendu ECRAN** (§1.1, TMC) : rework de la ligne ECRAN +
   `gPortView` (stretched = échelles non uniformes actuelles déjà présentes
   en branche0 ; pixel-perfect = 1:1 + margins ; upscale = k entier 2×/3×).
   Portée : `presenter_3ds.c` uniquement (aucun chemin board).
2. **Menus tous en canvas 2 écrans** (§1.2) : l'écran Options **fixe** sur
   les 2 écrans (aujourd'hui le panneau n'apparaît qu'en vue 2 et la vue est
   basculable — la rendre permanente pour les menus) ; puis les autres
   menus (title, main, dex = R3) sous le même modèle.
3. **Bug texte + box panneau** (§3.1, §3.2).
4. **Filtres GPU** : `C3D_TexSetFilter` existe aux 2 points d'appel
   (`gpu_render_3ds.c:595` BG cook, `bg_cook_3ds.c:329`) ; gate par texture
   (atlas menus/fonts restent NEAREST) ; grille LCD = overlay quad alpha.
   Pas de shaders (Pica ≠ D3D, limite assumée).
5. **Touches** : ZL→B, ZR→A, C-Stick→D-pad (`hidCstickRead` **absent** de
   la libctru installée → bitmask direct), tactile→A — `buildKeyInput()`
   (`platform_3ds.c`). **Gyro** = `hidAccelRead` (accéléro, pas `hidGyroRead`
   = °/s) → ±3px `wobX/tiltY`, hystérésis ±80mg, défaut OFF (Azahar sans
   accéléro → console). **Rumble** = secousse visuelle brève (pattern
   `pc/input.c`). `showfps` = `gPortGpuStats`/`gPortGpuDrops`.
6. **Validation + clôture** : captures A/B options off = vanilla exact,
   `arch/11` R2 ✅, `arch/04` §filtres, `08`, TODO/HANDOFF, commit + ff
   master. **Périmètre négatif** : pas de pokédex (R3), pas de 60fps (R6),
   pas de gameplay.

## 5. RÉFS CLÉS

- JVPPBPort : `screenmenu.c` (boxes), `ppu.c:849-1078` DrawOptionsPanel,
  `ppu.c:1142-1160` PortRenderBegin (fenêtre centrée + edges),
  `touch.c` PortSetMenuSize / `portMenuSize` (`ppu.c:521-531`),
  `layouts.c` (spread des rangées), `text.c` (fonte glyphes — source de
  notre fonte panneau).
- TMC : `port_runtime_config.h`, `port_imgui_display_tab.inc`,
  `port_filter.c/h`.
- EU : `src/options.c` (hook), `Refs/pokepinballrsEU/src/options.c` pour
  les diffs vanilla.
