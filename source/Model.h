#pragma once

#include <cmath>
#include <cstdint>

/**
    The flow, in double, with no GL: the reference every GPU check is held to,
    and the one place the field's numbers are decided (the plugin uploads what
    `MakeField` returns; the GLSL in Shaders.cpp evaluates the same field
    again in float, because a shader cannot call C++, and `eytest --rk4`
    holds the two together step for step).

    **Coordinates.** A tracer's state is (u, v), fractions of the frame's width
    and height, so a raster change never moves the ink. The physics is in
    FRAME HEIGHTS: x = u A, y = v, with A = width / height. The map (u, v) ->
    (x, y) is a constant scaling, so area in uv is area in the frame and a
    flow that preserves one preserves the other.

    **The field.** A stream function psi(x, y, t), and

        v = ( d psi / dy, -d psi / dx )         (frame heights a second)

    whose divergence is d2 psi / dx dy - d2 psi / dy dx = 0 identically: the
    flow is incompressible because it is a curl, whatever psi is (Bridson,
    Hourihan and Nordenstam 2007). psi is a sum of octaves of 3-D gradient
    noise N(x nx/A, y ny, z), z the noise's own time, each octave twice the
    lattice frequency of the last. The derivatives are ANALYTIC (the
    quintic-faded gradient noise is C2 and its derivative is a polynomial in
    the cell): no finite difference is taken anywhere in the plugin's flow.

    **The spectrum.** Octave k's velocity has RMS c_k = 2^( k (1 - n) / 2 )
    (relative), so the velocity power in octave band k falls as 2^( k (1-n) ):
    an energy spectrum E(k) ~ k^-n. Turbulence runs n from 3 (two-dimensional
    turbulence's enstrophy-cascade range: smooth, a few big eddies) to 5/3
    (the energy-cascade range, Kolmogorov's law: rough), and the octave count
    from 1 to 5 with it. `eytest --spectrum` measures both off the GPU field.

    **Speed** is the RMS velocity in frame heights a second, before the walls:
    each octave's weight is set from the noise's own mean-square derivative
    (`NoiseMoments`, an exact quadrature over the lattice cell), so the sum's
    RMS is Speed by construction, and `--spectrum` measures it.

    **Walls** multiply psi by Bridson's ramp of the distance to each edge, a
    product of four, so psi = 0 on the wall: the wall is a streamline and the
    normal velocity there is exactly zero. **Wrap** instead tiles the lattice
    to the frame (integer cells across and up), so the field is periodic and
    ink leaving one edge enters the opposite one.
*/
namespace eddy::model
{
constexpr double kPi = 3.14159265358979323846;

/// The fixed model-time sub-step: one RK4 step every 1/120 s of wall time.
/// Arena on this Mac renders at ~120 fps, so a frame is one step. Stability,
/// derived in `--offline`: h |grad v|_F stays under 0.6 at the most violent
/// settings (RK4's real-axis limit is 2.785).
constexpr double kStep = 1.0 / 120.0;
constexpr int kMaxOctaves = 5;
/// The sub-step rule: the largest |grad v| over a field is at most kPeak
/// times its gradient scale (FieldSetup::gradScale; measured in --offline
/// over the controls' whole range), and a sub-step keeps h |grad v| under
/// kStepGradient.
constexpr double kPeak         = 4.0;
constexpr double kStepGradient = 1.0;
/// The noise's time lattice wraps every 256 cells (the hash takes z & 255):
/// the CPU reduces each octave's time modulo this in double, the GPU adds a
/// pass's few steps in float.
constexpr double kTimePeriod = 256.0;

/// One octave: lattice cells across the frame (nx) and up it (ny), the wrap
/// periods (0: none), psi's amplitude (frame heights squared a second), the
/// noise time's rate relative to Evolve, and the hash salt.
struct Octave
{
	double nx = 1.0, ny = 1.0;
	int periodX = 0, periodY = 0;
	double weight   = 0.0;
	double timeRate = 1.0;
	uint32_t salt   = 0;
};

enum class VelocityModel
{
	Curl = 0,    ///< the model: v = curl psi, analytic
	Gradient,    ///< --negative: v = grad psi (compressible)
	Differenced, ///< --negative: curl by central differences of psi, a coarse step
};

/// Everything the field needs, fixed for a pass.
struct FieldSetup
{
	int octaves = 1;
	Octave oct[ kMaxOctaves ];
	double aspect  = 16.0 / 9.0;
	bool walls     = true;
	double ramp    = 0.1;  ///< the walls' ramp width, frame heights
	double rms     = 0.0;  ///< the noise velocity's RMS this field was built for (Speed x the gust)
	double vortRms = 0.0;  ///< the noise vorticity's RMS (for Colour By Vorticity), = the RMS of |grad v|_F
	/// RK4 sub-steps a step: enough that h / substeps times the field's
	/// largest velocity gradient stays under kStepGradient (`--offline`).
	int substeps   = 1;
	/// The velocity gradient's scale, /s: the RMS of |grad v|_F away from the
	/// walls (vortRms), plus in Walls what the ramp adds -- psi W'' and
	/// 2 grad psi W', at the ramp's largest |R''| = 2.89 and |R'| = 15/8.
	double gradScale = 0.0;
	VelocityModel velocity = VelocityModel::Curl;
	double fdStep  = 0.0;  ///< Differenced: the step, frame heights
	bool noRamp    = false;///< --negative: Walls without the ramp
};

/// The controls a field is made from, in model units.
struct FieldControls
{
	double speed      = 0.08; ///< RMS, frame heights a second
	double scale      = 0.5;  ///< the largest eddy, frame heights
	double turbulence = 0.5;  ///< 0..1
	double aspect     = 16.0 / 9.0;
	bool walls        = true;
	double gust       = 0.0;  ///< 0..1, the gust's level now
};

/// Turbulence's two halves: the octave count (1 to 5, the top one faded in)
/// and the spectral exponent n (3 to 5/3).
double OctaveCount( double turbulence );
double SpectralExponent( double turbulence );
/// A gust multiplies Speed by 1 + kGustSpeed g and octave k's weight by
/// 1 + g k / 4 (the top octave doubles), renormalised so the RMS is exactly
/// Speed (1 + kGustSpeed g).
constexpr double kGustSpeed = 2.0;
/// The wall's ramp width for an eddy scale.
double RampWidth( double scale );
/// The lattice of octave 0: real cells in Walls, whole cells in Wrap (Scale
/// snaps to the nearest eddy that tiles the frame).
void BaseLattice( double scale, double aspect, bool walls, double& nx, double& ny );

FieldSetup MakeField( const FieldControls& c );

/// The unit noise's moments, exact (Gauss-Legendre over the cell, expectation
/// over the 12 gradients): E[ N_x^2 ] (= E[ N_y^2 ]) and E[ (N_xx + N_yy)^2 ].
struct Moments
{
	double slope2  = 0.0;
	double lap2    = 0.0;
	double value2  = 0.0;
};
const Moments& NoiseMoments();

//---------------------------------------------------------------------------
// The noise. Templated so the reference can run in float as well as double.
//---------------------------------------------------------------------------
inline uint32_t Pcg( uint32_t v )
{
	const uint32_t state = v * 747796405u + 2891336453u;
	const uint32_t word  = ( ( state >> ( ( state >> 28u ) + 4u ) ) ^ state ) * 277803737u;
	return ( word >> 22u ) ^ word;
}

/// Perlin's twelve cube-edge gradients, by hash.
inline void Gradient12( uint32_t h, double g[ 3 ] )
{
	static const signed char table[ 12 ][ 3 ] = { { 1, 1, 0 },  { -1, 1, 0 },  { 1, -1, 0 },  { -1, -1, 0 },
		                                          { 1, 0, 1 },  { -1, 0, 1 },  { 1, 0, -1 },  { -1, 0, -1 },
		                                          { 0, 1, 1 },  { 0, -1, 1 },  { 0, 1, -1 },  { 0, -1, -1 } };
	const signed char* t = table[ h % 12u ];
	g[ 0 ] = t[ 0 ];
	g[ 1 ] = t[ 1 ];
	g[ 2 ] = t[ 2 ];
}

inline int WrapIndex( int i, int period )
{
	if( period <= 0 )
		return i;
	const int m = i % period;
	return m < 0 ? m + period : m;
}

/// psi, d psi / dpx, d psi / dpy and the Laplacian in (px, py), in lattice
/// units. T is the arithmetic (double for the reference, float to mimic the
/// GPU's).
template< typename T >
struct NoiseSample
{
	T value = 0, dx = 0, dy = 0, lap = 0;
};

template< typename T >
NoiseSample< T > Noise( T px, T py, T pz, int periodX, int periodY, uint32_t salt )
{
	const T fx0 = std::floor( px ), fy0 = std::floor( py ), fz0 = std::floor( pz );
	const T f[ 3 ] = { px - fx0, py - fy0, pz - fz0 };
	const int ix = static_cast< int >( fx0 ), iy = static_cast< int >( fy0 ), iz = static_cast< int >( fz0 );
	T s[ 3 ][ 2 ], ds[ 3 ][ 2 ], dds[ 3 ][ 2 ];
	for( int a = 0; a < 3; ++a )
	{
		const T t   = f[ a ];
		const T fd  = t * t * t * ( t * ( t * T( 6 ) - T( 15 ) ) + T( 10 ) );
		const T dfd = T( 30 ) * t * t * ( t * ( t - T( 2 ) ) + T( 1 ) );
		const T ddf = T( 60 ) * t * ( T( 2 ) * t * t - T( 3 ) * t + T( 1 ) );
		s[ a ][ 0 ]   = T( 1 ) - fd;
		s[ a ][ 1 ]   = fd;
		ds[ a ][ 0 ]  = -dfd;
		ds[ a ][ 1 ]  = dfd;
		dds[ a ][ 0 ] = -ddf;
		dds[ a ][ 1 ] = ddf;
	}
	const int x[ 2 ] = { WrapIndex( ix, periodX ), WrapIndex( ix + 1, periodX ) };
	const int y[ 2 ] = { WrapIndex( iy, periodY ), WrapIndex( iy + 1, periodY ) };
	const uint32_t z[ 2 ] = { static_cast< uint32_t >( iz ) & 255u, static_cast< uint32_t >( iz + 1 ) & 255u };
	NoiseSample< T > out;
	for( int c = 0; c < 8; ++c )
	{
		const int ox = c & 1, oy = ( c >> 1 ) & 1, oz = ( c >> 2 ) & 1;
		const uint32_t h = Pcg( static_cast< uint32_t >( x[ ox ] ) + Pcg( static_cast< uint32_t >( y[ oy ] ) + Pcg( z[ oz ] + salt ) ) );
		double gd[ 3 ];
		Gradient12( h, gd );
		const T g[ 3 ] = { T( gd[ 0 ] ), T( gd[ 1 ] ), T( gd[ 2 ] ) };
		const T d[ 3 ] = { f[ 0 ] - T( ox ), f[ 1 ] - T( oy ), f[ 2 ] - T( oz ) };
		const T dot    = g[ 0 ] * d[ 0 ] + g[ 1 ] * d[ 1 ] + g[ 2 ] * d[ 2 ];
		const T w      = s[ 0 ][ ox ] * s[ 1 ][ oy ] * s[ 2 ][ oz ];
		const T wx     = ds[ 0 ][ ox ] * s[ 1 ][ oy ] * s[ 2 ][ oz ];
		const T wy     = s[ 0 ][ ox ] * ds[ 1 ][ oy ] * s[ 2 ][ oz ];
		const T wxx    = dds[ 0 ][ ox ] * s[ 1 ][ oy ] * s[ 2 ][ oz ];
		const T wyy    = s[ 0 ][ ox ] * dds[ 1 ][ oy ] * s[ 2 ][ oz ];
		out.value += w * dot;
		out.dx += wx * dot + w * g[ 0 ];
		out.dy += wy * dot + w * g[ 1 ];
		out.lap += ( wxx + wyy ) * dot + T( 2 ) * ( wx * g[ 0 ] + wy * g[ 1 ] );
	}
	return out;
}

/// Bridson's ramp, odd, 1 past 1: 15/8 s - 10/8 s^3 + 3/8 s^5. R(0) = 0,
/// R'(1) = R''(1) = 0, so psi is untouched a ramp width from the wall.
template< typename T >
void Ramp( T s, T& r, T& dr, T& ddr )
{
	if( s >= T( 1 ) )
	{
		r = T( 1 );
		dr = ddr = T( 0 );
		return;
	}
	if( s <= T( -1 ) )
	{
		r = T( -1 );
		dr = ddr = T( 0 );
		return;
	}
	const T s2 = s * s;
	r          = s * ( T( 15.0 / 8.0 ) + s2 * ( T( -10.0 / 8.0 ) + s2 * T( 3.0 / 8.0 ) ) );
	dr         = T( 15.0 / 8.0 ) + s2 * ( T( -30.0 / 8.0 ) + s2 * T( 15.0 / 8.0 ) );
	ddr        = s * ( T( -60.0 / 8.0 ) + s2 * T( 60.0 / 8.0 ) );
}

/// The walls' factor W(x, y) and its derivatives, frame heights.
template< typename T >
void WallFactor( T x, T y, T aspect, T width, T& w, T& wx, T& wy, T& lap )
{
	T a, da, dda, b, db, ddb, c, dc, ddc, d, dd, ddd;
	Ramp( x / width, a, da, dda );
	Ramp( ( aspect - x ) / width, b, db, ddb );
	Ramp( y / width, c, dc, ddc );
	Ramp( ( T( 1 ) - y ) / width, d, dd, ddd );
	const T X = a * b, Y = c * d;
	const T Xx  = ( da * b - a * db ) / width;
	const T Yy  = ( dc * d - c * dd ) / width;
	const T Xxx = ( dda * b - T( 2 ) * da * db + a * ddb ) / ( width * width );
	const T Yyy = ( ddc * d - T( 2 ) * dc * dd + c * ddd ) / ( width * width );
	w   = X * Y;
	wx  = Xx * Y;
	wy  = X * Yy;
	lap = Xxx * Y + X * Yyy;
}

/// psi of the noise and its derivatives in FRAME HEIGHTS, at (u, v), with
/// octave k at noise time z[ k ].
template< typename T >
NoiseSample< T > NoisePsi( const FieldSetup& f, T u, T v, const T* z )
{
	NoiseSample< T > sum;
	const T aspect = T( f.aspect );
	for( int k = 0; k < f.octaves; ++k )
	{
		const Octave& o = f.oct[ k ];
		const T sx = T( o.nx ) / aspect, sy = T( o.ny );
		const NoiseSample< T > n = Noise< T >( u * T( o.nx ), v * T( o.ny ), z[ k ], o.periodX, o.periodY, o.salt );
		const T w = T( o.weight );
		sum.value += w * n.value;
		sum.dx += w * sx * n.dx;
		sum.dy += w * sy * n.dy;
		//The lattice is anisotropic by sx / sy (nearly 1): the Laplacian
		//below is exact only where sx = sy. It colours Vorticity and nothing
		//else, and the GPU makes the same approximation.
		sum.lap += w * sx * sy * n.lap;
	}
	return sum;
}

/// The stream function the tracers follow, frame heights: the noise (with
/// the walls' ramp in Walls) plus, in the Over, the clip's psi `clip`
/// (value, d/dx, d/dy), which is always ramped (so it is 0 on every edge and
/// continuous across Wrap's seam).
template< typename T >
NoiseSample< T > TotalPsi( const FieldSetup& f, T u, T v, const T* z, const T* clip = nullptr )
{
	NoiseSample< T > n = NoisePsi( f, u, v, z );
	T w = T( 1 ), wx = T( 0 ), wy = T( 0 ), wl = T( 0 );
	const T x = u * T( f.aspect ), y = v;
	WallFactor< T >( x, y, T( f.aspect ), T( f.ramp ), w, wx, wy, wl );
	NoiseSample< T > out;
	if( f.walls && !f.noRamp )
	{
		out.value = w * n.value;
		out.dx    = w * n.dx + n.value * wx;
		out.dy    = w * n.dy + n.value * wy;
		out.lap   = w * n.lap + T( 2 ) * ( wx * n.dx + wy * n.dy ) + n.value * wl;
	}
	else
		out = n;
	if( clip )
	{
		out.value += w * clip[ 0 ];
		out.dx += w * clip[ 1 ] + clip[ 0 ] * wx;
		out.dy += w * clip[ 2 ] + clip[ 0 ] * wy;
	}
	return out;
}

/// du/dt and dv/dt (uv a second) from psi's derivatives.
template< typename T >
void UvRate( const FieldSetup& f, const NoiseSample< T >& p, T& du, T& dv )
{
	const T aspect = T( f.aspect );
	if( f.velocity == VelocityModel::Gradient )
	{
		du = p.dx / aspect;
		dv = p.dy;
	}
	else
	{
		du = p.dy / aspect;
		dv = -p.dx;
	}
}

/// The velocity the plugin integrates, in uv a second, at noise times z.
template< typename T >
void Velocity( const FieldSetup& f, T u, T v, const T* z, T& du, T& dv )
{
	if( f.velocity == VelocityModel::Differenced )
	{
		const T hx = T( f.fdStep ) / T( f.aspect ), hy = T( f.fdStep );
		const T up = TotalPsi( f, u, v + hy, z ).value, dn = TotalPsi( f, u, v - hy, z ).value;
		const T rt = TotalPsi( f, u + hx, v, z ).value, lt = TotalPsi( f, u - hx, v, z ).value;
		du = ( up - dn ) / ( T( 2 ) * T( f.fdStep ) ) / T( f.aspect );
		dv = -( rt - lt ) / ( T( 2 ) * T( f.fdStep ) );
		return;
	}
	UvRate( f, TotalPsi( f, u, v, z ), du, dv );
}

/// The noise times of every octave at field time `fieldTime` (Evolve-seconds),
/// reduced modulo the lattice's period.
void OctaveTimes( const FieldSetup& f, double fieldTime, double z[ kMaxOctaves ] );

/// One step of h, uv: `f.substeps` RK4 sub-steps of h / substeps, the
/// field's time running from z0 at rate dz (noise time a step, per octave),
/// as the GPU does it (each sub-step's times from z0 + dz q / substeps).
/// Wrap folds the result into [0, 1).
template< typename T >
void Rk4( const FieldSetup& f, const T z0[ kMaxOctaves ], const T dz[ kMaxOctaves ], T h, T& u, T& v, bool euler = false )
{
	const int n    = f.substeps < 1 ? 1 : f.substeps;
	const T inv    = T( 1 ) / T( n );
	const T hs     = h * inv;
	for( int q = 0; q < n; ++q )
	{
		const T s = T( q ) * inv;
		T za[ kMaxOctaves ], zh[ kMaxOctaves ], z1[ kMaxOctaves ];
		for( int k = 0; k < kMaxOctaves; ++k )
		{
			za[ k ] = z0[ k ] + dz[ k ] * s;
			zh[ k ] = z0[ k ] + dz[ k ] * ( s + T( 0.5 ) * inv );
			z1[ k ] = z0[ k ] + dz[ k ] * ( s + inv );
		}
		T a1, b1, a2, b2, a3, b3, a4, b4;
		Velocity( f, u, v, za, a1, b1 );
		if( euler )
		{
			u += hs * a1;
			v += hs * b1;
		}
		else
		{
			const T hh = T( 0.5 ) * hs;
			Velocity( f, u + hh * a1, v + hh * b1, zh, a2, b2 );
			Velocity( f, u + hh * a2, v + hh * b2, zh, a3, b3 );
			Velocity( f, u + hs * a3, v + hs * b3, z1, a4, b4 );
			const T sixth = hs / T( 6 );
			u += sixth * ( a1 + T( 2 ) * a2 + T( 2 ) * a3 + a4 );
			v += sixth * ( b1 + T( 2 ) * b2 + T( 2 ) * b3 + b4 );
		}
		if( !f.walls )
		{
			u -= std::floor( u );
			v -= std::floor( v );
		}
	}
}

//---------------------------------------------------------------------------
// The ink's seeds.
//---------------------------------------------------------------------------
enum class Seed
{
	Wash = 0,///< uniform, stratified; coloured top to bottom
	Bands,   ///< the same tracers, in twelve horizontal stripes of the palette
	Drops,   ///< seven round drops, each in rings of the palette
	Centre,  ///< one drop in the middle, in rings
	Count
};

/// A drop: centre in uv, radius in frame heights, its rings.
struct Drop
{
	double u, v, radius;
	int rings;
};
int DropCount( Seed seed );
/// The share of a frame of `aspect` the seed's ink covers as it is laid (1
/// for Wash and Bands): the splat gain is divided by it, so ink is at density
/// 1 where it was laid and, the flow being incompressible, stays there.
double SeedShare( Seed seed, double aspect );
Drop DropAt( Seed seed, int index );
constexpr int kBands = 12;

/// The palette coordinate (0, 0.5 or 1 for the striped seeds, 0..1 for
/// Wash) of a tracer that started at (u, v) under `seed`, on a frame of
/// `aspect`.
double OriginT( Seed seed, double u, double v, double aspect );

//---------------------------------------------------------------------------
// Time.
//---------------------------------------------------------------------------
struct StepPlan
{
	int steps       = 0;
	long long dropped = 0;
};
/// Steps owed accumulate in double (1/h a second); the whole part is taken,
/// at most `cap` a frame, the rest dropped (a stalled host runs slow, it
/// does not stall again catching up).
StepPlan PlanSteps( double& owed, double seconds, int cap );

} // namespace eddy::model
