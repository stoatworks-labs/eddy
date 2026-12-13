#!/usr/bin/env bash
#
# Everything, in the order that fails fastest.
#
# The build is universal on purpose. An arm64-only bundle builds and tests
# perfectly well here and then fails to load in an Intel Resolume, and the
# build log calls it a success either way -- so the architecture is checked
# with lipo, never with the log.
#
#     tools/verify.sh [BUILD_DIR]
#
# OXBOW=/path/to/oxbow names the host-side probe (default: the fleet's
# ~/Projects/resolume/oxbow/build/oxbow, then ~/dev/fanfold-tools/oxbow-build/oxbow).
#
set -euo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="${1:-$REPO/build-verify}"

cd "$REPO"

step() { printf '\n\033[1m== %s\033[0m\n' "$1"; }
fail() { printf '\033[31mFAIL\033[0m %s\n' "$1"; exit 1; }

#---------------------------------------------------------------------------
# GLSL reserved words, declared as identifiers.
#
# glslc catches these, but glslc is optional -- so the trap most likely to be
# walked into gets its own grep that always runs. GLSL 4.10's keywords
# reserved for future use, plus the ones already bitten: `packed` passed
# Apple's compiler and glslc and failed only Mesa (atrac); `far` and `near`
# are macros in MSVC's headers.
#---------------------------------------------------------------------------
reserved_words() {
	local words="common partition active asm class union enum typedef template this resource goto inline noinline
	             public static extern external interface long short half fixed unsigned superp input output filter
	             sizeof cast namespace using packed sample patch layout flat smooth noperspective precise far near"
	local bad=0 word
	for word in $words; do
		if grep -nE "(float|int|uint|bool|vec[234]|ivec[234]|uvec[234]|mat[234])[[:space:]]+$word[[:space:]]*[;=,)]" \
		            source/Shaders.cpp >/dev/null 2>&1; then
			printf '   "%s" is declared as an identifier and is a GLSL reserved word\n' "$word"
			bad=$(( bad + 1 ))
		fi
	done
	[ "$bad" -eq 0 ] && printf '   none of the reserved words is used as an identifier\n'
	return "$bad"
}

step "GLSL reserved words"
reserved_words || fail "a GLSL reserved word is used as an identifier"

#---------------------------------------------------------------------------
step "GLSL built-ins the user's names would shadow"
#---------------------------------------------------------------------------
# noise1..noise4 are GLSL built-ins: a user function of that name is
# shadowed, and Apple's compiler reports only an incompatible type where it is
# used (dice's trap). This plugin's noise is gradNoise, its grain is pcg.
if grep -nE '(float|vec[234])[[:space:]]+noise[1-4][[:space:]]*\(' source/Shaders.cpp; then
	fail "a function named noise1..noise4 shadows a GLSL built-in"
fi
echo "   none"

#---------------------------------------------------------------------------
step "String literals under MSVC's limit"
#---------------------------------------------------------------------------
# MSVC refuses a single string literal over about 16 KB (C2026). Every raw
# string in Shaders.cpp is held under 15 KB; a shader that outgrows it is
# split into adjacent literals.
python3 - <<'LITERALS_PY' || fail "a string literal is over 15 KB"
import re, pathlib, sys
text = pathlib.Path( "source/Shaders.cpp" ).read_text()
sizes = [ ( len( m.group( 1 ).encode() ), text.count( "\n", 0, m.start() ) + 1 )
          for m in re.finditer( r'R"\((.*?)\)"', text, re.S ) ]
big = [ ( n, line ) for n, line in sizes if n > 15000 ]
for n, line in big:
	print( f"   line {line}: {n} bytes" )
print( f"   {len( sizes )} raw literals, largest {max( n for n, _ in sizes )} bytes" )
sys.exit( 1 if big else 0 )
LITERALS_PY

#---------------------------------------------------------------------------
step "Shaders"
#---------------------------------------------------------------------------
tools/glslc.sh || fail "a shader does not compile"

#---------------------------------------------------------------------------
step "Submodule"
#---------------------------------------------------------------------------
if [[ ! -f external/ffgl/CMakeLists.txt ]]; then
	fail "FFGL SDK missing -- run: git submodule update --init --recursive"
fi
pin="$(git -C external/ffgl rev-parse --short=7 HEAD)"
[[ "$pin" == "b1afaf9" ]] || fail "FFGL SDK at $pin, not the fleet's b1afaf9"
echo "ok   FFGL SDK pinned at $pin"

