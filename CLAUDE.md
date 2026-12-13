# eddy

Curl-noise ink for Resolume Arena/Avenue, as FFGL plugins: up to 4M massless
tracers (1M by default) carried by v = curl ψ, where ψ is a sum of 3-D
gradient-noise octaves with analytic derivatives, evolving in time. Incompressible,
so ink stretches into filaments and rolls into spirals but never gathers or
thins. GPU state in ping-pong RGBA32F (position uv + origin uv), additive splats
into an RGBA32F accumulation, composited on paper (subtractive), black or a
gradient. Two registrations from one core:

| display name | id | type | bundle |
| --- | --- | --- | --- |
| `SW Eddy` | `EY01` | source | `Eddy.bundle`, `com.stoatworks.ffgl.eddy` |
| `SW Eddy Over` | `EY02` | effect | `Eddy Over.bundle`, `com.stoatworks.ffgl.eddy-over` |

The Over adds the clip's blurred luma to ψ (Clip Flow), so ink circles the clip's
contours; its luma change a second pushes too (Motion Push). Each tracer takes the
clip's colour where it lands (`texelFetch`); Composite Over / Reveal / Ink Only.
C++17 + GLSL 4.10, CMake MODULE → universal `.bundle` (macOS) + Windows `.dll`.
MIT. **Never loaded in Resolume** (README, Status). Local repo only: no remote.

Read `AGENTS.md` before touching `source/Model.*`, the field or step shaders, the
splat gain, the sub-step rule, or any check's bound.

## Commands (CMake)
- Configure: `cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 -DEDDY_BUILD_TOOLS=ON`
  (fast dev build; the shipped bundle is universal: `tools/verify.sh` builds that)
- Build: `cmake --build build`. `cmake --install build` copies both bundles into
  Resolume's Extra Effects -- don't run it from an agent session.
- Render offline: `./build/eytest --warm 30 --out /tmp/frame.png --set "Seed=Centre" --set "Palette=Sumi"`
  (`--warm T` runs T model seconds from the seed first)
- The Over: `./build/eytest --over [--clip some.png] --warm 20 --out /tmp/over.png`
- List parameters: `./build/eytest --list [--over]`
- State dump: `--dump state.bin` (float u, v, origin u, origin v a tracer) instead of a PNG
- Video frames (the fleet's format): `./build/eytest [--over] --pipe [--script cues] < clip.rgba > out.rgba`,
  or `--film N`; raw RGBA, top row first, 60 fps, a transport at `--bpm` (120).
- The looks in `docs/looks/`: `tools/looks.sh` (about a minute)
- The harness is `tools/eytest/main.cpp` plus `tools/eytest/parts/*.inc`, all
  tracked: a clean clone builds it.

## Verify
- Everything: `tools/verify.sh` (fresh universal Release build in `build-verify/`,
  oxbow probe and selftest, every check at 640x360 and 320x180, the software
  renderer, --set refusals, the pipe, the sweep, negatives, mutants, bench).
  `OXBOW=/path/to/oxbow` for the host probe.
- Model: `--offline --div --liouville --rk4 --walls --spectrum --fps`
- Picture and host: `--count --trail --gust --state`
- The Over: `--mix0 --contour --flux --paint --motion`
- `--negative` (18 wrong models, all must fail), `--bench` (720p/1080p/4K)
- `python3 tools/sweep.py` (both plugins; `--no-context` to check the table)
- `tools/mutate.sh` (25 one-character mutants), `tools/glslc.sh` (17 shaders)
- `EYTEST_RENDERER=software ./build/eytest --trail` runs on Apple's software renderer.

## Notes
- Defaults are assigned before any `SetParamInfo` (the SDK pushes declared
  defaults into every instance).
- Physics is in frame heights (x = u·aspect, y = v); every rate is per second of
  wall time through `model::PlanSteps` (fixed step 1/120 s, at most 16 a frame,
  the rest dropped). The noise's own time is its own clock (Evolve).
- The field is computed in GLSL and mirrored in `source/Model.h` in double; the
  harness holds the GPU to the double model.
- The clip under a tracer is `texelFetch`ed at the landed pixel, never filtered.
- Point Size is in pixels of a 1080-line frame, scaled to the raster.
- GitHub Actions: `ci.yml` and `release.yml` were copied from the template. The
  repo has no remote; if it is ever pushed as a private repo, delete them first.
- `source/StoatworksAbout.h` and `ATTRIBUTIONS.md` are hand copies until eddy is
  registered with stoatworks-backend, whose sync scripts then own them.

## Not done yet
- Never in Resolume, never on Windows, never on a live camera.
- 3-D fields, audio drive, keyed-mask obstacles, dye-field rendering, the
  browser demo (spec: not in 0.1.0).

## Diagnostics
- `~/Library/Logs/eddy/eddy.log` (or `EDDY_LOG_DIR`): GL vendor,
  shader compile failures, the host clock's unit once voted.
