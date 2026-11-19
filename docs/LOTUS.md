# LOTUS — harnais de debug par agents IA (MCP) sur ce dépôt

> **Statut : intégré le 2026-11-19.** Version de référence = `docs/doc_eng/LOTUS.md`
> (anglais, source de vérité) ; ce miroir est un résumé. Les affirmations
> vérifiées sont marquées *(vérifié)*, le reste est une proposition.
> Support officiel amont : **Windows 11 x64 uniquement** — sous Linux ça tourne
> mais rien n'est garanti (piège mémoire #46).

## 1. Ce que c'est

`platform/tools/LOTUS-v0.0.7-linux-x86_64.AppImage` (48 Mo, non tracké,
gitignoré) = un fork d'Azahar fait pour le dev par agents : `lotus-mcp`
(serveur MCP, 23 outils, JSON-RPC stdio), `ctr-cli`, et deux workers
(`lotus/runtimes/{azahar,citnlo}`) = **des builds Azahar upstream à pins figés**
(CITnLO `c3422b0a…`), **pas** notre `azahar.appimage` — un constat LOTUS se
recoupe chez nous avant d'être cru.

Extraction unique (pas de FUSE) :

```sh
cd platform/tools && ./LOTUS-*.AppImage --appimage-extract && mv squashfs-root lotus
```

## 2. Point d'entrée — `platform/tools/lotus_mcp.sh`

Le wrapper régénère `platform/tools/lotus-data/host.json` à chaque démarrage :
worker CITnLO, assets `pinball` (`build/3ds/pinball.3dsx`) et `elf`
(`build/pinball_port.elf`), `storage_root` = `lotus-data/sessions` (cartes,
logs, captures — gitignoré), `allow_control: true`.

OpenCode est câblé dans `~/.config/opencode/opencode.json` (section `mcp`) →
les 23 outils `tools.lotus.*` sont natifs dans chaque session *(vérifié de bout
en bout : load → 600 frames → perf → load_symbols → 2 captures → stop)*.

## 3. Split des backends *(vérifié live les deux, 2026-11-19)*

AZAHAR (défaut LOTUS) : registres, mémoire, perf, captures — mais refuse
logs/events/backtrace/gpu_draws/state_hash (`requires CITnLO experimental
backend`). **CITnLO (notre config) donne tout** : logs/events structurés
file:line, backtrace à frame pointers, `state_hash`, `lotus_gdb`.

## 4. La card `pinball`

Une session **primaire** monte une card persistante. `platform/tools/lotus-data/
sessions/cards/pinball/sdmc/3ds/` contient `pinball.cfg`, `pinball_debug.cfg`
(warps lane D) et `pinball.sav` (EU, `POKEPINA` @0x26C) copiés de notre Azahar —
sans eux les clés cfg sont **silencieusement ignorées** (piège mémoire #2).

## 5. Workflows vérifiés

- **Run** : `lotus_create_session({kind:"primary",card:"pinball"})` →
  `lotus_load({asset:"pinball"})` → `lotus_run_until({frames:600})` (pause
  exacte au frame demandé).
- **Sondes** : `lotus_debug {perf|logs|events|threads|backtrace|state_hash}`.
- **Symboles** : `load_symbols {asset:"elf"}` (8764 symboles + sha256 de l'ELF)
  → `symbolize {addresses}`. `build.sh` compile maintenant avec **`-g1`** (ajouté
  2026-11-19) : file:line réel sur notre code (vérifié
  `0x18e158` → `gpu_render_3ds.c:543`) — rebuild d'un vieil ELF avant d'attendre
  ça.
- **Écrans** : `lotus_capture({session})` → deux ressources `lotus://artifact/…` ;
  `capture_scaled {scale:2}` → 800×480 + sha256. **Piège : les artefacts sont
  nommés `.bgra` mais les pixels sont RGBA** *(vérifié : RGBA = art correct, BGRA
  = Mudkip jaune)* — à caler sur une golden frame avant tout `frame_hash`.
  La validation visuelle reste celle de l'utilisateur (règle #16).
- **GDB** : `lotus_gdb {operation:"start"}` → `127.0.0.1:<port>` loopback →
  `arm-none-eabi-gdb` + `target remote` *(vérifié : frames nommées)*. Lease
  **exclusif** pendant l'attach (pas de `run_until`). `disassemble` exige
  `llvm-objdump` (absent ici) — utiliser `x/i` dans gdb ou installer llvm.

## 6. Périmètre décidé

**Adopté** : GDB (moitié lecture d'`azahar_debug.sh`), sondes CPU/état,
logs/events structurés, capture écran comme transport vers l'utilisateur,
`-g1`.

**Non adopté** : scénarios/matrix/fork/rewind/movie (pas de CI, validation
visuelle humaine) ; `gpu_draws` en réserve (à armer via `gpu_configure` AVANT
de jouer, sinon `draws:[]`).

**Inchangé** : `azahar_debug.sh` et `screenshot.sh` restent notre harnais sur
notre émulateur.
