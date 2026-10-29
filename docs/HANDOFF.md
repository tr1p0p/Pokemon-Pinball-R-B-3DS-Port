# HANDOFF — Pokémon Pinball RS → 3DS · Session 2026-10-29 (2)

> Lis aussi `docs/ARCHITECTURE.md` (pipeline, état §5, **§4.5 IPS/data/langues**),
> `docs/TODO.md` (suivi détaillé). PRATIQUES = règles du projet (C gnu11 pur,
> R10 flags, hot paths, pas de div flottant dans les boucles lignes).

## 1. RÉSULTAT DE LA SESSION (validé par l'utilisateur)

**« Les blinks marchent ! La charge pikachu fonctionne normalement et le
cadre des terrains est au bon endroit, et la capture fonctionne maintenant !
C'est un succès ! »** — build final **94 patchs / 0 échec**, rendu ≈95 %.

1. **L1 lanceur « sprite alpha » CLOS** (voir §2.1) — la coupure x=240
   était légitime GBA (X OAM identiques oracle/port) ; le vrai bug était
   la palette du slot 11 partagée. Le glitch résiduel ~1 s pendant
   l'envol est **GBA-pur → décision utilisateur : ACCEPTER tel quel**.
2. **Grille capture** : réparée (6 cases + bordures s'affichent).
3. **Blinks board** : réparés (lamps/hole/trap/power-up/saver/flèches).
4. **Jauge pikachu** : cachée au repos, visible seulement pendant l'event.
5. **Nouveau bug signalé (NON traité)** : au passage **magasin (evo
   shop)**, une **barre UI « Kart » reste collée sur l'écran du bas** et
   persiste jusqu'à ce qu'un événement « clean » la board (catch'em
   mode) → **item n°1 de la prochaine session**.
6. Reste ouvert : field select (L3), straddle 232, blend R4, HUD A7,
   view_policy/xBRZ, son — voir TODO.

## 2. CAUSSES RACINES RÉSOLUES (2026-10-29, session 2)

**2.1 « Cochon = une couche alpha » = palette slot 11 partagée mal
choisie.** `PAL_IX_HATCH_EGG == PAL_IX_SPOINK == 11` : le slot sert au
cochon (spoink) ET au nid hatch + cave + machine segment — **un seul
gagnant par frame**, choisi par le gate `if (cameraYViewport < 170)`
(UPDATE anim choc : `main_board_launcher_and_cutscenes.c` +
`main_board_edge.c`). **2 patchs « gate de culling ouvert »** (notes
fausses) avaient forcé `if (TRUE)` → toujours la frame hatch → cochon
aux couleurs du nid. **Fix : patchs RESTAURÉS** (80 patchs après), gate
remis à `YV < 170` : live `YV=272` → branche else → frame spoink
(`gFieldVariant_Pals[f][dimming*2+1]` = ROM 0x137b5c) = celle de
l'oracle. Méthode : palette live/dumps localisée dans la ROM (0x137b3c
vs 0x137b5c = 2 frames voisines de la table), preuve par watch GDB.
**Glitch résiduel (envol bille, YV 272→78 pendant ~1 s)** : même
bascule, **oracle fait identique** (pal11 bascule dès YV<170) — sur
GBA le cochon est hors de la fenêtre 160 px à ce moment-là, sur nos 2
écrans il reste visible = **artefact du split, pas un bug. Accepté.**
Les bugs « feu du nid » = même racine (slot partagé).

**2.2 Grille capture invisible = seuil de culling en coord écran GBA.**
`if (group->baseY >= 200) park` exprimait « hors écran 160 px » sur une
position `X - cameraYOffset` ; avec `cameraYOffset = 0` (A4 monde
absolu) ça devient `X >= 200` sur un Y **monde** → toute la moitié basse
du board [200,448) parkée à 600 → la grille (Y monde 292-333) jamais
affichée. **Fix : 13 sites en `>= 448`** (park seulement hors du monde) :
`all_board_portrait_display` ×4 (cases/trims/bordures),
`main_board_catch_tile_logic` ×4 (reveal + burst),
`main_board_catch_normal_and_jirachi_modes` ×4,
`main_board_launcher_and_cutscenes` ×1 (ce dernier = `= 200` non
converti = ghost en bande 0). Patchs **appendés** en fin de liste
fichier (vieux = état overlay exact, count==1 vérifié).

