#include "Model.h"

#include <algorithm>
#include <cmath>

namespace eddy::model
{
double OctaveCount( double turbulence )
{
	return 1.0 + 4.0 * std::clamp( turbulence, 0.0, 1.0 );
}

double SpectralExponent( double turbulence )
{
	return 3.0 - ( 4.0 / 3.0 ) * std::clamp( turbulence, 0.0, 1.0 );
}

double RampWidth( double scale )
{
	return std::clamp( 0.3 * scale, 0.04, 0.15 );
}

void BaseLattice( double scale, double aspect, bool walls, double& nx, double& ny )
{
	if( walls )
	{
		ny = 1.0 / scale;
		nx = aspect / scale;
		return;
	}
	//Whole cells, two at least: a period of one cell would hand both corners
	//of a cell the same gradient and change the noise's statistics.
	ny = std::max( 2.0, std::round( 1.0 / scale ) );
	nx = std::max( 2.0, std::round( aspect * ny ) );
}

const Moments& NoiseMoments()
{
	static const Moments moments = [] {
		//Eight-point Gauss-Legendre on [0, 1] per axis: exact for polynomials
		//of degree 15, and every integrand below is a polynomial of degree at
		//most 12 in each coordinate (the quintic fade, its derivatives,
		//squared, times |d|^2). The expectation over the twelve gradients is
		//E[ g g^T ] = 2/3 I, and independent corners' cross terms vanish.
		static const double x[ 8 ] = { 0.0198550717512319, 0.1016667612931866, 0.2372337950418355, 0.4082826787521751,
			                            0.5917173212478249, 0.7627662049581645, 0.8983332387068134, 0.9801449282487681 };
		static const double w[ 8 ] = { 0.0506142681451881, 0.1111905172266872, 0.1568533229389436, 0.1813418916891810,
			                            0.1813418916891810, 0.1568533229389436, 0.1111905172266872, 0.0506142681451881 };
		Moments m;
		for( int i = 0; i < 8; ++i )
			for( int j = 0; j < 8; ++j )
				for( int l = 0; l < 8; ++l )
				{
					const double f[ 3 ] = { x[ i ], x[ j ], x[ l ] };
					const double weight = w[ i ] * w[ j ] * w[ l ];
					double s[ 3 ][ 2 ], ds[ 3 ][ 2 ], dds[ 3 ][ 2 ];
					for( int a = 0; a < 3; ++a )
					{
						const double t = f[ a ];
						const double fd = t * t * t * ( t * ( t * 6.0 - 15.0 ) + 10.0 );
						const double dfd = 30.0 * t * t * ( t * ( t - 2.0 ) + 1.0 );
						const double ddf = 60.0 * t * ( 2.0 * t * t - 3.0 * t + 1.0 );
						s[ a ][ 0 ] = 1.0 - fd;
						s[ a ][ 1 ] = fd;
						ds[ a ][ 0 ] = -dfd;
						ds[ a ][ 1 ] = dfd;
						dds[ a ][ 0 ] = -ddf;
						dds[ a ][ 1 ] = ddf;
					}
					for( int c = 0; c < 8; ++c )
					{
						const int ox = c & 1, oy = ( c >> 1 ) & 1, oz = ( c >> 2 ) & 1;
						const double d[ 3 ] = { f[ 0 ] - ox, f[ 1 ] - oy, f[ 2 ] - oz };
						const double d2  = d[ 0 ] * d[ 0 ] + d[ 1 ] * d[ 1 ] + d[ 2 ] * d[ 2 ];
						const double W   = s[ 0 ][ ox ] * s[ 1 ][ oy ] * s[ 2 ][ oz ];
						const double Wx  = ds[ 0 ][ ox ] * s[ 1 ][ oy ] * s[ 2 ][ oz ];
						const double Wy  = s[ 0 ][ ox ] * ds[ 1 ][ oy ] * s[ 2 ][ oz ];
						const double Wxx = dds[ 0 ][ ox ] * s[ 1 ][ oy ] * s[ 2 ][ oz ];
						const double Wyy = s[ 0 ][ ox ] * dds[ 1 ][ oy ] * s[ 2 ][ oz ];
						m.value2 += weight * ( 2.0 / 3.0 ) * W * W * d2;
						m.slope2 += weight * ( 2.0 / 3.0 ) * ( Wx * Wx * d2 + 2.0 * Wx * W * d[ 0 ] + W * W );
						const double L = Wxx + Wyy;
						const double b[ 3 ] = { L * d[ 0 ] + 2.0 * Wx, L * d[ 1 ] + 2.0 * Wy, L * d[ 2 ] };
						m.lap2 += weight * ( 2.0 / 3.0 ) * ( b[ 0 ] * b[ 0 ] + b[ 1 ] * b[ 1 ] + b[ 2 ] * b[ 2 ] );
					}
				}
		return m;
	}();
	return moments;
}

FieldSetup MakeField( const FieldControls& c )
{
	FieldSetup f;
	f.aspect = c.aspect;
	f.walls  = c.walls;
	f.ramp   = RampWidth( c.scale );
	const double count = OctaveCount( c.turbulence );
	const double n     = SpectralExponent( c.turbulence );
	f.octaves          = std::clamp( static_cast< int >( std::ceil( count - 1.0e-9 ) ), 1, kMaxOctaves );
	double nx0 = 1.0, ny0 = 1.0;
	BaseLattice( c.scale, c.aspect, c.walls, nx0, ny0 );
	const Moments& m = NoiseMoments();
	const double gust = std::clamp( c.gust, 0.0, 1.0 );
	double sum = 0.0, vort = 0.0, psi2 = 0.0;
	double amp[ kMaxOctaves ] = {};
	for( int k = 0; k < f.octaves; ++k )
	{
		Octave& o    = f.oct[ k ];
		const double scaleK = std::ldexp( 1.0, k );
		o.nx         = nx0 * scaleK;
		o.ny         = ny0 * scaleK;
		o.periodX    = c.walls ? 0 : static_cast< int >( std::lround( o.nx ) );
		o.periodY    = c.walls ? 0 : static_cast< int >( std::lround( o.ny ) );
		o.timeRate   = std::pow( 1.5, k );
		o.salt       = 0x9e3779b9u * static_cast< uint32_t >( k + 1 );
		//Octave k's velocity RMS, relative: 2^( k (1 - n) / 2 ); the top
		//octave faded in by Turbulence's fraction; a gust tilts toward the
		//top. Its weight is that over the RMS velocity of a unit octave.
		const double fade  = std::clamp( count - k, 0.0, 1.0 );
		const double c_k   = std::pow( 2.0, k * ( 1.0 - n ) / 2.0 ) * fade * ( 1.0 + gust * k / 4.0 );
		const double sx    = o.nx / c.aspect, sy = o.ny;
		const double unit  = std::sqrt( m.slope2 * ( sx * sx + sy * sy ) );
		amp[ k ]           = c_k / unit;
		sum += c_k * c_k;
	}
	const double rms = std::max( 0.0, c.speed ) * ( 1.0 + kGustSpeed * gust );
	const double C   = sum > 0.0 ? rms / std::sqrt( sum ) : 0.0;
	for( int k = 0; k < f.octaves; ++k )
	{
		f.oct[ k ].weight = C * amp[ k ];
		const double sx = f.oct[ k ].nx / c.aspect, sy = f.oct[ k ].ny;
		vort += f.oct[ k ].weight * f.oct[ k ].weight * m.lap2 * sx * sx * sy * sy;
		psi2 += f.oct[ k ].weight * f.oct[ k ].weight * m.value2;
	}
	f.rms      = rms;
	f.vortRms  = std::sqrt( vort );
	f.gradScale = f.vortRms;
	if( f.walls )
		f.gradScale += 2.89 * std::sqrt( psi2 ) / ( f.ramp * f.ramp ) + 2.0 * 1.875 * rms / f.ramp;
	f.substeps = std::clamp( static_cast< int >( std::ceil( kStep * kPeak * f.gradScale / kStepGradient - 1.0e-9 ) ), 1, 8 );
	return f;
}

void OctaveTimes( const FieldSetup& f, double fieldTime, double z[ kMaxOctaves ] )
{
	for( int k = 0; k < kMaxOctaves; ++k )
	{
		const double rate = k < f.octaves ? f.oct[ k ].timeRate : std::pow( 1.5, k );
		const double t    = std::fmod( rate * fieldTime, kTimePeriod );
		z[ k ]            = t < 0.0 ? t + kTimePeriod : t;
	}
}

//---------------------------------------------------------------------------
// Seeds.
//---------------------------------------------------------------------------
int DropCount( Seed seed )
{
	return seed == Seed::Drops ? 7 : ( seed == Seed::Centre ? 1 : 0 );
}

Drop DropAt( Seed seed, int index )
{
	//Laid out by hand on a 16:9 frame (centres as fractions of it, radii in
	//frame heights), none touching: a marbler's first drops, of different
	//sizes. On a squarer frame they come closer and may overlap; the colour
	//goes to the nearest.
	static const Drop drops[ 7 ] = {
		{ 0.32 / ( 16.0 / 9.0 ), 0.70, 0.14, 3 }, { 0.75 / ( 16.0 / 9.0 ), 0.33, 0.17, 3 }, { 1.24 / ( 16.0 / 9.0 ), 0.66, 0.15, 3 },
		{ 1.55 / ( 16.0 / 9.0 ), 0.26, 0.10, 2 }, { 0.98 / ( 16.0 / 9.0 ), 0.84, 0.08, 2 }, { 0.18 / ( 16.0 / 9.0 ), 0.25, 0.10, 2 },
		{ 1.62 / ( 16.0 / 9.0 ), 0.82, 0.07, 2 },
	};
	static const Drop centre = { 0.5, 0.5, 0.33, 6 };
	if( seed == Seed::Centre )
		return centre;
	return drops[ std::clamp( index, 0, 6 ) ];
}

double SeedShare( Seed seed, double aspect )
{
	if( DropCount( seed ) == 0 )
		return 1.0;
	double area = 0.0;
	for( int i = 0; i < DropCount( seed ); ++i )
		area += kPi * DropAt( seed, i ).radius * DropAt( seed, i ).radius;
	return std::min( 1.0, area / aspect );
}

double OriginT( Seed seed, double u, double v, double aspect )
{
	switch( seed )
	{
	case Seed::Wash: return std::clamp( v, 0.0, 1.0 );
	case Seed::Bands:
	{
		const int band = std::clamp( static_cast< int >( std::floor( v * kBands ) ), 0, kBands - 1 );
		return 0.5 * ( band % 3 );
	}
	default:
	{
		int best = 0;
		double bestR = 1.0e30;
		for( int i = 0; i < DropCount( seed ); ++i )
		{
			const Drop d = DropAt( seed, i );
			const double dx = ( u - d.u ) * aspect, dy = v - d.v;
			const double r  = std::sqrt( dx * dx + dy * dy ) / d.radius;
			if( r < bestR )
			{
				bestR = r;
				best  = i;
			}
		}
		const Drop d   = DropAt( seed, best );
		const int ring = std::clamp( static_cast< int >( std::floor( bestR * d.rings ) ), 0, d.rings - 1 );
		return 0.5 * ( ( best + ring ) % 3 );
	}
	}
}

StepPlan PlanSteps( double& owed, double seconds, int cap )
{
	StepPlan plan;
	if( seconds <= 0.0 )
		return plan;
	owed += seconds / kStep;
	const double whole = std::floor( owed );
	owed -= whole;
	const long long wanted = static_cast< long long >( whole );
	plan.steps             = static_cast< int >( std::min< long long >( wanted, cap ) );
	plan.dropped           = wanted - plan.steps;
	return plan;
}

} // namespace eddy::model