#---------------------------------------------------------------------------
step "Build (universal, fresh)"
#---------------------------------------------------------------------------
# Fresh every time: a stale cache can hold an arm64-only architecture list.
rm -rf "$BUILD"
log="$( mktemp )"
cmake -B "$BUILD" -DCMAKE_BUILD_TYPE=Release >"$log" 2>&1 || { cat "$log"; fail "configure"; }
cmake --build "$BUILD" -j"$(sysctl -n hw.ncpu)" >"$log" 2>&1 || { tail -40 "$log"; fail "build"; }
# The SDK's own FFGLUtilities.cpp warns about RAND_MAX; anything else is ours.
if grep -E 'warning:' "$log" | grep -v 'external/ffgl' | grep -q .; then
	grep -E 'warning:' "$log" | grep -v 'external/ffgl' | sed 's/^/   /'
	fail "a warning in this repo's code"
fi
rm -f "$log"
echo "ok   built, no warnings outside the SDK"
EYTEST="$BUILD/eytest"

#---------------------------------------------------------------------------
step "Bundles"
#---------------------------------------------------------------------------
# Two bundles, one per registration: FFGL resolves one plugMain per binary.
OXBOW="${OXBOW:-}"
if [[ -z "$OXBOW" ]]; then
	for candidate in "$HOME/Projects/resolume/oxbow/build/oxbow" "$HOME/dev/fanfold-tools/oxbow-build/oxbow"; do
		if [[ -x "$candidate" ]]; then
			OXBOW="$candidate"
			break
		fi
	done
fi

check_bundle() {
	local bundle="$1" executable="$2" identifier="$3" id="$4" name="$5" kind="$6"
	local binary="$bundle/Contents/MacOS/$executable"
	[[ -f "$binary" ]] || fail "no binary at $binary"

	local arches
	arches="$(lipo -archs "$binary")"
	[[ "$arches" == *arm64* ]]  || fail "$executable: no arm64 slice (got: $arches)"
	[[ "$arches" == *x86_64* ]] || fail "$executable: no x86_64 slice (got: $arches)"

	# Captured, then matched from a herestring -- never `nm ... | grep -q`:
	# under pipefail the grep's early exit SIGPIPEs nm and fails the pipeline.
	local symbols
	symbols=$( nm -gU "$binary" 2>/dev/null || true )
	grep -q '_plugMain' <<<"$symbols" || fail "$executable: plugMain not exported"
	echo "ok   $executable: $arches, plugMain exported"

	local plist="$bundle/Contents/Info.plist"
	[[ -f "$plist" ]] || fail "no Info.plist in $bundle"
	read_plist() { /usr/libexec/PlistBuddy -c "Print :$1" "$plist" 2>/dev/null || true; }
	local declared
	declared="$( sed -n 's/^[[:space:]]*VERSION \([0-9.]*\)$/\1/p' CMakeLists.txt | head -1 )"
	[[ -n "$declared" ]] || fail "no VERSION line in CMakeLists.txt"
	[[ "$( read_plist CFBundleIdentifier )" == "$identifier" ]] || fail "$executable: bundle id is '$( read_plist CFBundleIdentifier )'"
	[[ "$( read_plist CFBundleExecutable )" == "$executable" ]] || fail "$executable: CFBundleExecutable is wrong"
	[[ "$( read_plist CFBundlePackageType )" == "BNDL" ]] || fail "$executable: CFBundlePackageType is not BNDL"
	[[ "$( read_plist CFBundleVersion )" == "$declared" ]] || fail "$executable: plist version != CMakeLists $declared"
	grep -q "versionFallback = \"v$declared\"" source/StoatworksAbout.h \
		|| fail "StoatworksAbout.h's versionFallback is not v$declared"
	echo "ok   $identifier, BNDL, v$declared -- plist, CMakeLists and About agree"

	codesign --force --sign - --timestamp=none "$bundle" >/dev/null 2>&1 || fail "$bundle could not be ad-hoc signed"
	codesign --verify --deep --strict "$bundle" >/dev/null 2>&1 || fail "$bundle's ad-hoc signature does not verify"
	echo "ok   ad-hoc signed and verified"

	# What a host reads: id, name, type. The FFGL name field is char[16] and
	# not null-terminated, so only something reading it back as a host does
	# notices a truncation.
	if [[ -n "$OXBOW" && -x "$OXBOW" ]]; then
		local probe
		probe="$( "$OXBOW" probe "$bundle" 2>&1 || true )"
		printf '%s\n' "$probe" | sed -n '1,3p' | sed 's/^/   /'
		grep -q "id:          $id" <<<"$probe" || fail "oxbow did not read the id $id"
		grep -q "name:        $name\$" <<<"$probe" || fail "oxbow did not read the name '$name'"
		grep -q "type:        $kind" <<<"$probe" || fail "oxbow did not read the type as $kind"
		local selftest
		selftest="$( "$OXBOW" selftest "$bundle" 2>&1 || true )"
		grep -q "selftest:    PASS" <<<"$selftest" || { printf '%s\n' "$selftest" | tail -5; fail "oxbow selftest failed on $bundle"; }
		echo "ok   a host reads $name $id $kind, and oxbow selftest renders through it"
	else
		echo "   skipped: no oxbow found (set OXBOW=...)"
	fi
}