**2.3 Blinks morts = assemblage data avec l'include décomp non
patché.** Les tables d'art blink (`rom_2.s`, 53 usages
`BG_ADDR_FOR_BOARD_WRAP`) étaient assemblées par `cpp -I include` depuis
`$DECOMP` → macro **ancien anneau** `0x06008xxx..0xD7FF` = zone que le
split ne route pas (et que `Fill` réécrit) → DMA d'art écrites mortes.
La clé-ombre `0x0602xxxx` existait déjà côté C (patch defines.h) mais
**n'atteignait jamais les data**. Fix en 4 morceaux :
1. `build.sh` data : includes alignés sur la compilation C
   (`-I $COMMON_INC -I $PORT_INC -iquote/-I $OVERLAY/include`) +
   `-x assembler-with-cpp` ;
2. **guard `#ifndef __ASSEMBLER__`** autour des includes C
   (`port/gba_mem.h`, `port/gba_dma.h`, `stddef.h`) dans les **3
   surcouches** `io_reg.h`/`macro.h`/`gba_c_defines.h` (+ le générateur
   `gen_port_io_reg.py`) — le C inline plantait `as` ;
3. **macro sans suffixes C** (`1024u`/`(u32)` = erreur GAS) : forme
   `0x06020000 + ((y)+1)*1024 + (x)*32` (déjà unsigned en C, zéro
   warning) ;
4. **Preuve : 149 constantes `0x0602xxxx` dans `rom_2.o`** (0 avant),
   anneau quasi éliminé. Discriminant utile : slingshot/shop (zone
   `0xD800+` = art BG1 vivant) clignotaient déjà, lamps/holes/trap
   (charblock2) non → colmaté.

