# Attributions

Eddy is built on other people's work. This file lists what that work is, who did
it, and what it is doing here.

This is a hand copy until eddy is registered with the `stoatworks-backend` repo, whose
`scripts/sync-attributions.py` will then generate it from the master lists.

## Code we derived from other people's work

Someone else solved this first, and this project would not exist in its current form without their work.

### The plugins' shape, the harness and the tooling — Stoatworks lorenz, coralline, fanfold, honeydew and isohypse

<https://github.com/stoatworks-labs/lorenz>, <https://github.com/stoatworks-labs/coralline>  
Licence: MIT  
Copyright: Stoatworks Labs

The pass buffers, GL state guard, log, About block, the harness plumbing (PNG writer, rig, --list/--set, --pipe/--film/--script), tools/sweep.py, tools/verify.sh, tools/mutate.sh, tools/glslc.sh, the CMake, the CI and release workflows and scripts/release-lib.sh come by way of lorenz, coralline and fanfold; the GPU tracer state, additive splats, count-normalised gain, Colour By Clip and the sweep's context table from lorenz; the fixed-step accumulator and the host-clock unit vote from coralline (honeydew's before it); two registrations on one core from isohypse and coralline. All adapted.

## Third-party code this project uses

Libraries, SDKs and frameworks the project is built on or bundles.

### Resolume FFGL SDK

<https://github.com/resolume/ffgl>  
Licence: BSD-3-Clause  
Copyright: FreeFrame

Vendored as a git submodule at external/ffgl (third_party/ffgl in oxbow).

The plugin ABI itself. An FFGL effect or source is defined by this SDK's headers — there is no other way to be loadable by Resolume Arena and Avenue.

### GLEW — the OpenGL Extension Wrangler Library

<https://github.com/nigels-com/glew>  
Licence: BSD-3-Clause (with Mesa 3-D and Khronos components)  
Copyright: Milan Ikits, Marcelo E. Magallon and Lev Povalahev

Arrives inside the FFGL submodule at external/ffgl/deps/glew-2.1.0. Not fetched separately.

Resolves OpenGL entry points on Windows, where the system headers stop at OpenGL 1.1.

### libpng

<http://www.libpng.org/pub/png/libpng.html>  
Licence: PNG Reference Library License (libpng)  
Copyright: the PNG Reference Library authors

Arrives inside the FFGL submodule, under the SDK's CustomThumbnail sample.

Part of the upstream SDK tree rather than something these plugins call directly — listed because it is present in the checkout.

## Data this project ships

Measurements made by other people and carried inside the product. Each is credited the way its publisher asks, and where a licence requires its attribution to travel with the data, that text is reproduced here.

### Shop74/NoHopeJustFear_44.mov, from Resolume Arena 7's demo media — Shop74, as bundled with Resolume Arena

<https://resolume.com>  
Licence: Demo media shipped with Resolume Arena; used here only to show the effect on real footage  
Copyright: Its authors

One frame, 4 s in, exported to docs/clips/NoHopeJustFear_44-4s.png (1280x720), is the clip under SW Eddy Over in four of the README's gallery images.

## Standards and published specifications

What the implementation is measured against.

- **Curl noise** — R. Bridson, J. Hourihan and M. Nordenstam, "Curl-Noise for Procedural Fluid Flow", ACM SIGGRAPH 2007. The velocity as the curl of a noise stream function, and the ramp that makes a wall a streamline (their smooth step R(s) = 15/8 s − 10/8 s³ + 3/8 s⁵). Implemented from the paper; no code consulted.
- **Improved gradient noise** — K. Perlin, "Improving Noise", ACM SIGGRAPH 2002: the quintic fade and the twelve edge gradients, with analytic derivatives.
- **Turbulence spectra** — the k^−3 (enstrophy-cascade) and k^−5/3 (Kolmogorov 1941) laws the Turbulence control runs between; `eytest --spectrum` measures them.
- **Classical fourth-order Runge-Kutta** — every tracer is stepped by RK4 at a fixed step; `eytest --rk4` holds the GPU to a double-precision reference.
- **Rec. ITU-R BT.709 luma** — the Over's clip luma, its stream function and its motion.
- **PCG hashing (M. E. O'Neill, 2014)** — the noise's lattice hash and the seeds' jitter.

## Getting this wrong

If your work is here and the description is inaccurate, the licence is wrong, or you would rather not be listed — open an issue and it will be fixed.
