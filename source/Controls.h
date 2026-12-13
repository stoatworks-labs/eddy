#pragma once

#include "StoatworksAboutLinks.h"

#include <string>
#include <vector>

/**
    The host's parameters, and what they mean in the model's units.

    Every ranged parameter the host sees is 0..1, because `SetParamInfo` clamps
    an `FF_TYPE_STANDARD` default into 0..1 before `SetParamRange` could widen
    it. The conversions live in Controls.cpp, one function per control, and
    both plugins use the same ones. Option parameters hold the element's index
    (an option's range reads back 0..1 whatever its count, so nothing here
    trusts the range).

    Units. Lengths are FRAME HEIGHTS; time is WALL time: every rate here
    (Speed, Evolve, Gust Decay, Trail, Motion Lag, the clip's motion) is per
    second of the host's clock, never per frame. Arena on this Mac renders at
    ~120 fps.
*/
namespace eddy
{
/**
    Every control either plugin has, by what it is -- NOT by the index a host
    sees. Each plugin declares its own subset, densely, in the order of
    `HostOrder()`, with the About block LAST in both.

    Resolume stores a saved parameter by NAME, so the order here may change; a
    NAME may not. Option ELEMENTS are stored by index and are append-only.
*/
enum ParamId : unsigned int
{
	// -- Flow ----------------------------------------------------------------
	PT_SPEED = 0,
	PT_SCALE,
	PT_TURBULENCE,
	PT_EVOLVE,
	PT_BOUNDARY,
	PT_GUST,
	PT_GUST_SYNC,
	PT_GUST_DECAY,

	// -- Ink -----------------------------------------------------------------
	PT_COUNT,
	PT_RESET,
	PT_SEED,

	// -- Look ----------------------------------------------------------------
	PT_COLOUR_BY,
	PT_PALETTE,
	PT_HUE,
	PT_EXPOSURE,
	PT_TRAIL,
	PT_POINT_SIZE,
	PT_GLOW,
	PT_GLOW_RADIUS,
	PT_BACKGROUND,
	PT_GRAIN,

	// -- Clip (the Over only) ------------------------------------------------
	PT_COMPOSITE,
	PT_MIX,
	PT_CLIP_FLOW,
	PT_CLIP_SCALE,
	PT_MOTION_PUSH,
	PT_MOTION_LAG,