**2.4 Jauge pikachu en permanence = park GBA `180` manqué par le
sweep A4.** `ProcessChargeIndicator` (`main_board_to_be_split.c:491`)
pose `baseY = 180` au repos → OAM y = 164 ≥ 160 = **caché sous l'écran
GBA**, mais le sweep A4 ne cherchait que le littéral `200` → en monde,
164 = centré, bande 0, **affiché en permanence**. Fix : repos `180` →
`600` (l'event = `fullChargeSlideAnimTimer` slide `80+offset` reste tel
quel = l'affichage légitime). `parks_audit.py` **élargi** aux littéraux
`{160,164,168,180,184,200,244}` pour attraper la famille.
⚠️ La famille des parks non convertis reste **partiellement** en
survey : `to_be_split` 632/672/674/711/1131/1141/1255/1268/1573/1820/
1896/1964, `pichu_entity` 283/391, `ruby_trigger_targets:66`,
`ruby_ramp:165`, `all_board_process4:201`, `portrait_display`
259/320/330/339/347 (clamps `>=180`), `all_board_process7` 222/299 +
`oamData->y=200`, `launcher_and_cutscenes:691`, `groudon/kyogre/
rayquaza/intro/to_be_split:407` (`>= 200` encore en coord écran → OK
pour l'instant = scènes bonus non exposées).

**2.5 Outillage** : `b3_compare.py` — `sFrame` est un **pointeur**
(linearMemAlign, Phase C) : le dump doit `set $sf = *(unsigned int*)sym`
+ garde nul (sinon débordement `.bss` → tout le script GDB abort au
tick 1).

## 3. INTERDITS (règles — MAJ vs avant)

- **NE PAS ouvrir de gate sur de la LOGIQUE déguisée en culling** :
  le gate `YV < 170` du slot 11 EST un sélecteur de palette (bug 2.1),
  `>= 200` est un culling écran→monde (bug 2.2). **Avant tout patch,
  identifier ce que le `if` SÉLECTIONNE** (palette/position/appel) vs ce
  qu'il cull.
- **Ne jamais ré-appliquer un park `200`/`180`/etc. tel quel en
  coord monde** : seuil `>= 200` = écran GBA → convertir en `>= 448`.
- Surveiller `parks_audit` (LIT_Y élargi) après chaque session.
- NE JAMAIS remettre une force-TRUE sur tous les groupes · NE JAMAIS
  re-geler `cameraYViewport` · flips GBA réels · route size-aware ·
  `cameraYOffset = 0` (A4) conservé · `patches.json` count==1 (append
  les patchs post-état-overlay, vieux = texte overlay exact).
- **GDB** : pas de gros dumps pendant le jeu (casse la présentation) ;
  watch sur des champs **transitionnels** seulement (watch
  `ballTouchingSpoink` = oscille à chaque frame = 2067 hits = jeu à
  2-5 FPS injouable → watch `spoinkEntityState` = 5-6 hits/lancement).
  **Demander à l'utilisateur d'aller sur la scène** au lieu de
  reconstruire des scénarios auto (règle explicite de l'utilisateur).
- `Refs/` = 8 repos git imbriqués : jamais commités ici.

## 4. OUTILS (session + nouveaux)

- `./platform/tools/build.sh all` — **94 patchs / 0 échec** (14 ajoutés
  ce soir : 13 seuils monde + 1 park pikachu).
- `./platform/tools/azahar_debug.sh {run|shot|loop}` — captures 3840×1080
  (×2 des coords affichées).
- **Watchs GDB légers** (`platform/tools/gdb/` inchangé + recettes) :
  script `watch spoinkEntityState` avec printf d'état complet (st/fr/
  camX/YV/attr0-1-2 des 3 oids relus depuis la table groupe à CHAQUE
  hit — les oids sont réalloués en cours d'anim, ne jamais figer les oids).
- Scripts oracle session : `/tmp/opencode/l1/{l1_probe,ora_launch}.py`
  (schedule board + maintien A + dump struct EWRAM `gPinballGameState`
  = 0x02000000, `gMain` = 0x0200b0c0 via `read_emu_ewram`).
- Protocole oracle = PIEGES §3 (inchangé). Clés de lecture struct
  décomp : `cameraYViewport@0x68`, `cameraXOffset@0x58`,
  `paletteDimmingIx@0x6F`, `spoinkEntityState@0x163`,
  `fullChargeSlideAnimTimer@0x16A`, `hatchMachineActive@0x342`.
- PIÈGES GDB payés cette session : symboles typeless → `&sym` ou addr
  nm ; `printf` args compte exact ; `gCurrentPinballGame` = **pointeur**
  (à déréférencer) ; GDB dump sFrame = déréférencer le pointeur.

## 5. ORDRE DE LA PROCHAINE SESSION

1. **Barre UI magasin (evo shop) collée sur l'écran bas** — « reste
   jusqu'à ce qu'un autre événement clean la board ». Piste : groupe
   d'UI shop non désactivé à la sortie du shop (FAux = `active` laissé
   TRUE ?) ou park manquant — `obj_state.gdb` au moment du bug + grep
   du code shop (`evo shop`, `DrawShop`, kart/kuribo ?). Scène à faire
   reproduire par l'utilisateur.
2. **L3 field select** (scène non-split, éléments manquants, jamais
   investiguée).
3. Puis : straddle 232 → blend R4 → HUD A7 → view_policy/xBRZ → son.
4. **Partie B architecturale (validée en début de session)** :
   couche profil ROM + pipeline IPS data-only + langues = **§4.5
   d'ARCHITECTURE.md** — ne pas commencer avant les items visuels.
5. Surveillance : parks famille non convertie (§2.4), wipe (`watch
   &sOrig3` muet, `RECAP=0`), saphir (gates inversées + FX 44-47).