check_bundle "$BUILD/Eddy.bundle" "Eddy" "com.stoatworks.ffgl.eddy" EY01 "SW Eddy" source
check_bundle "$BUILD/Eddy Over.bundle" "Eddy Over" "com.stoatworks.ffgl.eddy-over" EY02 "SW Eddy Over" effect

#---------------------------------------------------------------------------
step "Offline (what CI runs)"
#---------------------------------------------------------------------------
"$EYTEST" --offline >/dev/null || { "$EYTEST" --offline | grep FAIL; fail "eytest --offline"; }
echo "ok   eytest --offline"

#---------------------------------------------------------------------------
step "Checks (this Mac's GPU)"
#---------------------------------------------------------------------------
# Every claim the README makes, in the order the README makes them. Each
# check that reads pictures runs at two rasters itself: 640x360 and CI's
# 320x180. The Over's checks (mix0 to motion) are the last six.
for check in div liouville rk4 walls spectrum fps count trail gust state mix0 contour flux paint motion; do
	if out=$( "$EYTEST" --$check 2>&1 ); then
		printf '   ok   eytest --%s: %s checks\n' "$check" "$( printf '%s\n' "$out" | grep -c '^  ok' )"
	else
		printf '%s\n' "$out" | grep -E 'FAIL' | sed 's/^/      /'
		fail "eytest --$check"
	fi
done

#---------------------------------------------------------------------------
step "Software renderer (CI's)"
#---------------------------------------------------------------------------
# The same checks on Apple's software renderer, which is what a GPU-less CI
# runner falls back to: a check that only holds on this GPU is found here.
# A frame of the field costs seconds there, so the long ones (liouville, rk4,
# walls, spectrum, fps, count, trail, contour: 64k to 4M tracers over hundreds
# to thousands of frames, each over 300 s in software) are left to the GPU;
# paint and motion shrink their tracers and frames in software (never their
# bounds). About eight minutes in all.
for check in div state gust mix0 flux paint motion; do
	if out=$( EYTEST_RENDERER=software "$EYTEST" --$check 2>&1 ); then
		printf '   ok   eytest --%s (software): %s checks\n' "$check" "$( printf '%s\n' "$out" | grep -c '^  ok' )"
	else
		printf '%s\n' "$out" | grep -E 'FAIL' | sed 's/^/      /'
		fail "eytest --$check on the software renderer -- run: EYTEST_RENDERER=software $EYTEST --$check"
	fi
done

#---------------------------------------------------------------------------
step "Settings by name"
#---------------------------------------------------------------------------
# --set takes an option by its element's name, and refuses what it cannot
# read rather than setting 0 (polyhedral's trap).
tmp="$( mktemp -d )"
"$EYTEST" --size 64x36 --set "Seed=Centre" --set "Palette=Ice" --out "$tmp/a.png" >/dev/null \
	|| fail "--set by option name was refused"
status=0
"$EYTEST" --size 64x36 --set "Seed=Cetnre" --out "$tmp/b.png" >/dev/null 2>&1 || status=$?
[[ "$status" -eq 2 ]] || fail "--set Seed=Cetnre gave exit $status, not 2"
status=0
"$EYTEST" --size 64x36 --set "Speed=fast" --out "$tmp/b.png" >/dev/null 2>&1 || status=$?
[[ "$status" -eq 2 ]] || fail "--set Speed=fast gave exit $status, not 2"
status=0
"$EYTEST" --size 64x36 --set "No Such=1" --out "$tmp/b.png" >/dev/null 2>&1 || status=$?
[[ "$status" -eq 2 ]] || fail "--set naming no parameter gave exit $status, not 2"
rm -rf "$tmp"
echo "ok   option names accepted; a misspelt option, a non-number and an unknown name refused (exit 2)"

