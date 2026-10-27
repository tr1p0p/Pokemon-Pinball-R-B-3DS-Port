# HANDOFF — Pokémon Pinball RS → 3DS/DS — Session 2026-10-27 (fin de session)

> Lis aussi `docs/TODO.md` (suivi détaillé) et le plan `~/.opencode/plan/PLAN-2026-10-27-rendu-2-bandes.md`.
> PRATIQUES = règles du projet (C gnu11 pur, R10 flags, R11 divisions, P1-P6 GPU, exemptions `@vfp-exempt`).

## 1. ÉTAT À LA FIN DE SESSION

**Validé :**
- **B3 : le port reproduit l'état du jeu octet à octet.** `platform/tests/b3_compare.py` (dumps mémoire port vs oracle mGBA, alignement `--offset 370`) : ticks 700/2100/3000/3500 = VRAM, palettes BG+OBJ, OAM, IO **identiques**, et **0 pixel de différence** sur les écrans field-select et titre après correctifs PPU (vérifié avec `emu_screenshot` vs dump `sFrame`).
- **P3 pacer** (jeu à 59 Hz même si rendu plus lent) et **P2 rasterizer multi-thread** (render_us 14 268 → 4 157 µs, ×3,4) faits et mesurés. ~30 FPS affichés, animations fluides (validé par l'utilisateur).
- Outils de debug opérationnels (voir §3).

**Corrigé cette session (5 bugs port, avec preuves) :**
1. **D1** — DMA vers symboles natifs du jeu (0x008xxxxx) = `return` silencieux (~200 sites : OAM, tilemaps, fondus) → `gba_ResolveCopyDest()` symétrique de `ResolveCopySrc`, branché sur les 2 DMA + MemCopy/MemClear.
2. **D2** — ordre de palette `.bss` non garanti (gObjPltt avant gBgPltt) → `gPltt[512]` contigu + alias `gBgPltt`/`gObjPltt` dans `platform/tools/m4a_params.ld`.
3. **Couleur** — expansion 5→8 bits `v<<3` → `(v<<3)|(v>>2)` (formule mGBA prouvée : delta mesuré = `v>>2` par canal, 91 % des pixels).
4. **Fondu (BLDALPHA)** — blend TMC en 5 bits fidèle GBATEK → blend mGBA **en 8 bits après expansion** (`(a*eva+b*evb)>>4`) ; preuve : panneau field-select port 120,80,40 vs oracle 127,86,41 = exactement la formule 8 bits.
5. **Rotation LCD** — blit en mode paysage → mode portrait 240×400 (`fb[X*w + col]`, col = w-1-Y, cf. examples camera).

**CORRIGÉ AVANT (sessions antérieures, toujours valables) :** m4a jump table + 16 ply stubs, gNumMusicPlayers/gMaxLines absolus (m4a_params.ld), SRAM natif (4 patches), relais setjmp/longjmp → Port_FrameHook inline, FPS 24→60 (double gspWaitForVBlank → garde 1 seul blocage), damier dans les 2 buffers (clignotement), env Wayland pour Azahar.

## 2. NON RÉSOLU — ce que l'utilisateur voit (à traiter EN PREMIER)

Symptômes décrits sur la **board** (scène attract de jeu) : **bille en wireframe sans anim, lanceur manquant, HUD manquant, zone terrain décalée** + **écran du bas toujours noir**.

- Les dumps mémoire B3 sont **identiques** sur field-select : les symptômes board n'ont pas encore été comparés à l'oracle. Deux hypothèses :
  (a) les correctifs couleur/fondu/D1/D2 les ont corrigés en passant (field-select est maintenant identique, les mêmes mécanismes servent aux sprites) — **à vérifier d'abord par une capture board** ;
  (b) une divergence spécifique board (OBJ Y 8 bits vs coordonnées monde ? mosaïque OBJ ? culling OAM par bande ?) → la comparer avec B3 une fois la scène atteinte.
- **Le replay n'atteint pas la board** : avec `--schedule "300-301:A,700-701:START,900-901:A,1300-1301:A"` le jeu reste sur field-select (le 2e A n'entre pas dans le jeu — retrouver le timing exact : prob. START dans le champ select ou confirmation). **Aide possible :** laisser l'utilisateur jouer devant Azahar pendant un dump GDB (pas besoin de replay précis).
- **Écran du bas** = Phase C (Citro2D : cibles `C3D_RenderTargetCreate(240,400)/(240,320)`, TEV ABGR 3 étages, transferts 512×256, texels de garde, double buffering). **Note utilisateur :** écran titre → logo sur le HAUT, press-start/menu sur le BAS. HUD 3 modes = A7 (D8, défaut bas).
- Différés connus : D3 cadence VCountIntr (panneau shop/cutscene), D5 DmaCopy16 src=0 (intro.c:304), D6/D7 DMA bruts dormants (gbplayer/link), Q4 échelle par défaut.

## 3. OUTILS (tout est opérationnel — relis cette section avant de réinventer)

