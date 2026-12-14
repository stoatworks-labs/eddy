# eddy

> **AI-assisted project.** This codebase was created with [Claude](https://claude.com/claude-code)
> (Anthropic), directed and reviewed by a human author. It has been run **once in
> Resolume Arena 7.29.0 on macOS**, never in Avenue. On Windows, in Arena 7.27.1 on
> software rendering (the fleet's gate, on the release's own x64 DLLs), both plugins load,
> register and render, every control as declared (see [Status](#status)). Everything below is measured by an offline harness, `eytest`,
> that drives the real plugin class through the same `ProcessOpenGL` a host calls, in a
> headless GL context on a synthetic clock, at 640x360 and 320x180 on this Mac's GPU and
> on Apple's software renderer, and by a host-shaped loader (oxbow) that reads both
> registrations back the way a host does and renders through them. `eytest --div`
> holds the GPU's velocity to a double-precision model and its divergence to zero within
> a derived stencil bound; `--liouville` requires a flat wash of ink to stay flat;
> `--rk4` holds 4096 GPU tracers to a double RK4 until chaos separates them;
> `--walls` requires no tracer to leave; `--spectrum` measures the field's power law;
> `--fps` requires the same flow at 60, 118 and 144 fps; `--contour` and `--flux`
> require the Over's ink to follow the clip's contours. `eytest --negative` re-runs the
> checks against deliberately wrong models and fails if any of them *passes*;
> `tools/mutate.sh` changes one character of the shipped code at a time and fails if no
> check notices. A control sweep fails if any parameter of either plugin does nothing.

Curl-noise ink for Resolume Arena/Avenue, as two FFGL plugins from one core:
**SW Eddy**, a source, and **SW Eddy Over**, an effect whose ink is painted by the
clip and flows around its shapes.

![Marbled ink on cream paper: indigo, vermilion and ochre drops drawn out into long filaments and rolled into spirals by the flow, held inside the frame](docs/looks/defaults.png)

<sub>SW Eddy at its defaults: seven Drops of the Marbler inks on paper, 1M tracers,
Walls, 30 model seconds after the Reset. Rendered by the plugin's offline harness
(`eytest`), not captured from Resolume.</sub>

<!-- downloads:start -->

## Download

**[v0.1.0](https://github.com/stoatworks-labs/eddy/releases/tag/v0.1.0)** — prebuilt for macOS and Windows. Pick your platform:

<details>
<summary><b>macOS</b> — Universal (Apple Silicon + Intel)</summary>

| Build | Download | Size |
| --- | --- | --- |
| Universal (Apple Silicon + Intel) · .dmg disk image | [`eddy-0.1.0-macos-universal.dmg`](https://github.com/stoatworks-labs/eddy/releases/download/v0.1.0/eddy-0.1.0-macos-universal.dmg) | 482 KB |
| Universal (Apple Silicon + Intel) · .zip archive | [`eddy-macos-universal.zip`](https://github.com/stoatworks-labs/eddy/releases/latest/download/eddy-macos-universal.zip) | 424 KB |

</details>

<details>
<summary><b>Windows</b> — x64</summary>

| Build | Download | Size |
| --- | --- | --- |
| x64 · .exe installer | [`eddy-0.1.0-windows-x86_64-setup.exe`](https://github.com/stoatworks-labs/eddy/releases/download/v0.1.0/eddy-0.1.0-windows-x86_64-setup.exe) | 262 KB |
| x64 · .zip archive | [`eddy-windows-x86_64.zip`](https://github.com/stoatworks-labs/eddy/releases/latest/download/eddy-windows-x86_64.zip) | 253 KB |

</details>

All builds, checksums and release notes: [github.com/stoatworks-labs/eddy/releases](https://github.com/stoatworks-labs/eddy/releases).

macOS builds are signed and notarised and open normally. The Windows builds are unsigned, so SmartScreen warns once.

<!-- downloads:end -->

## Video

[![Eddy: marbled ink in a turbulent flow, for Resolume](docs/video-thumb.png)](https://www.youtube.com/watch?v=tBA3T-1xK2c)

## The one idea

**Ink is a cloud of massless tracers carried by a velocity field that is the curl of a
smooth, evolving potential** (Bridson, Hourihan and Nordenstam, *Curl-Noise for
Procedural Fluid Flow*, SIGGRAPH 2007). A curl has no divergence, so the flow is
incompressible: ink is stretched into filaments and rolled into spirals, but it never
bunches up or thins out, and a flat wash of ink stays a flat wash while its colours
rearrange. Nothing is drawn but the tracers.

- **The field.** A stream function ψ, a sum of up to five octaves of gradient noise in
  space and time, and v = (∂ψ/∂y, −∂ψ/∂x), from the noise's **analytic** derivatives:
  divergence-free exactly, not up to a finite difference.
- **Speed is the flow's RMS in frame heights a second** (0.06 by default: an eddy's
  worth of travel in a few seconds), never a frame. Scale is the largest eddy, as a
  fraction of the frame height (0.5). Turbulence adds smaller eddies and moves the
  velocity spectrum from k^−3 (smooth, large swirls) to k^−5/3 (Kolmogorov's): at the
  default 0.35, 2.4 octaves and k^−2.53. Evolve is how fast the pattern of eddies
  itself changes (0.05 a second; the small eddies change faster).
- **Walls or Wrap.** Walls multiplies ψ by Bridson's ramp of the distance to the frame's
  edge, zero on it, so every wall is a streamline: no ink ever leaves. Wrap makes the
  noise periodic over the frame, so ink leaving one edge enters the opposite one.
- **Count stays the count.** No tracer is ever respawned: the flow is closed (Walls) or
  periodic (Wrap), and incompressible, so ink never piles up or leaves holes.
- **Gust** swells the flow (up to 3x its RMS) and tips its energy toward the small
  eddies, then decays with Gust Decay seconds; Gust Sync fires one on every 1/4 to 4
  bars of the host's tempo.
- **The render is ink.** Each tracer is a soft splat into a float accumulation, its gain
  divided by Count, so density 1 is the ink as it was laid, at any Count, Point Size or
  raster. On Paper each ink absorbs (Beer-Lambert: colours mix subtractively, as
  inks do); on Black or the Gradient it covers as 1 − exp(−Exposure·density).

### Eddy, marbling and lorenz

- **marbling** moves ink with a marbler's tools: drops and combs, each an exact,
  deterministic map of the bath, applied when you trigger it. Nothing moves between
  strokes. **Eddy has no tools**: the ink is carried continuously by a turbulent,
  evolving flow, and what it does is the flow's, not a pattern's.
- **lorenz** runs points through one chaotic ODE and draws the attractor's invariant
  measure: wherever the points start, they end on the same shape. **Eddy's tracers stay
  where the ink was put** and follow a *spatial* velocity field: the picture is the ink's
  own history of stretching and folding, so the Seed matters for ever.

![The harness's synthetic portrait under ember-coloured filaments of ink swirling over it](docs/looks/over-portrait-over.png)

<sub>SW Eddy Over, Composite Over, Colour By Origin (Ember) on the harness's synthetic
portrait (made in code: no photograph is involved), 20 model seconds in.</sub>

### The Over

**The clip is part of the stream function, so the ink flows around the picture.** A
stream function's flow runs along its contours, so adding the clip's luma to ψ makes the
ink circulate along the clip's lines of equal brightness: round bright shapes, along a
face's edges. Any ψ gives a divergence-free flow, so the ink stays exactly incompressible.

- **Clip Flow** (0.4 by default) is how much of ψ is the clip's luma, blurred at
  **Clip Scale** (0.03 of the frame height) so its gradient is smooth. The flow is the
  exact curl of the blurred luma's bilinear interpolant, so the flux through any line
  equals ψ's change along it (`--flux`, to 4e-9).
- **Motion Push** (0.25): the clip's change in luma *a second* also enters ψ, smoothed
  over **Motion Lag** seconds (0.3), so movement stirs the ink. A still clip adds exactly
  nothing.
- **Colour By Clip** (the Over's default): each tracer takes the clip's colour at the
  pixel it lands on this frame, read with `texelFetch` (exact, never filtered).
- **Composite:** *Over* (the ink over the clip, with Mix), *Reveal* (the clip only where
  the ink is), *Ink Only* (the ink on its Background, painted by the clip: the default).
- **Mix 0 is the clip, bit for bit**, in every Composite. Arena adds its own Opacity.

## Looks

Rendered by `tools/looks.sh`, which holds these lines. Each is the defaults plus the
settings named, some model seconds after the Reset, at 1280x720.

| | |
| --- | --- |
| ![Drops of ink drawn into filaments on paper](docs/looks/seed-drops.png) | ![Grey and black ink in thin lines and spirals on paper](docs/looks/seed-centre.png) |
| **Seed Drops** (the default), 60 s | **Seed Centre**, Sumi, 40 s |
| ![A frame-filling marbled pattern of indigo, vermilion and ochre](docs/looks/seed-wash.png) | ![Horizontal bands folded into a dense marbled pattern](docs/looks/seed-bands.png) |
| **Seed Wash**: the whole frame in ink | **Seed Bands**: 12 stripes of the palette |
| ![Green bands folded inside the frame's walls](docs/looks/boundary-walls.png) | ![Green bands folded across the frame's edges](docs/looks/boundary-wrap.png) |
| **Walls**, Bands, Verdigris | **Wrap**, the same: the seams are invisible |
| ![Smooth broad filaments of ink](docs/looks/turbulence-0.png) | ![Ink broken into fine ragged wisps](docs/looks/turbulence-1.png) |
| **Turbulence 0**: one octave, k^−3 | **Turbulence 1**: five octaves, k^−5/3 |
| ![Ember filaments on black](docs/looks/colour-origin.png) | ![Filaments in blues and white on black](docs/looks/colour-speed.png) |
| **Colour By Origin**, Ember, Black | **Colour By Speed**, Ice: white where the flow is fast |
| ![Filaments in pinks and purples on black](docs/looks/colour-vorticity.png) | ![A frame-filling marbled pattern, smoother](docs/looks/wash-4m.png) |
| **Colour By Vorticity**, Rose: the two ends are the two spins | **Wash at 4M**: half the grain of 1M |
| ![Marbled ink on cream paper](docs/looks/ground-paper.png) | ![The same ink dim on black](docs/looks/ground-black.png) |
| **Paper** (the source's default Background) | **Black**, the same ink at Exposure 1 |
| ![Blue filaments on a dark blue gradient](docs/looks/ground-gradient.png) | ![A single plume of ember ink with soft trailing edges](docs/looks/trail.png) |
| **Gradient**, Ice | **Trail 0.25 s**, Centre, Speed 0.2, 4 s |

The Over, on the harness's portrait and on a frame of Resolume's own
`Shop74/NoHopeJustFear_44.mov` (4 s in, exported with ffmpeg to
`docs/clips/NoHopeJustFear_44-4s.png`). Clip Flow is on (0.4) in every one.

| | |
| --- | --- |
| ![The bare portrait](docs/looks/over-portrait-input.png) | ![Grey and skin-coloured filaments on black](docs/looks/over-portrait.png) |
| The portrait (Mix 0) | **SW Eddy Over at its defaults**: Ink Only, Colour By Clip |
| ![A wall of horned skulls, the bare clip](docs/looks/over-skulls-input.png) | ![Filaments of skull-coloured ink swirling on black](docs/looks/over-skulls.png) |
| NoHopeJustFear (Mix 0) | **At its defaults** on the skulls |
| ![Blue and white bands stirred into blobs along the clip's shapes](docs/looks/over-skulls-flow.png) | ![The skulls seen only through the filaments](docs/looks/over-skulls-reveal.png) |
| **Clip Flow 1, Speed 0**: the clip's contours alone stir Bands of Ice | **Reveal**: the clip only where the ink is |

**Why Wash and Bands are grainy at 1M.** A frame full of ink at 1080p is about half a
tracer a pixel, and a splat of the default 4 px covers about 20 of them, so the density
varies by about 20% from place to place: the paper shows through as a fine crackle.
Drops and Centre, where the ink is filaments, read as ink at the default. Count 4M
(16 ms a frame at 1080p: too slow for a 120 Hz show) or a larger Point Size smooths a wash (`wash-4m`).

## Controls

- **Flow:** Speed (0–0.4 frame heights a second, square-law; 0.06 at the default),
  Scale (0.2–1 frame heights, geometric; 0.5), Turbulence (0–1; 0.35), Evolve (0–0.5
  a second, square-law; 0.05), Boundary (*Wrap, Walls*; Walls), Gust (event), Gust Sync
  (*Off, 1/4 Bar, 1/2 Bar, 1 Bar, 2 Bars, 4 Bars*; Off), Gust Decay (0.1–5 s,
  geometric; 1 s).
- **Ink:** Count (*64k, 128k, 256k, 512k, 1M, 2M, 4M* tracers; 1M), Reset (event: the
  Seed again, the same every time), Seed (*Wash, Bands, Drops, Centre*; Drops). A new
  Count re-seeds at that Count.
- **Look:** Colour By (*Origin, Speed, Vorticity, Age*; the Over adds *Clip*, its
  default), Palette (*Marbler, Sumi, Ember, Ice, Verdigris, Rose*; Marbler), Hue
  (0–360°; 0), Exposure (0.05–20, geometric; 1 on the source, 2.5 on the Over), Trail
  (0–10 s, square-law; 0 clears every frame), Point Size (1–8 px of a 1080-line frame,
  scaled to the raster; 4), Glow (0) and Glow Radius (0.002–0.05 frame heights; 0.01),
  Background (*Black, Paper, Gradient*; Paper on the source, Black on the Over),
  Grain (0).
- **Clip** (the Over only): Composite (*Over, Reveal, Ink Only*; Ink Only), Mix (0 is
  the clip exactly; 1), Clip Flow (0–1; 0.4, where 1 adds the clip's luma to ψ at 0.01 fh²/s), Clip Scale (0.008–0.1 frame heights,
  geometric; 0.03), Motion Push (0–1; 0.25, where 1 is 0.004 fh² per unit of luma change a second), Motion Lag (0–2 s, square-law; 0.3 s).

Some controls act only in a context, by design: with Speed 0 nothing in the noise's
shape shows (Scale, Turbulence, Evolve, Boundary, the gusts, Trail); Glow Radius needs
Glow; Seed shows at the next Reset or Count; Gust Decay needs a gust; Clip Flow needs
a clip that is not flat; Motion Push and Motion Lag need a clip that moves (Motion Lag a Motion Push too);
Palette and Hue are overridden by Colour By Clip.

## Status

**v0.1.0, 2026-12-13, and honestly early.** Run in Resolume Arena 7.29.0 on macOS once
(below); never in Avenue. On Windows, the release's own x64 DLLs pass the fleet's Arena
gate in Arena 7.27.1 with software rendering (below); nothing was timed on Windows. A host-shaped loader (oxbow) reads both plugins' names, ids and types
from the universal bundles and renders through them. Everything below was measured on
macOS (Apple Silicon, Metal-backed OpenGL 4.1) at 640x360 and 320x180; the derivations
and every number are in [AGENTS.md](AGENTS.md).

### In Resolume Arena 7.27.1, on Windows (2026-12-14)

The v0.1.0 release's own x64 DLLs (`eddy-windows-x86_64.zip`, built by release.yml on
windows-2022 with MSVC), through the fleet's Arena gate (plugin-bench's arenaprobe, on a
Windows VM with Mesa llvmpipe software rendering, 320x240 grabs): 15 checks passed, none
failed, two skipped. Both plugins load and register as EY01 source and EY02 effect; all
26 and 32 controls (33 with Arena's Opacity) arrive with the declared name, order, type,
range and default; both render. 16 of the source's controls and 20 of the Over's move
the picture, most of them held still first (Speed 0, Evolve 0, Grain 0, and Clip Flow 0
on the Over) so the ink is bit-still; Gust Decay and Hue on the source, and Gust Sync,
Gust Decay and Hue on the Over, read inconclusive against it, not dead. Seed (it acts at
the next Reset) and the Over's motion controls (the gate's clip is a still) were
skipped. Arena's log stays clean and Arena survives the run. Nothing on a Windows GPU,
and nothing was timed.

### In Resolume Arena 7.29.0, on macOS (2026-12-13)

Driven over Arena's REST API, judged from its own output (monitor snapshots at 1920x1080):

- Both register (EY01 source, EY02 effect), with 25 and 31 parameters (26 and 32 in
  the release, which adds the User guide button) plus Arena's Opacity on the Over; every default matches the harness. Arena's log shows no error
  from either.
- The default picture after 10 s matches the harness's: mean level 208.48 against
  208.53, ink cover 19.4% against 19.2%.
- With Speed, Evolve and Grain at 0 two frames are identical; two Resets are identical;
  two identical runs are identical.
- Speed keeps time at Arena's ~120 fps: from a Reset with Evolve 0, half speed for 4 s
  lands within 0.6 levels of full speed for 2 s, and double speed for 1 s within 1.1,
  while 30% more or less time moves it by 18.
- Gust Sync follows Arena's tempo (a quarter-bar gust lands differently at 60 and 120
  BPM). Every control changes Arena's output in its own context (the flow controls on
  moving ink, Glow Radius with Glow, Trail while the ink moves; Trail 0 stops dead).
- The Over on Resolume's `NoHopeJustFear_44.mov`: Mix 0 equals the same frame with the
  effect bypassed in all 2,073,600 pixels; a paused clip with Clip Flow 0 moves nothing;
  Clip Flow alone moves the ink along the clip; Motion Push gives 0, 0.87 and 2.24 at
  0, 0.25 and 1 on the playing clip; Motion Lag keeps it drifting after a pause. Colour
  By Clip on a card white in its top-left quarter lights ink there and nowhere else,
  but for a 2-pixel spill of the soft dots along the quarter's edges.
- **Fixed after that run:** with Motion Push on, turning Clip Scale stirred the ink on a
  still clip (the re-blurred clip was taken for movement). A Clip Scale change now adds
  no motion that frame; `--motion` checks it, and a negative puts the bug back.

The offline harness:

| Check | Measured |
| --- | --- |
| `--div` | GPU velocity within 2.5e-7 fh/s of double at the defaults (bound 2.3e-6); divergence 3.7e-5 /s (bound 2.3e-3); a gradient field fails |
| `--liouville` | a Wash after 20 s: χ² 102.6 (Walls), 135.5 (Wrap), 5.4 (the Over's clip alone), 107.4 (clip and noise), bound 244.5 (df 143) |
| `--rk4` | 4096 tracers: GPU median 1.1e-6 fh from double RK4 at 8 s at the defaults; horizon 8 s; finite-time Lyapunov exponent 0.12 /s (0.51 fast, Wrap) |
| `--walls` | 256k tracers, the most violent field, 30 s: 0 leave; wall normal velocity 0 exactly; Wrap's crossings balance (net −21 of 195563) |
| `--spectrum` | RMS 0.0992 / 0.0989 / 0.0991 fh/s against Speed 0.1; E(k) slope −1.73 against −5/3, −2.40 against −7/3 |
| `--fps` | 10 s at 60, 118, 144 fps: 10.0000 model s, tracers within 1.5e-6 fh |
| `--count` | density 1.000 inside the ink at 64k, 1M and 4M; noise as 1/√N within 1.7% |
| `--trail` | exp(−t/τ) a second at 60 and 144 fps, to 1.4e-6 |
| `--gust` | the swell's RMS on its exponential at 60 and 144 fps; synced gusts on the bar |
| `--state` | the host's GL state comes back as it went in, both plugins |
| `--mix0` | Mix 0 is the clip in every pixel, every Composite and Background |
| `--contour` | 65536 tracers on the clip's flow alone keep their ψ within 2.5e-6 (bound 2.5e-5) |
| `--flux` | flux through 400 segments equals ψ's change to 4.2e-9 (bound 3.1e-7) |
| `--paint` | 178617 lit pixels on the quadrant card, 0 not the card's colour |
| `--motion` | a still clip pushes exactly 0, also while Clip Scale turns; the same push at 60, 118, 144 fps; the lag exp(−t/τ) |
| `--negative` | 19 wrong models, all caught |
| `tools/mutate.sh` | 25 one-character mutants, all caught |
| `tools/sweep.py` | 19 + 25 parameters, all live |
| `--bench` | 1M at 1080p: 3.4 ms a frame (4.1 ms at Turbulence 1, 3.6 ms the Over, 4.8 ms at 4K); 4M: 16.3 ms |

### Not in 0.1.0

- 3-D fields with a camera, audio drive, obstacles from a keyed mask, dye-field
  (Eulerian) rendering, the browser demo.

## Build

C++17 + GLSL 4.10, CMake, FFGL 2.1 (SDK vendored as a submodule). macOS builds are
universal (arm64 + x86_64); Windows needs GLEW via vcpkg.

    git clone --recursive <this repo>
    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build
    cmake --install build          # both bundles into Resolume's Extra Effects

## Building and testing

    cmake -B build -DCMAKE_BUILD_TYPE=Release -DEDDY_BUILD_TOOLS=ON && cmake --build build
    ./build/eytest --out /tmp/frame.png             the source, at its defaults
    ./build/eytest --warm 30 --out /tmp/a.png       ... 30 model seconds in
    ./build/eytest --over --out /tmp/over.png       the Over, on the harness's portrait
    ./build/eytest --over --clip f.png --out o.png  ... on a PNG of your own
    ./build/eytest --list [--over]                  every control, kind and default
    ./build/eytest --offline                        names, mappings, the noise's moments, sub-steps, the step plan (no GL)
    ./build/eytest --div --liouville --rk4 --walls --spectrum --fps
    ./build/eytest --count --trail --gust --state
    ./build/eytest --mix0 --contour --flux --paint --motion   the Over
    ./build/eytest --negative                       the checks, against wrong models
    ./build/eytest --bench                          ms a frame, 720p to 4K
    python3 tools/sweep.py                          no control of either plugin is dead
    tools/mutate.sh                                 one-character mutants, each must be caught
    tools/verify.sh                                 all of it, from a fresh universal build

<!-- attributions:start -->
This project is built on other people's work — see [ATTRIBUTIONS.md](ATTRIBUTIONS.md).
<!-- attributions:end -->

## Licence

MIT.

Curl noise is Bridson, Hourihan and Nordenstam's (SIGGRAPH 2007); the gradient noise
is Perlin's improved noise (2002); the hash is O'Neill's PCG. Nothing is copied from
anyone's source.
