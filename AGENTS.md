# AGENTS.md -- eddy

How the model works, why each number is what it is, and what was checked. Read
this before touching `source/Model.*`, the field or step shaders, the splat gain,
the sub-step rule or any check's bound. Everything here was built and measured on
2026-12-13 on an Apple Silicon Mac (Metal-backed OpenGL 4.1), at 640x360 and
320x180 unless it says otherwise. The spec is `~/Projects/resolume/specs/SPEC-eddy.md`.

## The model

### Units

- Positions are stored as frame uv (0..1 both ways). Physics runs in **frame
  heights**: x = u·A, y = v, A = W/H. A velocity (vx, vy) in fh/s moves uv by
  (vx/A, vy) a second (`uvRate`). Every rate is per second of wall time.
- The model steps at a fixed h = 1/120 s (`model::kStep`), owed from wall time by
  `model::PlanSteps` (a double accumulator; at most 16 steps a frame, the rest
  dropped, so a stall does not replay). Passes of up to 16 steps; the last step
  of a frame is always a pass of its own so the drawn position can blend between
  the last two states by the owed fraction (Blend). While a gust is live
  (g > 1e-3) steps run one a pass, so the gust's value is exact every step.
- The noise has its own clock, fieldTime, advanced by Evolve (1/s) a step. Octave
  k runs at 1.5^k times it, so small eddies change faster than large ones.

### The field

ψ is a sum of octaves of 3-D gradient noise N(x, y, z) (Perlin's improved noise:
quintic fade, the 12 edge gradients, a PCG hash chained over the lattice corner
`pcg(x + pcg(y + pcg((z & 255) + salt)))`), with **analytic** first derivatives and
Laplacian. v = (∂ψ/∂y, −∂ψ/∂x): divergence-free identically, not to a stencil.

- Octave k has lattice (nx·2^k, ny·2^k) over the frame, time rate 1.5^k, salt
  0x9e3779b9·(k+1) (independent octaves).
- **Scale** s (0.2..1 fh) is the base lattice cell: ny = 1/s cells a frame height.
  Wrap rounds to whole cells, at least 2 (a 1-cell period would give both corners
  of a cell the same gradient).
- **Turbulence** t (0..1): octave count 1 + 4t (the top one faded in by its
  fraction) and spectral exponent n = 3 − (4/3)t, so E(k) ∝ k^−n runs from k^−3
  (smooth, enstrophy-cascade-like) to k^−5/3 (Kolmogorov). Octave k's velocity
  RMS relative to octave 0 is c_k = 2^(k(1−n)/2): an octave holds the energy of
  a factor-2 band, ∫E dk over [2^k, 2^(k+1)] ∝ 2^(k(1−n)).
- **Speed** is the RMS velocity in fh/s, exactly: octave weight
  w_k = C·c_k / sqrt(S2·(sx² + sy²)), with S2 = E[N_x²] of a unit-lattice noise
  and C = Speed·(1 + 2g)/sqrt(Σc_k²). S2 = 0.496197, E[N²] = 0.072919 and
  E[(ΔN)²] = 23.585666 come from 8-point Gauss-Legendre per axis, exact for the
  degree-12 polynomial integrands; `--offline` holds them to a 400k-sample Monte
  Carlo within 4 SE.
- One periodic realisation has finitely many lattice gradients, so its RMS
  differs from the ensemble's by about 1%: the offline RMS check re-salts every
  sample (it measures the ensemble), and `--spectrum` averages 48 noise times.

### Boundaries

- **Wrap**: every octave's lattice is periodic with whole cells, so ψ, v and its
  derivatives match across opposite edges exactly; positions fold back into 0..1
  after every sub-step.
- **Walls**: Bridson's ramp. ψ_noise is multiplied by
  W = R(d_left)·R(d_right)·R(d_bottom)·R(d_top), R(s) = 15/8 s − 10/8 s³ + 3/8 s⁵
  of s = d / r clamped to 1 (r = clamp(0.3·Scale, 0.04, 0.15) fh). R(0) = 0, so
  ψ = 0 on every wall: each wall is a streamline, the normal velocity there is
  exactly 0 in float too, and no ink can leave. R'(1) = R''(1) = 0, so the field
  is C² where the ramp meets the interior.
