# SESSION R2 — PLAN + ÉTAT (lane R2 : options/filtres/touches 3DS/gyro)

> **Doc de relais R2.** Lecture obligatoire avec `docs/SESSION-R2-KICKOFF.md`
> (spec d'origine). **État au 2026-11-13 — partie 1 ET partie 2 CODE
> LIVRÉ ; validation visuelle en attente** (l'émulateur était occupé par
> l'utilisateur en fin de session — voir §4A) ; le scope a été **corrigé
> par l'utilisateur** (voir §1).
> Sessions de référence : 2026-11-10/12 (partie 1) + 2026-11-13 (partie 2),
> commits R2 sur `eu-integration`.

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

## 3. BUGS CONNUS (état 2026-11-13 : 1, 2, 3 CORRIGÉS dans la partie 2)

1. ~~**Texte panneau qui « garde l'ancien choix » et se chevauche**~~
   **CORRIGÉ** : la racine n'était pas un vidage oublié mais la
   TRANSPARENCE — `PanelBox()` repeint toute la ligne avant les textes
   (les glyphes obsolètes disparaissent avec le fond), et les tuiles de
   texte sont maintenant **opaques** (fond = idx2, plus de 0 = backdrop
   rose entre les glyphes). Vider en tuile 31 (l'ancien fix) laissait
   transparaître le rose : ne plus faire.
2. ~~**Fond rose** derrière le panneau~~ **CORRIGÉ** : preuve ROM —
   `gOptionsText_Tilemap` lignes 19..31 = tuile vierge 31 (transparente,
   → BG1 → backdrop idx0 = rose `0x7D9F`) et la ligne 19 (y152..159)
   est **ENCORE dans la fenêtre** (art du cadre vanilla, BG1 0x25/0x01).
   Donc : panneau descendu aux lignes 20..23 (sous la fenêtre, la
   fenêtre reste vanilla-exacte) + **BOX** opaque pleine continuation
   lignes 20..31 (tuile port #288 en idx2 = brun `(132,74,0)` =
   `gOptionsBackground_Pals[2]`).
3. ~~**Fragment « OPTIONS » sur l'écran bas**~~ **CORRIGÉ** : racine =
   `BgCook_Render` dessine `H = height + 8` texels → sur l'écran bas
   (oy = −240) les 8 px de trop débordent PAST la ligne 31 de la carte
   32×32 et **wrappent sur la ligne 0** = le titre. Fix au niveau de
   l'appel : `GBA_CONT_DRAW_H = GBA_CONT_H - 8` (le cook repart à 256 =
   exactement la continuation 240..255 ; le repli non-cooké affiche une
   bande de 8 px au lieu de 16 — sans wrap).
4. (Mineur) `pinball_debug.cfg` sans `view=` n'écrase plus rien — OK, mais
   l'ordre boot est `Config3DS_Load` → `Port_DebugBoot` (debug prioritaire
   si présent) : à garder en tête pour les tests.
5. **(NOUVEAU, corrigé en cours de session)** la partie 1 référençait
   `gOptionsCursorPositionTable_Default` qui **n'existe qu'en base EU**
   (US : tableau en ROM constante) → **échec du lien de la régression
   US**. Fix : écritures/restore du tableau guardées `#ifdef PORT_BASE_EU`
   (sur US, les slots 7..11 gardent les positions US du hand, inoffensif).
   Leçon : lancer `BASE=us MOD=plus_v1_1_6 build.sh` après chaque patch
   qui touche un symbole du décomp.

## 4. PARTIE 2 — FAIT (code livré 2026-11-13, builds verts)

1. ✅ **Modes rendu ECRAN** (§1.1, TMC `top_view_3ds.c`) : `gPortView`
   0 **UPSCALE** (360×240 uniforme 1,5× = l'ancien FIT ⇒ défaut byte-
   unchanged) / 1 **PIXEL-PERFECT** (240×160 1:1 centré, bas noir) /
   2 **STRETCHED** (400×240, déformé). Panneau + `pinball.cfg` + docs à
   jour. Portée : `presenter_3ds.c` uniquement (aucun chemin board).
2. ✅ **Menus en canvas 2 écrans** (§1.2) : `mainState == STATE_OPTIONS`
   → canvas continu **forcé** (ancienne branche vue 2), gate
   `gPortView != 2` supprimé du panneau. Le panneau est donc toujours
   dessiné ; ECRAN ne s'applique plus qu'aux autres scènes non-split.
3. ✅ **Bug texte + box panneau** (§3.1, §3.2) : box pleine continuation
   (lignes 20..31, tuile #288 opaque idx2), panneau descendu en 20..23
   (ligne 19 = dans la fenêtre → la fenêtre reste vanilla-exacte),
   glyphes opaques.
4. ✅ **Filtres GPU** : `C3D_TexSetFilter` appliqué **par texture** dans
   `BgCook_Render` (atlas polices/sprites jamais touchés → texte net) ;
   NET = défaut = rendu inchangé. **Grille LCD** (filtre 2) = overlay
   `C2D_DrawImageAt` : tuile 8×8 (lignes/4 px, alpha 64) en WRAP
   REPEAT sur chaque écran = **2 draws/frame** (pas 320 rects).
   Pas de shaders (Pica ≠ D3D, limite assumée) ; repli PPU sans filtre.
5. ✅ **Touches + gyro + rumble + showfps** :
   - touches (`buildKeyInput`) : **ZL→B, ZR→A**, **C-Stick→D-pad** via
     les bits `KEY_CSTICK_*` déjà dans `hidKeysHeld()` (`hidCstickRead`
     absent de la libctru), **tactile→A** ;
   - **gyro** = `hidAccelRead` (accéléro, pas `hidGyroRead`) → ±3 px sur
     `wobX/tiltY`, hystérésis ±80 mg (≈40 raw @512/g — **seuil et sens à
     caler sur console**), service HID activé seulement si l'option est
     ON, défaut OFF ;
   - **rumble** = hook `patches.json` → `Port_RumblePattern()` sur
     `PlayRumble` (variante `eu` : bloc `#ifdef PLATFORM_PC` absent de
     l'US) → secousse visuelle N frames (table frames de `pc/input.c`),
     défaut OFF ;
   - **showfps** = 5e rangée du panneau + clé cfg → overlay citro2d
     (police système, `lang_select.c`) « fps  d drops » en haut écran haut.
6. ✅ **Doc** : ce fichier, `arch/11` (ligne R2), `arch/04` §filtres,
   `arch/08` MAJ, `TODO` bloc de session. **Périmètre négatif respecté** :
   pas de pokédex (R3), pas de 60 fps (R6), pas de gameplay.

**Bancs** : EU standard **137 patchs / 26 sautés / 0 échec, 78/78** ;
EU `DEBUG=1` 138/26/0 ; **US + MOD `177/0/0, 77/77`** (régression — le
nouveau patch gbplayer porte sa variante US).

## 4A. VALIDATION EN ATTENTE (à faire à la reprise)

- [ ] **Captures A/B « options off = vanilla exact »** (défauts : view 0 =
      UPSCALE = ancien FIT, filter NET, gyro/rumble/showfps OFF) — le
      panneau/le canvas forcés sur l'écran Options sont voulus (§1.2) :
      la comparaison vanilla porte sur le BOARD et sur les autres scènes.
- [ ] Vérifier à l'écran : box sans rose, texte blanc opaque, **plus de
      fragment « OPTIONS » en bas**, curseur main sur les 5 rangées,
      entrée/sortie EDIT (slots 7..11 restaurés en EU).
- [ ] Filtres 1/2 visibles (LINEAIRE sur les couches cuites, grille 4 px),
      showfps lisible, gyro/seuils sur **console** (Azahar sans accéléro),
      rumble sur board.
- [ ] Knob de test : `DEBUG=1 build.sh` + `options=1` dans
      `sdmc:/3ds/pinball_debug.cfg` → boot direct sur l'écran Options
      (la navigation au clavier n'est pas outillée).
- [ ] Alors : `arch/11` R2 ✅, captures, commit + ff master.

## 4B. PARTIE 3 — MODES ECRAN SUR LE BOARD (2026-11-14, commis)

Verdict utilisateur après test Azahar : **« les couloirs sont alignés, le
mode stretched semble très bien »** ✓ — STRETCHED validé à l'écran.

**Livré** (`f43fd1b` + `d9ed577` + `86f5368`) :

- **Ligne ECRAN = 4 valeurs** (`view=0..3`, cfg/panneau/trainer) :
  `0 ACTUEL` (board : k jvppbport 240/232 inchangé ; menus : l'ancien
  upscale = défaut), `1 PIXEL-PERFECT` (board : table 1:1, centrée par
  écran 72/32), `2 STRETCHED`, `3 GBA+`.
- **STRETCHED** (`boardGeom`) :
  - **sx = 320/208 ≈ 1,538 en jeu** → le bas ne garde que les colonnes
    **24..232** = 24 colonnes de bordure décor à gauche + 232..256 (la
    gouttière de lancement) à droite — **exactement les 2 zones
    rognables** repérées sur `Refs/img` (haut de table + gouttière déjà
    hors champ) ; le haut remplit 394/400.
  - **Dynamique** : `ballInLaunchChute || launcherCharging` →
    `320/256` (rien de rogné) pendant le lancement, puis ça se recolle
    en jeu — l'idée de l'utilisateur.
  - **sy = VIEW_K** commun (même distorsion des 2 côtés, bande basse
    16,5 px comme ACTUEL) ; clear **noir** (ma couleur
    `boardBackdrop()` lisait `gBgPltt[0]` = le gris du backdrop GBA →
    bande grise, corrigée).
- **LEÇON D'ARCHI (payée)** : l'alignement à la charnière se calcule en
  **coordonnées DEVICE**. Les 2 LCD sont centrés sur le boîtier → leurs
  centres coïncident en x → **centrer la table sur CHAQUE écran** (la
  formule qu'utilise déjà ACTUEL : `VIEW_TOP_OX`/`VIEW_BOT_OX`) = table
  continue. Caler à gauche (`ox=0` commun — l'erreur de la 1re version)
  décale la table de 40 px sur l'écran bas = couloirs cassés + bande vide
  asymétrique. Pixel-perfect en découle : 72 en haut / 32 en bas.
- **GBA+ (3) : implémenté mais CASSÉ à l'écran** (capture 14/11 :
  sprites en double, fragments de bannière, HUD à cheval). Chaîne mise en
  place : patch A4 conditionnel à `gPortCameraNative` (caméra native
  restaurée), branche `split && GBA+` = `Fill` des 2 bandes **sans
  `RestageOam`** + fenêtre GBA 240×160 étirée 400×240 en haut, écran
  bonus C2D en bas (SCORE = `gCurrentPinballGame->scoreHi/scoreLo`,
  HIGH = max des `gMain_saveData.highScores[2][8].data.parts`, CAUGHT =
  `gBoardConfig.caughtSpeciesCount`).
  **Diagnostic** : le render natif/Citro2D suppose des coordonnées
  écran (OAM brut, culling, sObjXOff) que la caméra restaurée ne garantit
  pas encore — les ~135 sites monde→écran du port reposent sur la
  neutralisation A4.
  **Fix proposé (verdict utilisateur) : rendre GBA+ avec la logique
  PPU émulateur** (`virtuappu_mode1_render_frame` sur la fenêtre GBA,
  le vrai rendu GBA) plutôt que le chemin natif — le PPU lit gIoMem/gVram/
  gOamMem tels quels = exactement la sortie GBA avec la caméra
  restaurée ; puis presenter le `sFrame` étiré 400×240 en haut (le
  repli PPU existe déjà, il suffit de forcer `gPortNativeGpu = 0` pour
  ce mode) + l'écran bonus en bas (C2D, déjà bon).

**Bancs** : EU 137/26/0 · 78/78 ; US+MOD 177/0/0 · 77/77 (après chaque
patch touchant un symbole du décomp).

**Reste** : (a) GBA+ via le chemin PPU (ci-dessus) ; (b) validation
produit des items de §4A (filtres, gyro sur console, rumble, showfps) ;
(c) `arch/11` R2 ✅ + ff master une fois (b) et (a) faits.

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
