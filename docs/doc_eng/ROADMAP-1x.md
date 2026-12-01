# 1.x roadmap — testing, input and presentation

*Opened 2026-12-01 at v1.0.0. The 1.0 release is complete; everything below is
forward-looking. Sizes are rough estimates in dev sessions, not delivery
promises. French original: [`../ROADMAP-1x.md`](../ROADMAP-1x.md).*

Historical context: `arch/11-roadmap-beta.md` (beta lanes D→R7, complete through
1.0). Live bug notes: `TODO.md`.

## 1. Testing / QA

**What.** A repeatable device matrix — O3DS and N3DS, both screens, Ruby and
Sapphire, `BASE=eu` and `BASE=us`, plus the mod lane. Save round-trip and
corruption cases (missing, wrong-format or interrupted `.sav`). Long-session
stability and performance regression checks (`gPortGpuDrops`, the existing perf
probes, the LOTUS harness).

**Why.** The runtime is stable enough to lock in with evidence; device and save
edge cases are where a fan port breaks after release.

**Size.** ~2–4 sessions. **Depends on:** nothing — start here.

## 2. Better gyro

**What.** Refine tilt/nudge mapping, calibration, and a sensitivity/toggle
option; handle 3DS HID gyro specifics (N3DS-only sensor, orientation, drift)
while keeping the vanilla `SELECT + direction` fallback equivalent.

**Why.** Gyro exists in the options but is still coarse; nudge feel and
calibration decide whether it is usable on real hardware.

**Size.** ~1–2 sessions. **Depends on:** item 1 for on-device feedback.

## 3. Proper stretched screen mode

**What.** Polish the current `view` baseline into a genuine stretched mode,
kept distinct from pixel-perfect. No blur or fractional-seam regressions;
validate on O3DS/N3DS LCDs, not only in emulation.

**Why.** The current modes are usable but the stretched path still inherits
scaling artifacts; players expect a clean full-screen option.

**Size.** ~1–2 sessions. **Depends on:** item 1; render/presentation layers
(`arch/04-rendu-presentation.md`).

## 4. 3D screen on the top display — exploratory

**What.** Investigate stereoscopic top-screen output (parallax between two
rendered views) with a small throwaway prototype and a go/no-go note.

**Why.** Feasibility only — explicitly **not** committed scope for 1.x.

**Size.** ~1 session study. **Depends on:** item 3 baseline. No delivery
promise.

## 5. DS / DSi build — feasibility only

**What.** Study hardware limits (memory, CPU, slots), dual-screen differences
and what the port layer would need; deliver a written verdict, not a build.

**Why.** Frequently asked, but out of scope for this 3DS-first port; a written
answer avoids repeated open-ended work.

**Size.** ~½–1 session. **Depends on:** nothing. Not scheduled.
