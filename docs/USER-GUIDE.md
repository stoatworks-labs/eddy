# Eddy user guide

Eddy is **marbled ink in a turbulent flow, for [Resolume](https://resolume.com) Arena and
Avenue**, as two FFGL plugins in one download: **SW Eddy**, a source that lays ink and lets a
flow carry it, and **SW Eddy Over**, an effect whose ink your clip paints, and whose flow
your clip's shapes and movement stir.

Nothing in it is a stored picture or a drawn curve. The ink is up to four million tiny
grains, and every frame each one is carried by a velocity field that is the *curl* of a
smooth, slowly changing noise (Bridson, Hourihan and Nordenstam's curl noise). A curl has no
divergence, so the flow is incompressible: ink is drawn out into filaments and rolled into
spirals, but it never bunches up or thins out, and a frame full of ink stays full while its
colours rearrange.

![Marbled ink on cream paper: indigo, vermilion and ochre drops drawn out into long filaments and rolled into spirals by the flow, held inside the frame](looks/defaults.png)

*SW Eddy at its defaults: seven Drops of the Marbler inks on Paper, 1M grains, Walls, 30
model seconds after the Reset, from the offline harness, not captured from Resolume.*

> **Before you rely on this:** it's at **v0.1.0**, the first release, and early days. Both
> plugins have been loaded into **Resolume Arena 7.29.0 on a Mac** and driven there over
> Arena's REST API: both register with the right name, id and type, every control is as
> declared with its default, the default picture matches the offline harness's, every
> control changes Arena's own output in its own context, Speed keeps time at Arena's ~120
> fps, Gust Sync follows Arena's tempo, the Over at Mix 0 is the clip exactly, the clip's
> shapes steer the ink, its movement stirs it, and Colour By Clip lands where the clip is.
> On Windows, the release's x64 build passes the fleet's Arena gate in Arena 7.27.1 with
> software rendering: both plugins load and register, every control is as declared, both
> render, the controls move the picture, and Arena's log stays clean; nothing was timed on
> Windows.
> Everything else is measured offline on an Apple Silicon Mac, by a harness that drives the
> plugins' own classes in a headless GL context: the flow's velocity against a
> double-precision model and its divergence against zero, a flat wash of ink staying flat,
> 4096 grains against a double-precision Runge–Kutta reference, no grain ever leaving
> through the Walls, the flow's spectrum against its power law, the same flow at 60, 118 and
> 144 fps, and the same density at any Count. Nineteen models that are wrong on purpose and
> 25 one-character changes to the shipped code are all caught, and every control of both
> plugins changes the picture. It hasn't been in front of a live camera, in Avenue, or
> through a whole show. Try it on a spare layer before you put it in a show.
>
> This codebase was created with AI assistance, directed and reviewed by a human author.

---

## Installing

Every download carries both plugins: **SW Eddy**, a source (`Eddy.bundle` on macOS,
`Eddy.dll` on Windows), and **SW Eddy Over**, an effect (`Eddy Over.bundle`,
`Eddy Over.dll`). Drop them into Resolume's effects folder and restart Resolume:

```
macOS    ~/Documents/Resolume Arena/Extra Effects/
Windows  %USERPROFILE%\Documents\Resolume Arena\Extra Effects\
```

Avenue uses the same layout under its own folder name. SW Eddy appears among the sources and
SW Eddy Over in the effects browser.

The macOS download is a universal build (Apple silicon and Intel), as a `.dmg` or a `.zip`.
It's **Developer ID-signed and notarised**, so the bundles just load. The Windows download is
an x64 installer or a `.zip`. The installer offers Arena's folder above; change it on the
folder page if you use Avenue. It isn't code-signed, so it trips SmartScreen once: **More
info** → **Run anyway**. Or skip the installer and copy the two `.dll` files out of the `.zip`
into the folder by hand.

---

## Start here

1. Put **SW Eddy** in a clip slot and play it. Seven drops of ink sit on cream paper and the
   flow starts drawing them out into filaments. It's slow on purpose: give it half a minute.
2. Raise **Speed** to see the flow work faster, and press **Reset** to lay the ink again.
3. Try **Seed**: *Wash* fills the frame with ink, *Bands* lays stripes, *Centre* one blot.
   A new Seed shows at the next Reset.
4. Raise **Turbulence** for ragged, finer eddies; lower it for broad smooth swirls. **Scale**
   sets the size of the biggest eddy.
5. Set **Gust Sync** to *1 Bar*: the flow swells on every bar of Resolume's tempo and settles
   again.
6. Try **Background** *Black* with **Colour By** *Speed* or *Vorticity*, and a touch of
   **Glow**.
7. For your own footage, put **SW Eddy Over** on a clip. Each grain takes the clip's colour
   where it lands, and the clip's bright and dark shapes steer the flow, so the ink circles
   round them. Play a moving clip and its movement stirs the ink.

The source's defaults: Speed 0.06 frame heights a second, Scale 0.5 frame heights,
Turbulence 0.35, Evolve 0.05 a second, Boundary Walls, Gust Sync Off, Gust Decay 1 s, Count
1M, Seed Drops, Colour By Origin, Palette Marbler, Hue 0°, Exposure 1, Trail 0, Point Size
4 px, Glow 0, Glow Radius 0.01 frame heights, Background Paper, Grain 0. SW Eddy Over differs
in three: Colour By Clip, Exposure 2.5 and Background Black, with Composite Ink Only, Mix 1,
Clip Flow 0.4, Clip Scale 0.03 frame heights, Motion Push 0.25 and Motion Lag 0.3 s.

---

## The Flow group

- **Speed**: how strong the flow is, as its average speed in frame heights a second, 0 to 0.4
  (the slider is squared, so the slow speeds sit near the bottom). **It's a second, never a
  frame**: a host at 60, 120 or 144 fps moves the ink the same way in the same time. At 0
  the ink stands still.
- **Scale**: the size of the largest eddy, 0.2 to 1 frame height (geometric).
- **Turbulence**: 0 is one octave of noise, broad and smooth; 1 adds four smaller octaves,
  so the ink breaks into fine ragged wisps. In the physics, it moves the flow's spectrum from
  k⁻³ (smooth, large swirls) to Kolmogorov's k⁻⁵ᐟ³.
- **Evolve**: how fast the pattern of eddies itself changes, 0 to 0.5 a second (squared
  slider). At 0 the flow is a fixed pattern and ink follows fixed streamlines; the small
  eddies change faster than the big ones.
- **Boundary**: *Walls* (the default) makes every edge of the frame a streamline, so no ink
  ever leaves; *Wrap* makes the flow repeat across the frame, so ink leaving one edge comes in
  at the opposite one, with no visible seam.
- **Gust**: press it and the flow swells, up to three times its strength and tipped toward
  the small eddies, then dies away over **Gust Decay** (0.1 to 5 s, geometric).
- **Gust Sync**: *Off*, or a gust on every *1/4, 1/2, 1, 2* or *4 Bars* of Resolume's tempo,
  landing on the beat.

## The Ink group

- **Count**: *64k, 128k, 256k, 512k, 1M, 2M* or *4M* grains of ink. The ink is equally dense
  at any Count; more grains only make it smoother. A new Count lays the Seed again at that
  Count.
- **Reset**: lays the Seed again. A Reset is the same every time.
- **Seed**: *Drops* (seven drops of the palette's inks), *Bands* (twelve stripes), *Centre*
  (one blot) or *Wash* (the whole frame). It takes effect at the next Reset or Count.

Nothing ever respawns: the flow is closed by the Walls or wrapped round, and incompressible,
so the ink you laid is the ink you have, for as long as the clip plays. The picture is the
ink's own history of being stretched and folded.

## The Look group

- **Colour By**: *Origin* (where each grain was laid: the Seed's own colours), *Speed* (how
  fast the flow is there), *Vorticity* (which way it spins: the palette's two ends are the
  two spins), *Age* (time since the Reset). The Over adds *Clip*.
- **Palette**: *Marbler* (indigo, vermilion, ochre), *Sumi*, *Ember*, *Ice*, *Verdigris* or
  *Rose*. **Hue** turns it round the colour wheel, 0–360°.
- **Exposure**: 0.05 to 20 (geometric). On Paper, how strongly the ink stains; on Black or the
  Gradient, how much ink it takes to light a pixel fully.
- **Trail**: 0 to 10 s (squared slider). The picture fades over that time instead of clearing
  every frame, so moving ink leaves soft trailing edges. 0 clears every frame.
- **Point Size**: 1 to 8 pixels of a 1080-line frame, scaled to the output size.
- **Glow** and **Glow Radius** (0.002–0.05 frame heights): a soft bloom round the ink; on
  Paper, ink bleeding into the paper. Glow Radius does nothing while Glow is 0.
- **Background**: *Paper* (the source's default: cream paper, and the inks absorb, so where
  two overlap they mix as inks do, darker), *Black* (the ink as light) or a dark *Gradient*.
- **Grain**: a fine film grain over the picture, 0 to 1.

**Why Wash and Bands look grainy at 1M.** A frame full of ink at 1080p is about half a grain
a pixel, so the paper shows through as a fine crackle. Drops and Centre, where the ink is
filaments, read as ink at the default. For a smooth wash, use Count 4M (about 16 ms a frame
at 1080p, too slow for a 120 fps show) or a larger Point Size.

## SW Eddy Over: your clip paints and stirs the ink

Everything above works the same on the Over; the **Clip** group adds:

- **Composite**: *Ink Only* (the default: the ink on its Background, painted by the clip),
  *Over* (the ink laid over the clip, with Mix) or *Reveal* (the clip only where the ink is).
- **Colour By Clip** (the Over's default): each grain takes the clip's colour at the pixel it
  lands on this frame. Palette and Hue don't apply to it; pick another Colour By to use them.
- **Mix**: 0 is your clip exactly, in every Composite; 1 is all Composite.
- **Clip Flow**: 0 to 1 (0.4). How much of the flow comes from the clip's brightness. A flow
  like this runs *along* lines of equal brightness, so the ink circles round the clip's
  bright and dark shapes and runs along their edges. It still never bunches up. With Speed at
  0, Clip Flow alone moves the ink.
- **Clip Scale**: 0.008 to 0.1 frame heights (geometric). How much the clip is blurred before
  it steers the flow: small follows fine detail, large only the big shapes. It acts through
  Clip Flow.
- **Motion Push**: 0 to 1 (0.25). The clip's change in brightness a second also stirs the ink,
  so movement in the clip pushes it. A still clip pushes nothing.
- **Motion Lag**: 0 to 2 s. How long the push lingers after the movement stops.

The movement is measured per second, so a clip at 30 fps and one at 60 stir alike.

### Flashing

Broadcast and web guidance for photosensitive epilepsy draws the line at three flashes a
second over a large part of the picture. Eddy stays under it at every setting we measured,
on both plugins: the defaults, every Seed on Paper and on Black with Speed, Evolve and
Turbulence at the top, a gust on every quarter bar, Exposure and Glow full, every Colour By,
Wrap, Trail, 64k and 4M grains. The nearest it came was a **Reset on every beat** of a Wash
on Black at those settings, where the whole frame jumps back to its seed twice a second:
2.5 flashes a second. On the Over, the defaults, Reveal and Over at the top stayed under the
line on all of Resolume's 33 demo clips (where they came near it, the clip did on its own).
A Reset is a cut, so if your audience might include people with photosensitive epilepsy,
don't fire one on every beat.

---

## Recipes

These are the looks the README shows, each the defaults plus the settings named. Press
**Reset** after changing Seed.

- **Marbler drops**: the defaults. Give it a minute.
- **Sumi**: Seed Centre, Palette Sumi.
- **Full wash**: Seed Wash; Count 4M for a smooth one.
- **Folded bands**: Seed Bands, Palette Verdigris; try Boundary Wrap.
- **Smooth swirls**: Turbulence 0.
- **Ragged wisps**: Turbulence 1.
- **Embers**: Background Black, Palette Ember.
- **Speed lines**: Background Black, Colour By Speed, Palette Ice.
- **Two spins**: Background Black, Colour By Vorticity, Palette Rose.
- **Plume**: Seed Centre, Trail 0.25 and Speed 0.2 on the sliders, Palette Ember, Background Black.
- **On the beat**: Gust Sync 1 Bar, Gust Decay 0.5 s.
- **Contours** (the Over): Speed 0, Clip Flow 1, Seed Bands, Colour By Origin, Palette Ice:
  the clip's shapes alone stir the ink.
- **Reveal** (the Over): Composite Reveal.

---

## How it works

Every grain is a position (and the place it was laid) in a floating-point texture. Each
frame, a shader moves every grain by the flow with classical fourth-order Runge–Kutta at a
fixed step of 1/120 s. The flow is the curl of a stream function ψ, a sum of up to five
octaves of 3-D gradient noise in space and time, taken from the noise's exact derivatives,
so its divergence is zero by construction, not by approximation. Walls multiply ψ by a smooth
ramp that is zero on the frame's edge, which makes every edge a streamline. Wrap makes the
noise repeat over the frame. Time is counted on the CPU in double precision and taken in
whole steps, at most 16 a frame, and anything over that is dropped, so a slow host runs
slower instead of stalling to catch up.

The grains are drawn as soft round splats into a floating-point picture, additively, with
the gain divided by Count, so density 1 is the ink as it was laid, at any Count, Point Size or
output size. On Paper the splats carry absorbance, and the paper is multiplied by
exp(−Exposure × absorbance) a channel, so inks mix subtractively; on Black or the Gradient
the ink covers as 1 − exp(−Exposure × density).

For the Over, the clip's luma, blurred at Clip Scale, is added to ψ, and its change a second,
smoothed by Motion Lag, too. Each grain reads the clip at the pixel it lands on with an exact
texel fetch.

---

## Performance

Measured by the offline harness on an Apple M4 Max, GPU milliseconds a frame at the defaults:

| | 1080p | 4K |
| --- | --- | --- |
| SW Eddy, 1M | 3.4 | 4.8 |
| SW Eddy, 1M, Turbulence 1 | 4.1 | |
| SW Eddy Over, 1M | 3.6 | |
| SW Eddy, 4M | 16.3 | |

1M grains fit a 120 fps frame on that Mac with room to spare; 4M doesn't, so use 4M for a
60 fps show or an offline render. Nothing was timed inside Resolume, and nothing was timed on
Windows.

---

## If it looks wrong

**Nothing moves.** Speed is 0 (and on the Over, Clip Flow is 0 too, or the clip is flat).

**It moves, but the pattern never changes.** Evolve is 0: the ink follows fixed streamlines.

**A fine crackle over a Wash or Bands.** That's 1M grains spread over the whole frame. Raise
Count or Point Size.

**Changing Seed did nothing.** It takes effect at the next Reset or Count.

**Gust Decay or Gust Sync does nothing.** Gust Decay needs a gust; Gust Sync needs Resolume's
transport playing, and fires on its bar.

**Glow Radius does nothing.** Glow is 0.

**Palette and Hue do nothing on the Over.** Colour By is Clip, which takes the clip's colours.
Pick Origin, Speed, Vorticity or Age.

**The Over's ink is invisible over the clip.** Composite Over with Colour By Clip paints the
ink in the clip's own colours, on the clip. Use Ink Only or Reveal, or another Colour By.

**Motion Push does nothing.** The clip isn't moving. A paused or still clip pushes nothing.

**The plugin draws nothing.** That's what a shader that won't compile looks like. The log has
the error:

```
macOS    ~/Library/Logs/eddy/eddy.YYYY-MM-DD.log
Windows  %LOCALAPPDATA%\eddy\logs\eddy.YYYY-MM-DD.log
```

---

## Known limits

- **A 2-D flow**, fixed in its form: no 3-D fields or camera, no obstacles from a keyed mask,
  no audio drive.
- **The ink is grains, not a dye field**, so a full-frame wash at a low Count is grainy.
- **Speed drops steps past its cap a frame**, so a host that stalls runs slower, not faster.
- **A long run diverges with frame timing**: two runs of the same settings agree in look,
  not grain for grain. A Reset is the same every time.
- **The clip's push is measured** (per second, and the lag's curve), but not tuned on a live
  camera.
- **Never in front of a live camera**, never in Avenue, never through a whole show.
- **No presets, no browser demo**, and no OpenFX version.
- **The inspector shows slider positions** for some controls; this guide gives the ranges.

---

## About

The last group, **About**, has the plugin's name, version, licence and maker, and buttons that
open the project page, this user guide, the source on GitHub and the support page in your
browser.

## Links

- Project page: [stoatworks-labs.com/software/eddy](https://stoatworks-labs.com/software/eddy/)
- Source: [github.com/stoatworks-labs/eddy](https://github.com/stoatworks-labs/eddy)
- User guide: [stoatworks-labs.com/software/eddy/guide](https://stoatworks-labs.com/software/eddy/guide/)

## Reporting something

If something's wrong, shout at
[github.com/stoatworks-labs/eddy/issues](https://github.com/stoatworks-labs/eddy/issues).
A screenshot, which plugin, the Seed, Count, Colour By, Palette and Background, and the log
are usually enough.