- The ramp adds gradient: |∇v| near a wall grows by up to about 2.89·ψ_rms/r²
  + 2·1.875·rms/r (R'' peaks at 2.89/r², R' at 1.875/r). That goes into the
  sub-step rule below; without it the most violent Walls field was 23× its
  interior vorticity scale and the step was unstable.

### Sub-steps

RK4 is stable for h·|λ| < 2.78. The rule: gradScale = vortRms (the RMS of ∇²ψ,
analytic from the moments) plus the wall term above; substeps =
clamp(ceil(h·4·gradScale/1), 1, 8) (kPeak = 4: the largest |∇v| seen over the
field is under 3× its scale; kStepGradient = 1: one sub-step keeps h|∇v| under
1). `--offline` measures the largest |∇v| on a 160×90 grid of every extreme
setting and requires it under 4× its scale (worst 2.97) and h_sub·|∇v| under 1
(worst 0.61). Defaults: 1 sub-step. The most violent (Speed 0.4, Scale 0.2,
Turbulence 1, a full gust): 8.

### Gust

g(t) = exp(−(modelTime − gustStart)/τ), τ = Gust Decay (0.1..5 s, 1 s default).
A gust multiplies the RMS by (1 + 2g) and tilts the octaves toward the top,
c_k·(1 + g·k/4) (more small-scale chaos), with the RMS still normalised to
Speed·(1 + 2g). Triggered by the Gust event or by the host's bar crossing:
count = floor(bars/period + 1e-6), a gust when it goes up.

### The Over's clip term

ψ = W·(ψ_noise + Clip Flow·L_s + Motion Push·M), always under the ramp so the
walls stay walls.

- L is luma (BT.709) box-averaged into k×k px cells, k = max(1, H/180), then a
  separable Gaussian blur, σ = Clip Scale·lumaH cells (Clip Scale in fh).
- M = the luma's change a second, D = (L − L_prev)·InvDt (InvDt = 0 when
  dt = 0), smoothed by α = 1 − exp(−dt/lag). A still clip gives D = 0 exactly,
  so M decays to exactly 0 (bit-exact at Motion Lag 0).
- ψ_c is the **bilinear interpolant of the cell centres**, read with
  `texelFetch` (no filtering hardware: its 8-bit weights would break both the
  contour and the flux checks). Its derivative is piecewise linear, so v is
  exactly divergence-free in the continuum and the flux through any segment
  equals ψ's change along it -- `--flux` integrates it exactly by 4-point
  Gauss-Legendre on every piece between grid lines. The spec asked for central
  differences of the blurred texture; the bilinear interpolant's exact curl is
  the same velocity on a cell's interior without the stencil's error.
- Units: Clip Flow in fh²/s per unit luma (0..0.01; 0.004 default), Motion Push
  in fh² per unit luma/s (0..0.004; 0.001 default). Both are shown to the host
  as a 0..1 amount of their full scale (0.4 and 0.25 by default).

### The ink

- State: RGBA32F, (u, v, origin u, origin v) a tracer, ping-ponged. Count is
  64k..4M on a power-of-two grid; a new Count re-seeds at the new Count with the
  current Seed (the old tracers cannot be split or merged without breaking
  uniformity). Reset re-seeds with the same hash every time.
- No respawn: Walls is closed and Wrap is periodic, and incompressibility means
  ink never piles up or leaves holes, so Count stays the count.
- Seeds: Wash (stratified jitter over the frame), Bands (12 horizontal stripes),
  Drops (7 hand-placed drops with 2-3 rings each on 16:9), Centre (one drop of
  0.33 fh, 6 rings). Origin colours by the seed coordinate (`OriginT`).

### Render

- Splat: a (1 − r²)² kernel of radius R = 0.5 + 0.5·PointSize·H/1080 px, mass
  πR²/3. Gain = W·H·share / (N·mass)·weight, share = SeedShare (the seed's area
  over the frame's: Drops 0.1808 at 16:9, Wash and Bands 1). **Density 1 is
  the ink as laid**, whatever Count, Point Size or raster; `--count` holds it.
- Paper: each splat carries the absorbance −ln(max(c, 1/64)) of its colour;
  composite = paper·exp(−Exposure·A) (Beer-Lambert; colours mix subtractively).
- Black / Gradient: colour·cover, cover = 1 − exp(−Exposure·d).
- Trail τ: the accumulation decays by exp(−dt/τ) a frame and the frame's splats
  are weighted (1 − decay), so a still cloud's steady state is density 1 at any
  fps. Trail 0 clears each frame.
- Colour By Speed and Vorticity are normalised by the field's own RMS (rms,
  vortRms), so their palettes span the same range at any Speed or Scale.

