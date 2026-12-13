#!/usr/bin/env bash
#
# Mutation testing: change ONE character of the shipped code and require that
# a check fails. A check that still passes against a mutant was not looking
# at the code it claims to cover -- and a harness that compiled its own copy
# of the shaders would pass every GLSL mutant here.
#
# Each mutant is a copy of the tree in a temporary directory (the FFGL SDK is
# symlinked, not copied), built arm64-only, with only the named check run,
# under a time limit: a mutant that hangs the GPU or loops is a failure of the
# mutant run, reported, never a pass.
#
#     tools/mutate.sh
#
set -euo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

# A time limit per check. GNU timeout is not on stock macOS; coreutils'
# gtimeout (Homebrew or MacPorts) is, and without either the checks run
# unbounded and say so.
LIMIT=180
TIMEOUT=""
for candidate in timeout gtimeout /opt/homebrew/bin/gtimeout /opt/local/bin/gtimeout; do
	if command -v "$candidate" >/dev/null 2>&1; then
		TIMEOUT="$candidate"
		break
	fi
done
[[ -n "$TIMEOUT" ]] || printf 'no timeout/gtimeout: the mutants run without a time limit\n'

# file | the exact text | its one-character mutant | the check that must fail | what it is
MUTANTS=(
	"source/Shaders.cpp|return vec2( n.z / Aspect, -n.y );|return vec2( n.z / Aspect, +n.y );|--div|GLSL: the curl's second component, - -> +"
	"source/Shaders.cpp|sum.y += wx * dt + w * g.x;|sum.y += wx * dt - w * g.x;|--div|GLSL: the noise's d/dx loses its gradient term, + -> -"
	"source/Shaders.cpp|vec3 dfd  = 30.0 * f * f|vec3 dfd  = 20.0 * f * f|--div|GLSL: the fade's derivative, 30 -> 20"
	"source/Shaders.cpp|vec3 a = ramp( xy.x / RampWidth ), b|vec3 a = ramp( xy.y / RampWidth ), b|--div|GLSL: the left wall's ramp by y, x -> y"
	"source/Shaders.cpp|vec2 k2 = uvRate( p + hh * k1, s + 0.5 * inv );|vec2 k2 = uvRate( p - hh * k1, s + 0.5 * inv );|--rk4|GLSL: RK4's second stage stepped backwards, + -> -"
	"source/Shaders.cpp|( vec2( c ) + vec2( hash01( index, 1u )|( vec2( c ) - vec2( hash01( index, 1u )|--liouville|GLSL: the wash's jitter out of its stratum, + -> -"
	"source/Shaders.cpp|float k    = ( 1.0 - r2 ) * ( 1.0 - r2 ) * Gain;|float k    = ( 1.0 - r2 ) * ( 2.0 - r2 ) * Gain;|--count|GLSL: the splat kernel's mass wrong, 1 -> 2"
	"source/Shaders.cpp|colour = texelFetch( ClipIn, at, 0 ).rgb;|colour = texelFetch( ClipIn, at, 0 ).rbb;|--paint|GLSL: the clip's green read from its blue, g -> b"
	"source/Shaders.cpp|fragColour = vec4( ( 1.0 - MixAmount ) * clip.rgb|fragColour = vec4( ( 1.0 - MixAmount ) * clip.rgg|--mix0|GLSL: the clip's blue read from its green, b -> g"
	"source/Shaders.cpp|( hi.x - lo.x ) * ( hi.y - lo.y )|( hi.x - lo.x ) * ( hi.y + lo.y )|--motion|GLSL: the luma cell's area wrong, - -> +"
	"source/Shaders.cpp|( L - texelFetch( LumaPrev, c, 0 ).r ) * InvDt|( L + texelFetch( LumaPrev, c, 0 ).r ) * InvDt|--motion|GLSL: the luma's change a sum, - -> +"
	"source/Shaders.cpp|gx * float( ClipGrid.x ) / Aspect|gx * float( ClipGrid.y ) / Aspect|--flux|GLSL: the clip's d/dx scaled by the grid's height, x -> y"
	"source/Shaders.cpp|w.x * c.y + c.x * w.y|w.x * c.y - c.x * w.y|--contour|GLSL: the ramped clip's d/dx, + -> -"
	"source/Shaders.cpp|		if( Fold != 0 )\n				p -= floor( p );|		if( Fold == 0 )\n				p -= floor( p );|--walls|GLSL: Wrap does not fold, ! -> ="
	"source/Eddy.cpp|const double step = now - lastNow;|const double step = now + lastNow;|--fps|C++: the frame's time a sum, not a difference, - -> +"
	"source/Eddy.cpp|std::exp( -dt / trail )|std::exp( +dt / trail )|--trail|C++: the trail grows instead of fading, - -> +"
	"source/Eddy.cpp|return std::exp( -( t - gustStart ) / tau );|return std::exp( +( t - gustStart ) / tau );|--gust|C++: the gust grows instead of decaying, - -> +"
	"source/Eddy.cpp|1.0 - std::exp( -dt / lag )|1.0 - std::exp( +dt / lag )|--motion|C++: Motion Lag's smoothing grows, - -> +"
	"source/Eddy.cpp|count > lastSyncCount|count < lastSyncCount|--gust|C++: a synced gust on a bar going backwards, > -> <"
	"source/Eddy.cpp|fieldTime += steps * evolve * model::kStep;|fieldTime -= steps * evolve * model::kStep;|--rk4|C++: the noise's time runs backwards, + -> -"
	"source/Model.cpp|std::pow( 2.0, k * ( 1.0 - n ) / 2.0 )|std::pow( 2.0, k * ( 1.0 + n ) / 2.0 )|--spectrum|C++: the octaves' law, 1 - n -> 1 + n"
	"source/Model.cpp|owed += seconds / kStep;|owed -= seconds / kStep;|--fps|C++: the steps owed run down, + -> -"
	"source/Model.cpp|m.slope2 += weight * ( 2.0 / 3.0 )|m.slope2 += weight * ( 2.0 / 4.0 )|--spectrum|C++: the noise's slope moment, 3 -> 4 (Speed's normalisation)"
	"source/Model.cpp|return std::min( 1.0, area / aspect );|return std::min( 1.0, area * aspect );|--count|C++: the seed's share of the frame, / -> *"
	"source/Model.cpp|kStep * kPeak * f.gradScale / kStepGradient|kStep / kPeak * f.gradScale / kStepGradient|--offline|C++: the sub-step rule, * -> /"
)

