#!/usr/bin/env bash
#
# Render the looks in docs/looks/ with the harness: the real plugin, offline.
# The --set lines here are the ones the README lists. Each runs the flow
# --warm model seconds from its seed (a Reset, the same every time), so the
# picture is the ink after that long in the flow.
#
#     tools/looks.sh [BUILD_DIR]
#
set -euo pipefail
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
EYTEST="${1:-$REPO/build}/eytest"
OUT="$REPO/docs/looks"
CLIP="$REPO/docs/clips/NoHopeJustFear_44-4s.png"
mkdir -p "$OUT"

look() {
	local name="$1" size="$2" warm="$3"
	shift 3
	local args=( --warm "$warm" )
	local setting
	for setting in "$@"; do
		case "$setting" in
			--*|/*) args+=( "$setting" ) ;;
			[0-9]*) args+=( "$setting" ) ;;
			*)      args+=( --set "$setting" ) ;;
		esac
	done
	"$EYTEST" --size "$size" --frames 3 --out "$OUT/$name.png" "${args[@]}" >/dev/null
	printf '   %-28s %s\n' "$name.png" "$size"
}

# SW Eddy, the source: its defaults (Drops on paper, Marbler, Walls).
look defaults                1280x720 30

# Every Seed.
look seed-wash               1280x720 30   "Seed=Wash"
look seed-bands              1280x720 30   "Seed=Bands"
look seed-drops              1280x720 60   "Seed=Drops"
look seed-centre             1280x720 40   "Seed=Centre" "Palette=Sumi"

# Both Boundary modes, from Bands so the seam shows.
look boundary-walls          1280x720 40   "Seed=Bands" "Boundary=Walls" "Palette=Verdigris"
look boundary-wrap           1280x720 40   "Seed=Bands" "Boundary=Wrap" "Palette=Verdigris"

# Turbulence low and high.
look turbulence-0            1280x720 40   "Turbulence=0"
look turbulence-1            1280x720 40   "Turbulence=1"

# Colour By, on black, from the Drops: the colour is the ink's own
# (Origin) or the flow's where the ink is now (Speed, Vorticity), so a
# filament changes colour as it crosses an eddy.
look colour-origin           1280x720 40   "Background=Black" "Palette=Ember"
look colour-speed            1280x720 40   "Background=Black" "Colour By=Speed" "Palette=Ice"
look colour-vorticity        1280x720 40   "Background=Black" "Colour By=Vorticity" "Palette=Rose"
# A Wash at 4M: the whole frame in ink, with a quarter of 1M's grain.
look wash-4m                 1280x720 30   "Seed=Wash" "Count=4M"

# Paper and black, the same ink; a Trail; the gradient ground.
look ground-paper            1280x720 30   "Background=Paper"
look ground-black            1280x720 30   "Background=Black"
look trail                   1280x720 10   "Seed=Centre" "Background=Black" "Trail=0.25" "Speed=0.2" "Palette=Ember" --frames 240
look ground-gradient         1280x720 30   "Background=Gradient" "Palette=Ice"

# SW Eddy Over, on the harness's synthetic portrait (made in code, see
# portrait() in tools/eytest/parts/pictures.inc), then on a frame of
# Resolume's own Shop74/NoHopeJustFear_44.mov (4 s in, exported with ffmpeg
# to docs/clips/NoHopeJustFear_44-4s.png). The Over's ink takes the clip's
# colour (Colour By Clip, its default) and lies over black (Ink Only).
# The default Clip Flow (0.4) is on in every one; -flow turns the noise
# off (Speed 0) and Clip Flow up, so the clip's contours alone stir it.
look over-portrait-input     1280x720 0    --over "Composite=Over" "Mix=0"
look over-portrait           1280x720 20   --over
look over-portrait-over      1280x720 20   --over "Composite=Over" "Colour By=Origin" "Palette=Ember"
look over-skulls-input       1280x720 0    --over --clip "$CLIP" "Composite=Over" "Mix=0"
look over-skulls             1280x720 20   --over --clip "$CLIP"
look over-skulls-flow        1280x720 20   --over --clip "$CLIP" "Clip Flow=1" "Speed=0" "Seed=Bands" "Colour By=Origin" "Palette=Ice"
look over-skulls-reveal      1280x720 20   --over --clip "$CLIP" "Composite=Reveal"