	// -- The Stoatworks About block: a text line, then one button per link.
	PT_ABOUT_TEXT,
	PT_COUNT_ALL = PT_ABOUT_TEXT + 1 + stoatworks::about::kButtonCount
};

/// The ids a plugin declares, in the order the host sees them.
const std::vector< unsigned int >& HostOrder( bool effect );
const char* GroupOf( unsigned int id );
const char* NameOf( unsigned int id );

//---------------------------------------------------------------------------
// The options. Append-only: a composition stores the element's index.
//---------------------------------------------------------------------------
enum class Boundary
{
	Wrap = 0,///< periodic: ink leaving one edge enters the opposite one
	Walls,   ///< Bridson's ramp: the edges are streamlines, no ink leaves
	Count
};
const char* BoundaryName( int index );

enum class Sync
{
	Off = 0,
	Quarter,///< a gust every quarter bar (every beat in 4/4)
	Half,
	Bar1,
	Bars2,
	Bars4,
	Count
};
const char* SyncName( int index );
/// The period in bars (0 for Off).
double SyncBars( int index );

/// The seed names (model::Seed's order).
int SeedCount();
const char* SeedName( int index );

enum class ColourBy
{
	Origin = 0,///< the palette at the tracer's seed coordinate: shows the stretching
	Speed,     ///< |v| against twice the noise's RMS
	Vorticity, ///< psi's Laplacian, signed: low, mid at zero, high
	Age,       ///< model time since Reset
	Clip,      ///< the Over only: the clip's colour at the landed pixel
	Count
};
int ColourByCount( bool effect );
const char* ColourByName( int index );

enum class Palette
{
	Marbler = 0,///< indigo, vermilion, ochre: a marbler's three inks
	Sumi,       ///< black, slate, pale grey
	Ember,
	Ice,
	Verdigris,
	Rose,
	Count
};
const char* PaletteName( int index );
struct Rgb
{
	float r, g, b;
};
/// Three stops for the ink (t = 0, 0.5, 1) and two for a gradient ground.
struct PaletteStops
{
	Rgb low, mid, high;
	Rgb groundBottom, groundTop;
};
PaletteStops Stops( int palette );
/// The paper the Paper background is: a warm white.
Rgb PaperColour();

enum class Background
{
	Black = 0,///< ink as light, added
	Paper,    ///< ink as ink: each channel multiplied by its transmittance (subtractive)
	Gradient, ///< the palette's two ground tones, bottom to top; ink as light
	Count
};
const char* BackgroundName( int index );

enum class Composite
{
	Over = 0, ///< the ink on the clip (as light, or as stain on Paper)
	Reveal,   ///< the clip times the ink's tone-mapped density
	InkOnly,  ///< the ink alone, on the Background
	Count
};
const char* CompositeName( int index );

/// Count: tracers, as power-of-two textures.
int CountOptions();
const char* CountName( int index );
void CountGrid( int index, int& width, int& height );

int OptionIndex( float value, int count );

//---------------------------------------------------------------------------
// The mappings. Each Param... is the inverse of its ...FromParam, for the
// defaults and the harness.
//---------------------------------------------------------------------------

/// Speed: the noise's RMS velocity, 0 to 0.4 frame heights a second,
/// square-law.
constexpr double kMaxSpeed = 0.4;
double SpeedFromParam( float v );
float ParamFromSpeed( double fhPerSecond );
/// Scale: the largest eddy (octave 0's lattice cell), 0.2 to 1 frame
/// heights, geometric. In Wrap it snaps to a whole number of cells.
double ScaleFromParam( float v );
float ParamFromScale( double fh );
/// Turbulence: 0..1 (model::OctaveCount, model::SpectralExponent).
double TurbulenceFromParam( float v );
/// Evolve: octave 0's noise time, 0 to 0.5 lattice cells a second,
/// square-law; octave k evolves 1.5^k times as fast.
constexpr double kMaxEvolve = 0.5;
double EvolveFromParam( float v );
float ParamFromEvolve( double rate );
/// Gust Decay: the gust's time constant, 0.1 to 5 s, geometric.
double GustDecayFromParam( float v );
float ParamFromGustDecay( double seconds );
/// Hue: 0 to 360 degrees of hue rotation.
double HueFromParam( float v );
/// Exposure: 0.05 to 20, geometric. Black: cover = 1 - exp( -E d ); Paper:
/// each channel times its ink's reflectance to the power E d.
double ExposureFromParam( float v );
float ParamFromExposure( double exposure );
/// Trail: 0 to 10 seconds, square-law: the accumulation's time constant.
constexpr double kMaxTrail = 10.0;
double TrailFromParam( float v );
float ParamFromTrail( double seconds );
/// Point Size: 1 to 4 pixels.
double PointSizeFromParam( float v );
float ParamFromPointSize( double pixels );
/// Glow: 0 to 1. Glow Radius: 0.002 to 0.05 frame heights, geometric.
double GlowFromParam( float v );
double GlowRadiusFromParam( float v );
float ParamFromGlowRadius( double heights );
/// Grain: 0 to 1, film grain's amplitude (0.12 in levels at 1).
double GrainFromParam( float v );
/// Mix: 0 (the clip, exactly) to 1.
double MixFromParam( float v );
/// Clip Flow: the clip's luma's weight in psi, 0 to 0.01 frame heights
/// squared a second (luma 0..1), linear.
constexpr double kMaxClipFlow = 0.01;
double ClipFlowFromParam( float v );
float ParamFromClipFlow( double weight );
/// Clip Scale: the luma's blur, 0.008 to 0.1 frame heights (sigma),
/// geometric.
double ClipScaleFromParam( float v );
float ParamFromClipScale( double fh );
/// Motion Push: the clip's luma change a SECOND, smoothed, into psi: 0 to
/// 0.004 frame heights squared (luma 0..1), linear.
constexpr double kMaxMotionPush = 0.004;
double MotionPushFromParam( float v );
float ParamFromMotionPush( double weight );
/// Motion Lag: 0 to 2 seconds, square-law: the motion's time constant.
double MotionLagFromParam( float v );
float ParamFromMotionLag( double seconds );

/// What the host shows in the slider instead of a bare 0..1, where the value
/// has a unit. Empty when it has none.
std::string DisplayOf( unsigned int id, float value );

} // namespace eddy