caught=0
for entry in "${MUTANTS[@]}"; do
	IFS='|' read -r file original mutant check what <<<"$entry"
	tree="$WORK/tree"
	rm -rf "$tree"
	mkdir -p "$tree/external"
	cp -R "$REPO/source" "$REPO/tools" "$REPO/cmake" "$REPO/CMakeLists.txt" "$tree/"
	ln -s "$REPO/external/ffgl" "$tree/external/ffgl"

	python3 - "$tree/$file" "$original" "$mutant" <<'PY'
import sys, pathlib
path, original, mutant = pathlib.Path(sys.argv[1]), sys.argv[2].replace("\\n", "\n"), sys.argv[3].replace("\\n", "\n")
text = path.read_text()
if text.count(original) != 1:
    sys.exit(f"mutation target found {text.count(original)} times in {path}: '{original}'")
if sum(a != b for a, b in zip(original, mutant)) != 1 or len(original) != len(mutant):
    sys.exit("a mutant must differ by exactly one character")
path.write_text(text.replace(original, mutant))
PY

	printf '\n== mutant: %s\n' "$what"
	cmake -S "$tree" -B "$tree/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 >/dev/null
	if ! cmake --build "$tree/build" --target eytest -j"$(sysctl -n hw.ncpu)" >"$WORK/build.log" 2>&1; then
		# A mutant the compiler refuses is not one a check caught.
		printf '   FAIL  the mutant does not build -- pick one the compiler accepts\n'
		continue
	fi
	status=0
	if [[ -n "$TIMEOUT" ]]; then
		"$TIMEOUT" "$LIMIT" "$tree/build/eytest" "$check" >"$WORK/log" 2>&1 || status=$?
	else
		"$tree/build/eytest" "$check" >"$WORK/log" 2>&1 || status=$?
	fi
	if [[ "$status" -eq 0 ]]; then
		printf '   FAIL  %s still PASSES -- the check does not cover this code\n' "$check"
	elif [[ "$status" -eq 124 ]]; then
		printf '   FAIL  %s ran past %d s against the mutant -- a hang, not a catch\n' "$check" "$LIMIT"
	else
		printf '   ok    %s fails against the mutant:\n' "$check"
		{ grep -E '^  FAIL' "$WORK/log" || true; } | head -2 | cut -c1-160 | sed 's/^/        /'
		caught=$(( caught + 1 ))
	fi
done

printf '\nmutants: %d, caught: %d\n' "${#MUTANTS[@]}" "$caught"
[[ "$caught" -eq "${#MUTANTS[@]}" ]]