#---------------------------------------------------------------------------
step "Pipe"
#---------------------------------------------------------------------------
# The fleet's --pipe frame format, which the video renders through, for both
# plugins. Two and a half frames in must be exactly two out and a clean exit --
# a partial frame is the end of the stream, never a frame -- --film N must be N
# frames, a cue naming no parameter and a --set that is not a number or an
# option must be refused, a cue sheet must be read, and a reader that hangs up
# must end the run with exit 1, not SIGPIPE's silent 141.
frame=$(( 64 * 36 * 4 ))
raw=$( mktemp ); cues=$( mktemp ); out=$( mktemp )
for flavour in "" "--over"; do
	label=${flavour:-source}
	head -c $(( frame * 5 / 2 )) /dev/zero > "$raw"
	status=0
	"$EYTEST" $flavour --pipe --size 64x36 < "$raw" > "$out" 2>/dev/null || status=$?
	got=$( wc -c < "$out" | tr -d ' ' )
	[[ "$status" -eq 0 && "$got" == "$(( frame * 2 ))" ]] \
		|| fail "$label: 2.5 frames in gave $got bytes out (want $(( frame * 2 ))), exit $status"
	status=0
	"$EYTEST" $flavour --film 3 --size 64x36 > "$out" 2>/dev/null || status=$?
	got=$( wc -c < "$out" | tr -d ' ' )
	[[ "$status" -eq 0 && "$got" == "$(( frame * 3 ))" ]] || fail "$label: --film 3 gave $got bytes, exit $status"
	printf '0 Seed Bands\n0 Hue 0.2\n2 Hue 0.8\n1 Gust 1\n' > "$cues"
	status=0
	"$EYTEST" $flavour --film 3 --size 64x36 --script "$cues" > "$out" 2>/dev/null || status=$?
	got=$( wc -c < "$out" | tr -d ' ' )
	[[ "$status" -eq 0 && "$got" == "$(( frame * 3 ))" ]] || fail "$label: a good cue sheet gave $got bytes, exit $status"
	# Read from a file, not a pipe: a writer killed by SIGPIPE would fail the
	# pipeline whatever eytest did, and the refusal would pass for the wrong reason.
	printf '0 No Such Control 0.5\n' > "$cues"
	status=0
	"$EYTEST" $flavour --pipe --size 64x36 --script "$cues" < "$raw" >/dev/null 2>&1 || status=$?
	[[ "$status" -eq 2 ]] || fail "$label: a cue naming no parameter gave exit $status, not 2"
	printf '0 Seed Cetnre\n' > "$cues"
	status=0
	"$EYTEST" $flavour --pipe --size 64x36 --script "$cues" < "$raw" >/dev/null 2>&1 || status=$?
	[[ "$status" -eq 2 ]] || fail "$label: a cue naming no option gave exit $status, not 2"
	status=0
	"$EYTEST" $flavour --film 1 --size 64x36 --set "Seed=Cetnre" >/dev/null 2>&1 || status=$?
	[[ "$status" -eq 2 ]] || fail "$label: --set 'Seed=Cetnre' (no such option) gave exit $status, not 2"
	head -c $(( frame * 20 )) /dev/zero > "$raw"
	set +e
	"$EYTEST" $flavour --pipe --size 64x36 < "$raw" 2>/dev/null | head -c 1 >/dev/null
	s1=${PIPESTATUS[0]}
	"$EYTEST" $flavour --film 20 --size 64x36 2>/dev/null | head -c 1 >/dev/null
	s2=${PIPESTATUS[0]}
	set -e
	[[ "$s1" -eq 1 && "$s2" -eq 1 ]] || fail "$label: a closed stdout gave exit $s1 (--pipe), $s2 (--film), not 1"
	echo "ok   $label: 2.5 frames in, exactly 2 out; --film 3 is 3; cues read; a bad cue and a bad option refused (exit 2); | head -c 1 exits 1, not 141"
done
rm -f "$raw" "$cues" "$out"

#---------------------------------------------------------------------------
step "Sweep"
#---------------------------------------------------------------------------
python3 tools/sweep.py --build "$BUILD" || fail "a control made no difference"

#---------------------------------------------------------------------------
step "Negative controls"
#---------------------------------------------------------------------------
# Every wrong model must fail a check of its own. A check that cannot fail is
# not a check.
if out=$( "$EYTEST" --negative 2>&1 ); then
	printf '%s\n' "$out" | grep -E 'wrong models caught' | sed 's/^/   /'
else
	printf '%s\n' "$out" | grep -E 'MISS' | sed 's/^/      /'
	fail "a negative control went undetected"
fi

#---------------------------------------------------------------------------
step "Mutants"
#---------------------------------------------------------------------------
if out=$( tools/mutate.sh 2>&1 ); then
	printf '%s\n' "$out" | grep -E '^mutants' | sed 's/^/   /'
else
	printf '%s\n' "$out" | grep -E 'FAIL|^mutants' | sed 's/^/   /'
	fail "a mutant survived -- run tools/mutate.sh"
fi

#---------------------------------------------------------------------------
step "Cost"
#---------------------------------------------------------------------------
"$EYTEST" --bench

printf '\n\033[32mall green\033[0m\n'