## Decisions

- **Default Count 1M.** `--bench` at 1080p: 2.60 ms just after Reset, 3.41 ms 20
  model s on (4.10 ms at Turbulence 1, 3.61 ms for the Over); 4M is 16.3 ms there,
  twice the 8.3 ms of a 120 Hz frame. 2M would be about 7 ms: inside, but not
  well inside. Even 4K at 1M is 4.8 ms.
- **Point Size is scaled to the raster** (px at 1080 lines, 1..8, default 4).
  At a fixed pixel size the tracers a splat covers fall as the raster grows, so
  the same Count was grainier at 1080p than at 720p; now the picture is the same
  at every raster. The spec had 1..4 px. The checks that need one-pixel splats
  set Point Size to 1080/H.
- **Exposure defaults**: source 1.0 (paper: the inks show their own colours at
  density 1), Over 2.5 (black, ink lit by the clip). Description strings do not
  quote Exposure.
- **Scale range 0.2..1 fh** (was 0.1..1): below 0.2 the most violent field needs
  more than 8 sub-steps at h = 1/120.
- **Seed is applied at Reset** and at the first frame and at a new Count, never
  mid-flow (the spec's "applied at Reset").
- **Over defaults**: Colour By Clip, Composite Ink Only on black, so the first
  thing seen is the clip's picture carried by the ink.
- **Wash and Bands carry grain at 1M.** A frame full of ink has ~0.5 tracers a
  pixel at 1080p; the splat covers about 20 of them, so density varies by about
  20%. More Count or Point Size smooths it (`docs/looks/wash-4m.png`), at
  the cost above. Drops and
  Centre, where ink is filaments, read as ink at the default.

## Traps hit here

- **std::max of int and double** does not compile on clang; cast first.
- **The FFGL name field is char[16], not null-terminated**: "Source on GitHub"
  is exactly 16 and is legal; the names check is "at most 16".
- **A single periodic realisation is not the ensemble.** RMS checks that do not
  re-salt or average over times are ~1% off for a correct field.
- **The wall ramp's gradient dominates** the field's |∇v| near the walls; a
  sub-step rule built from the interior vorticity alone went unstable.
- **The spectrum's FFT bands above half the Nyquist** hold the top octave's
  aliased energy: a whole-field-over-predicted ratio of 0.035 at 64-128 cycles
  for a correct field. The check now compares the field's band energies to the
  sum of its octaves' (independent octaves add; ratio 0.99-1.01 in every band)
  and the log slope of E(k) to −n (−1.73 against −1.67; −2.40 against −2.33).
  A coarse octave's shape cannot predict a finer one's: its periodic lattice
  holds fewer modes.
- **The flux check must integrate exactly**: a segment crossing grid lines has
  a kinked integrand; Simpson over it gave 13× its bound for a correct field.
  Splitting at the grid lines makes Gauss-Legendre exact (worst 4.2e-9 against
  a float bound of 3.1e-7).
- **`--pipe` into `head -c 1`** must exit 1, not SIGPIPE's 141.
- **The software renderer is slow**: a frame of the field costs seconds.
  `--rk4` takes 179 s there (5 s on the GPU); trail, contour, paint and motion
  ran past 300 s as written. Paint (64k tracers, 6 frames) and motion (320x180
  at 60 and 144 fps) shrink in software, never their bounds; verify runs div,
  state, gust, mix0, flux, paint and motion there (about 8 minutes) and leaves
  the rest to the GPU.
- GLSL reserved words: none of patch, sample, input, output, filter, common,
  active, half, packed, far, near used as names; no noise1..noise4 (the noise
  is `gradNoise`); no M_PI.

## Verified (by the harness, on this Mac's GPU, both rasters 640x360 and 320x180)

- `--offline`: the moments (above); analytic d/dx, d/dy within their Richardson
  bounds of central differences at 2000 points (worst 4.2e-6); the Laplacian
  (worst 4.8e-3 against 2.0e-2); RMS = Speed in 6 settings within 4 SE; Walls
  normal velocity 0 at 16000 points; Wrap edges equal; the sub-step rule (above);
  the step plan (1200 steps in 10 s at 60, 118, 144 and 23.976 fps; a 0.2 s
  stall runs 16 and drops 8).
- `--div`: GPU velocity against double, worst 2.5e-7 fh/s at defaults (bound
  2.3e-6), 1.45e-5 at the most violent (bound 1.2e-4); divergence by the double
  stencil of GPU velocities, worst 3.7e-5 /s (bound 2.3e-3) to 1.4e-3 (bound 0.12).
  A gradient field fails it.
- `--liouville`: Wash, χ² over 16×9 cells (df 143, bound df + 6√(2df) = 244.5):
  at 20 s 102.6 (Walls), 135.5 (Wrap), 5.4 (Over, clip only), 107.4 (Over, clip
  and noise); 0 tracers outside.
- `--rk4`: 64×64 tracers against a float CPU mirror and a double RK4. Defaults
  Walls: GPU median 1.1e-6 fh, p99 1.7e-5 at 8 s, float's own the same; FTLE
  0.12 /s. Fast Wrap: median 1.6e-5, p99 6.0e-3 at 8 s, FTLE 0.51 /s. Horizon
  8 s (median float error under 1e-4) in both; bound 16× float's median and p99.
- `--walls`: the most violent Walls field, 256k tracers, 30 model s: 0 outside;
  the GPU's normal velocity at 1028 wall points exactly 0; Wrap, 10 s: 195563
  side-seam crossings, net −21 (bound 1769), 312694 top, net −34 (bound 2237).
- `--spectrum`: RMS 0.0992, 0.0989, 0.0991 fh/s against Speed 0.1 at
  Turbulence 0, 0.5, 1 (4 SE 5.4e-3 to 2.9e-3); octave energies on the law
  within 4 SE; band ratios 0.990-1.009; slopes above.
- `--fps`: 10 s at 60, 118, 144 fps: model time 10.0000 s, 0 dropped, tracers
  within 1.5e-6 fh of 60 fps'; Speed 0.03 for 2 s against 0.06 for 1 s: mean
  travel 0.05373 fh both, worst tracer 3.0e-6 apart (bound 1e-4).
- `--count`: interior density 1.000 at 64k, 1M, 4M (bound 0.022-0.034), frame
  mean = share 0.1808 (±2%), sd × √N constant within 1.7%.
- `--trail` (τ = 1 s): the Centre's ink, density 1 at the Reset, is 0.36121
  one second on at 60 fps (expect exp(−61/60): the Reset frame and 60 more) and
  0.36474 at 144 fps (exp(−145/144)), within 1.4e-6 relative (bound 1e-4).
- `--gust`: RMS at 0.25, 1, 2.5 s after a gust on its exponential within the
  step's quantisation, GPU to 1.2e-7 fh/s; Gust Sync 1 Bar at 120 BPM lands on
  frames 120, 240, 360 (60 fps) and 288, 576, 864 (144 fps).
- `--state`: viewport, program, framebuffer, VAO, clear and blend colours, blend,
  point size, texture units restored, no GL error, both plugins.
- `--mix0`: Mix 0 is the clip, every pixel, every Composite and Background.
- `--contour`: 65536 tracers on a radial card, Clip Flow only, 5 s: ψ drift worst
  2.5e-6 (bound 2.5e-5), 0 violators, the furthest moved 0.288 fh.
- `--flux`: 400 segments, 3600 cell edges crossed: worst |flux − Δψ| 4.2e-9
  fh²/s (bound 3.1e-7).
- `--paint`: on the four-quadrant card, 178617 lit pixels at 640x360, 0 not the
  card's colour.
- `--motion`: a still clip gives M = 0 exactly, also on the two frames after each
  Clip Scale change (a new blur is not the clip moving: those frames hold D = 0); a moving one 0.06667 luma/s
  (analytic 0.06667) at 60, 118 and 144 fps; Motion Lag 0.3 s leaves 18.89% at
  0.5 s (exp(−0.5/0.3)).
- `--negative`: 19 wrong models, each failing its check: gradient instead of
  curl (div, liouville, contour); coarse finite differences (div); Euler (rk4);
  a per-frame clock (fps, trail, gust); un-normalised gain (count); no ramp
  (walls); the clip's luma gradient as velocity (contour, flux, liouville);
  motion per frame, a per-frame motion clock and a Clip Scale change counted as
  motion (motion); filtered clip colour
  (paint); a mix0 and a sync expectation shifted (mix0, gust).
- `tools/mutate.sh`: 25 one-character mutants of the shaders, Eddy.cpp and
  Model.cpp, each caught by its check.
- `tools/sweep.py`: 19 source and 25 Over parameters, all live. Emptied
  (`--no-context`), the source's dead ones are exactly Scale, Turbulence,
  Evolve, Boundary, Gust Sync, Gust Decay, Trail (all need a Speed: the frozen
  context has Speed 0) and Glow Radius (needs Glow); the Over's are Turbulence,
  Evolve, Boundary, Gust Sync, Gust Decay, Glow Radius, Motion Push and Motion
  Lag (need a moving clip) and Palette and Hue (overridden by Colour By Clip).
  The Over's Scale and Trail stay live without context: the default Clip Flow
  moves the ink even at Speed 0, under a ramp whose width is Scale's.
- `--bench` (ms a frame, just after Reset / 20 s on; verify's universal build,
  Point Size 4 px at 1080 lines scaled to each raster):

  |                          | 720p          | 1080p         | 4K            |
  | ---                      | ---           | ---           | ---           |
  | source, 256k             | 0.68 / 0.68   | 0.76 / 0.92   | 1.29 / 1.50   |
  | source, 1M               | 2.41 / 2.58   | 2.60 / 3.41   | 3.57 / 4.76   |
  | source, 4M               | 10.80 / 12.73 | 11.88 / 16.28 | 15.28 / 20.59 |
  | source, 1M, Turbulence 1 | 3.21 / 3.41   | 3.47 / 4.10   | 4.41 / 5.53   |
  | source, 1M, Speed colour | 2.50 / 2.67   | 2.73 / 3.41   | 3.62 / 4.78   |
  | Over, 256k               | 0.81 / 0.83   | 0.97 / 1.13   | 2.02 / 2.20   |
  | Over, 1M                 | 2.59 / 3.15   | 3.10 / 3.61   | 4.33 / 5.52   |
  | Over, 4M                 | 10.99 / 13.42 | 13.88 / 17.37 | 16.89 / 21.93 |

## Assumed, not verified

- That Resolume calls the plugin as oxbow does: checked in Arena 7.29.0 on macOS once
  (2026-12-13, see the README's Status), and in Arena 7.27.1 on Windows with software
  rendering through the fleet's gate (2026-12-14, the release's own DLLs: 15 passed, 0
  failed, 2 skipped); Avenue, a Windows GPU and other Arena versions are still assumed.
- **Windows** compiles in release.yml (windows-2022, MSVC, GLEW from vcpkg; first time
  clean, no warnings, 2026-12-13); the CMake's WIN32 branch is lorenz's. The shipped DLLs
  passed plugin-bench's Arena gate (`arena/gate.sh eddy v0.1.0`, expect file
  `arena/expect/eddy.json`) on win-lab, 2026-12-14.
- Sync from a real host's SetBeatInfo: only the harness's synthetic transport.

## Would this hold on another rasteriser, at another raster?

- Every check runs at 640x360 and 320x180 on the GPU; div, state, gust, mix0,
  flux, paint (shrunk) and motion (shrunk) also pass on Apple's software
  renderer: div 5 s, state 14 s, gust 25 s, mix0 174 s, flux 13 s, paint 27 s,
  motion 257 s. rk4 also passed there once (179 s).
- The field is float math with no texture filtering anywhere it matters (the
  clip ψ and colour are `texelFetch`ed), so the bounds are float-rounding bounds
  derived from the values involved, not from this GPU's behaviour.
- Point coverage follows the GL rule for point sprites; the splat's mass is the
  continuous πR²/3, which `--count` holds within 2% at R ≥ 1 px.