**Azahar / captures**
- `./platform/tools/run_azahar.sh [rom.3dsx] [port]` — lance Azahar **natif Wayland** (env `XDG_RUNTIME_DIR=/run/user/$UID`, `WAYLAND_DISPLAY=wayland-0` par défaut ; `AZAHAR_QT_PLATFORM=xcb` en secours). GDB stub sur 34567.
- `./platform/tools/azahar_debug.sh {stop|run|shot [nom]|loop <intervalle s> <nb>]` — tue les sessions, relance le build, captures datées dans `/tmp/opencode/azahar_shots/`. **Ne jamais `pkill -f "azahar"`** (auto-kill du shell) : motifs `[a]zahar…`.
- `platform/tools/screenshot.sh` — capture écran via **xdg-desktop-portal** (Python, PyGObject). Piège payé : le signal Response porte l'interface **`org.freedesktop.portal.Request`** (member `Response`), PAS `...Request.Response` — sinon timeout silencieux. Pas de dialogue d'autorisation à valider sur cette session GNOME.

**Oracle gbarecomp (Phase B)**
- Build : `Refs/gbarecomp/build/oracle/gbarecomp_oracle` (recette dans `docs/PIEGES.md` §3 ; libmgba 0.10.5 statique, `-DCMAKE_POLICY_VERSION_MINIMUM=3.5`, `-DGBARECOMP_BUILD_ORACLE=ON`, `-DCMAKE_CXX_STANDARD_LIBRARIES=-lz`).
- Lancement : `--bios "$HOME/.config/retroarch/system/gba_bios.bin" --rom "Pokemon Pinball - Ruby & Sapphire (USA).gba" --port 19843` (BIOS réel, SHA-1 conforme ; `--bios ""` = HLE si besoin).
- **Protocole TCP JSON — pièges :** (1) le serveur **n'écho PAS l'id** → ne pas filtrer la réponse par id (mon client s'est planté 3× là-dessus) ; (2) `emu_step_frames` marche avec `count` (gros count OK, ~instantané) ; (3) une seule connexion à la fois ; (4) commandes : `emu_vblank_count`, `emu_step_frames{count}`, `emu_screenshot` (hex RGB), `emu_set_keys{value}` (bitmask A=1,B=2,SEL=4,START=8,dirs=16..128,R=256,L=512), `read_emu_{vram,pal,oam,iwram,ewram,io,rom}{addr,len}`, `emu_reset`.
- **Alignement B3 : `--offset 370` (mesuré via systemFrameCount), PAS l'auto +341** (ancre bytes ambiguë sur écrans de boot statiques). Les « divergences » des anciens runs étaient du bruit d'ancrage.

**B3 — preuve d'état** : `python3 platform/tests/b3_compare.py --ticks 2100,3000,3500 --offset 370 --schedule "300-301:A,700-701:START,..."` — relance Azahar + oracle, dump mémoire des deux côtés, dump automatique `sFrame` (pixels ABGR du PPU) maintenant inclus. Diff pixel : `emu_screenshot` oracle vs `port_tXXXXX_sframe.raw` (240×160×4, octets R,G,B little-endian).

**GDB (Azahar stub)** — `target remote :34567` ; adresses par `nm build/pinball_port.elf` ; **ne jamais convertir une adresse hex en `$((...))` bash sans `16#`** (octal piège). Repères utiles : `gPortTickCounter` (ticks de frame), `gPortFrameCounter` (présentations), `gMain+2` mainState / `+3` subState / `+4C` systemFrameCount (offsets `include/main.h`), `sFrame` (pixels PPU), `gPortPerf{Frame,Render,Blit}Us` (profil µs). Scripts dans `/tmp/opencode/b3/`.

## 4. SÉQUENCE PROCHAINE SESSION

1. **Board : diagnostic des symptômes** — soit l'utilisateur joue devant Azahar et on dump `sFrame`+mémoire, soit caler le replay (trouver le START de field-select). Puis B3 + diff pixel sur la board → identifier bille/lanceur/HUD. Fix probable zone PPU (wrap OBJ, mosaïque, culling) ou complément D1-D3.
2. **Écran du bas (Phase C)** — Citro2D deux cibles, remplace le blit provisoire (23,5 ms du budget !) : gains attendus FPS + écran bas + note logo-haut/press-start-bas.
3. **P4/P5** : glitches restants (via B3), puis répartition 2 écrans = A3/A4/A7 du plan (bandes 232/216, atlas A5, OAM par bande A6, HUD A7).
4. Phase B reste : 83/83 frames (fade d'intro), scène board à ~tick 3500+, golden PNG.

## 5. FAITS DE CETTE SESSION (pour ne pas les redécouvrir)

- Fades intro = 32× MainLoopIter, **aucune attente matérielle** — les 34 VBlankWaits d'un fade mesurent ~530 ms = correct ; le pacer est sain.
- TMC : `mode1.c` a déjà un multi-thread 8-lignes (`#ifdef TMC_3DS`, workers 24 KiB, cores via APT quota) — branches activées par `-DTMC_3DS` dans les 2 blocs de `build.sh` (+ includes libctru au bloc PPU : `mode1.c` inclut `<3ds.h>`).
- PPU lié dans l'ELF par le root `Platform_Init` → `virtuappu_reset()` + `bind_gba_memory({gIoMem,gVram,gBgPltt,gObjPltt,gOamMem})` (gc-sections).
- GBA : DISPSTAT bit0=flag VBlank, bit3=INTERRUPT ENABLE (0x8) — les tests jeu portent sur des bits de config (raw), pas des flags live.
- Oracle : `emu_step_frames` + `read_emu_ewram{addr:0x0200B0C0,len:80}` → gMain (mainState/subState/systemFrameCount) — gMain oracle calculé depuis `sym_ewram.ld` (cumul des `. +=` depuis 0x02000000).
