#include "Controls.h"

#include "Model.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace eddy
{
namespace
{
double clamp01( float v )
{
	return std::clamp( static_cast< double >( v ), 0.0, 1.0 );
}
double linear( float v, double low, double high )
{
	return low + ( high - low ) * clamp01( v );
}
float unlinear( double x, double low, double high )
{
	return static_cast< float >( std::clamp( ( x - low ) / ( high - low ), 0.0, 1.0 ) );
}
double geometric( float v, double low, double high )
{
	return low * std::pow( high / low, clamp01( v ) );
}
float ungeometric( double x, double low, double high )
{
	return static_cast< float >( std::clamp( std::log( x / low ) / std::log( high / low ), 0.0, 1.0 ) );
}
double squared( float v, double top )
{
	return top * clamp01( v ) * clamp01( v );
}
float unsquared( double x, double top )
{
	return static_cast< float >( std::sqrt( std::clamp( x / top, 0.0, 1.0 ) ) );
}
} // namespace

const std::vector< unsigned int >& HostOrder( bool effect )
{
	auto build = []( bool over ) {
		std::vector< unsigned int > order;
		for( unsigned int id = PT_SPEED; id <= PT_GRAIN; ++id )
			order.push_back( id );
		if( over )
			for( unsigned int id = PT_COMPOSITE; id <= PT_MOTION_LAG; ++id )
				order.push_back( id );
		for( unsigned int id = PT_ABOUT_TEXT; id < PT_COUNT_ALL; ++id )
			order.push_back( id );
		return order;
	};
	static const std::vector< unsigned int > source = build( false ), over = build( true );
	return effect ? over : source;
}

const char* GroupOf( unsigned int id )
{
	if( id <= PT_GUST_DECAY )
		return "Flow";
	if( id <= PT_SEED )
		return "Ink";
	if( id <= PT_GRAIN )
		return "Look";
	if( id <= PT_MOTION_LAG )
		return "Clip";
	return "About";
}

const char* NameOf( unsigned int id )
{
	switch( id )
	{
	case PT_SPEED: return "Speed";
	case PT_SCALE: return "Scale";
	case PT_TURBULENCE: return "Turbulence";
	case PT_EVOLVE: return "Evolve";
	case PT_BOUNDARY: return "Boundary";
	case PT_GUST: return "Gust";
	case PT_GUST_SYNC: return "Gust Sync";
	case PT_GUST_DECAY: return "Gust Decay";
	case PT_COUNT: return "Count";
	case PT_RESET: return "Reset";
	case PT_SEED: return "Seed";
	case PT_COLOUR_BY: return "Colour By";
	case PT_PALETTE: return "Palette";
	case PT_HUE: return "Hue";
	case PT_EXPOSURE: return "Exposure";
	case PT_TRAIL: return "Trail";
	case PT_POINT_SIZE: return "Point Size";
	case PT_GLOW: return "Glow";
	case PT_GLOW_RADIUS: return "Glow Radius";
	case PT_BACKGROUND: return "Background";
	case PT_GRAIN: return "Grain";
	case PT_COMPOSITE: return "Composite";
	case PT_MIX: return "Mix";
	case PT_CLIP_FLOW: return "Clip Flow";
	case PT_CLIP_SCALE: return "Clip Scale";
	case PT_MOTION_PUSH: return "Motion Push";
	case PT_MOTION_LAG: return "Motion Lag";
	default: return "?";
	}
}

const char* BoundaryName( int index )
{
	static const char* const names[] = { "Wrap", "Walls" };
	return names[ std::clamp( index, 0, static_cast< int >( Boundary::Count ) - 1 ) ];
}

const char* SyncName( int index )
{
	static const char* const names[] = { "Off", "1/4 Bar", "1/2 Bar", "1 Bar", "2 Bars", "4 Bars" };
	return names[ std::clamp( index, 0, static_cast< int >( Sync::Count ) - 1 ) ];
}

double SyncBars( int index )
{
	static const double bars[] = { 0.0, 0.25, 0.5, 1.0, 2.0, 4.0 };
	return bars[ std::clamp( index, 0, static_cast< int >( Sync::Count ) - 1 ) ];
}

int SeedCount()
{
	return static_cast< int >( model::Seed::Count );
}

const char* SeedName( int index )
{
	static const char* const names[] = { "Wash", "Bands", "Drops", "Centre" };
	return names[ std::clamp( index, 0, SeedCount() - 1 ) ];
}

int ColourByCount( bool effect )
{
	return effect ? static_cast< int >( ColourBy::Count ) : static_cast< int >( ColourBy::Clip );
}

const char* ColourByName( int index )
{
	static const char* const names[] = { "Origin", "Speed", "Vorticity", "Age", "Clip" };
	return names[ std::clamp( index, 0, static_cast< int >( ColourBy::Count ) - 1 ) ];
}

const char* PaletteName( int index )
{
	static const char* const names[] = { "Marbler", "Sumi", "Ember", "Ice", "Verdigris", "Rose" };
	return names[ std::clamp( index, 0, static_cast< int >( Palette::Count ) - 1 ) ];
}

namespace
{
constexpr Rgb hex( unsigned value )
{
	return { ( ( value >> 16 ) & 255 ) / 255.0f, ( ( value >> 8 ) & 255 ) / 255.0f, ( value & 255 ) / 255.0f };
}
} // namespace

PaletteStops Stops( int palette )
{
	//In sRGB as a designer writes them. Each palette is three inks that read
	//both as light on black and as ink on paper (where an ink's colour is its
	//reflectance: a pale ink is a faint one).
	static const PaletteStops palettes[] = {
		{ hex( 0x23397a ), hex( 0xd24a2c ), hex( 0xe6b03c ), hex( 0x07080d ), hex( 0x1b1f2c ) },//Marbler
		{ hex( 0x16191e ), hex( 0x59626e ), hex( 0xc9d0d6 ), hex( 0x050506 ), hex( 0x1b1d21 ) },//Sumi
		{ hex( 0x7a1408 ), hex( 0xe0521c ), hex( 0xffd58a ), hex( 0x0a0302 ), hex( 0x2a0c06 ) },//Ember
		{ hex( 0x123a6b ), hex( 0x3fa7d6 ), hex( 0xeaf8ff ), hex( 0x02060c ), hex( 0x0c1f36 ) },//Ice
		{ hex( 0x174c3f ), hex( 0x3f9e8a ), hex( 0xd8f2e4 ), hex( 0x050c0a ), hex( 0x10261f ) },//Verdigris
		{ hex( 0x5b1a4a ), hex( 0xe0607e ), hex( 0xffe1d6 ), hex( 0x0b0409 ), hex( 0x2b0d22 ) },//Rose
	};
	static_assert( sizeof( palettes ) / sizeof( palettes[ 0 ] ) == static_cast< size_t >( Palette::Count ), "one row per palette" );
	return palettes[ std::clamp( palette, 0, static_cast< int >( Palette::Count ) - 1 ) ];
}

Rgb PaperColour()
{
	return hex( 0xf2ecdd );
}

const char* BackgroundName( int index )
{
	static const char* const names[] = { "Black", "Paper", "Gradient" };
	return names[ std::clamp( index, 0, static_cast< int >( Background::Count ) - 1 ) ];
}

const char* CompositeName( int index )
{
	static const char* const names[] = { "Over", "Reveal", "Ink Only" };
	return names[ std::clamp( index, 0, static_cast< int >( Composite::Count ) - 1 ) ];
}

int CountOptions()
{
	return 7;
}

const char* CountName( int index )
{
	static const char* const names[] = { "64k", "128k", "256k", "512k", "1M", "2M", "4M" };
	return names[ std::clamp( index, 0, CountOptions() - 1 ) ];
}

void CountGrid( int index, int& width, int& height )
{
	//256 x 256 doubling, width first: 64k, 128k ... 4M tracers.
	const int i = std::clamp( index, 0, CountOptions() - 1 );
	width       = 256 << ( ( i + 1 ) / 2 );
	height      = 256 << ( i / 2 );
}

int OptionIndex( float value, int count )
{
	return std::clamp( static_cast< int >( std::lround( value ) ), 0, count - 1 );
}

double SpeedFromParam( float v ) { return squared( v, kMaxSpeed ); }
float ParamFromSpeed( double fhPerSecond ) { return unsquared( fhPerSecond, kMaxSpeed ); }
double ScaleFromParam( float v ) { return geometric( v, 0.2, 1.0 ); }
float ParamFromScale( double fh ) { return ungeometric( fh, 0.2, 1.0 ); }
double TurbulenceFromParam( float v ) { return clamp01( v ); }
double EvolveFromParam( float v ) { return squared( v, kMaxEvolve ); }
float ParamFromEvolve( double rate ) { return unsquared( rate, kMaxEvolve ); }
double GustDecayFromParam( float v ) { return geometric( v, 0.1, 5.0 ); }
float ParamFromGustDecay( double seconds ) { return ungeometric( seconds, 0.1, 5.0 ); }
double HueFromParam( float v ) { return linear( v, 0.0, 360.0 ); }
double ExposureFromParam( float v ) { return geometric( v, 0.05, 20.0 ); }
float ParamFromExposure( double exposure ) { return ungeometric( exposure, 0.05, 20.0 ); }
double TrailFromParam( float v ) { return squared( v, kMaxTrail ); }
float ParamFromTrail( double seconds ) { return unsquared( seconds, kMaxTrail ); }
double PointSizeFromParam( float v ) { return linear( v, 1.0, 8.0 ); }
float ParamFromPointSize( double pixels ) { return unlinear( pixels, 1.0, 8.0 ); }
double GlowFromParam( float v ) { return clamp01( v ); }
double GlowRadiusFromParam( float v ) { return geometric( v, 0.002, 0.05 ); }
float ParamFromGlowRadius( double heights ) { return ungeometric( heights, 0.002, 0.05 ); }
double GrainFromParam( float v ) { return clamp01( v ); }
double MixFromParam( float v ) { return clamp01( v ); }
double ClipFlowFromParam( float v ) { return linear( v, 0.0, kMaxClipFlow ); }
float ParamFromClipFlow( double weight ) { return unlinear( weight, 0.0, kMaxClipFlow ); }
double ClipScaleFromParam( float v ) { return geometric( v, 0.008, 0.1 ); }
float ParamFromClipScale( double fh ) { return ungeometric( fh, 0.008, 0.1 ); }
double MotionPushFromParam( float v ) { return linear( v, 0.0, kMaxMotionPush ); }
float ParamFromMotionPush( double weight ) { return unlinear( weight, 0.0, kMaxMotionPush ); }
double MotionLagFromParam( float v ) { return squared( v, 2.0 ); }
float ParamFromMotionLag( double seconds ) { return unsquared( seconds, 2.0 ); }

std::string DisplayOf( unsigned int id, float v )
{
	char buffer[ 48 ] = {};
	switch( id )
	{
	case PT_SPEED: std::snprintf( buffer, sizeof( buffer ), "%.3f fh/s", SpeedFromParam( v ) ); break;
	case PT_SCALE: std::snprintf( buffer, sizeof( buffer ), "%.2f fh", ScaleFromParam( v ) ); break;
	case PT_TURBULENCE:
		std::snprintf( buffer, sizeof( buffer ), "%.1f oct, k^-%.2f", model::OctaveCount( TurbulenceFromParam( v ) ),
		               model::SpectralExponent( TurbulenceFromParam( v ) ) );
		break;
	case PT_EVOLVE: std::snprintf( buffer, sizeof( buffer ), "%.3f /s", EvolveFromParam( v ) ); break;
	case PT_GUST_DECAY: std::snprintf( buffer, sizeof( buffer ), "%.2f s", GustDecayFromParam( v ) ); break;
	case PT_HUE: std::snprintf( buffer, sizeof( buffer ), "%.0f\xC2\xB0", HueFromParam( v ) ); break;
	case PT_EXPOSURE: std::snprintf( buffer, sizeof( buffer ), "%.3f", ExposureFromParam( v ) ); break;
	case PT_TRAIL: std::snprintf( buffer, sizeof( buffer ), "%.2f s", TrailFromParam( v ) ); break;
	case PT_POINT_SIZE: std::snprintf( buffer, sizeof( buffer ), "%.1f px @1080", PointSizeFromParam( v ) ); break;
	case PT_GLOW_RADIUS: std::snprintf( buffer, sizeof( buffer ), "%.3f fh", GlowRadiusFromParam( v ) ); break;
	case PT_CLIP_SCALE: std::snprintf( buffer, sizeof( buffer ), "%.3f fh", ClipScaleFromParam( v ) ); break;
	case PT_MOTION_LAG: std::snprintf( buffer, sizeof( buffer ), "%.2f s", MotionLagFromParam( v ) ); break;
	default: return {};
	}
	return buffer;
}

} // namespace eddy
