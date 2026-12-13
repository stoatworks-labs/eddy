#include "Shaders.h"

namespace eddy::shaders
{
const char* const kVersion = "#version 410 core\n";

const char* const kOverDefine = "#define EDDY_OVER 1\n";

const char* const kQuadVertex = R"(
layout( location = 0 ) in vec4 vPosition;
layout( location = 1 ) in vec2 vUV;
out vec2 uv;
void main()
{
	gl_Position = vPosition;
	uv          = vUV;
}
)";

//===========================================================================
// Integer hashing (the PCG output mix): exact in 32 bits on any GPU, never
// fract( sin( ... ) ). The same function as model::Pcg.
//===========================================================================
const char* const kHash = R"(
uint pcg( uint v )
{
	uint state = v * 747796405u + 2891336453u;
	uint word  = ( ( state >> ( ( state >> 28u ) + 4u ) ) ^ state ) * 277803737u;
	return ( word >> 22u ) ^ word;
}

float hash01( uint index, uint salt )
{
	return float( pcg( index + pcg( salt ) ) ) * ( 1.0 / 4294967296.0 );
}
)";

//===========================================================================
// Gradient noise in 3-D (x, y and the noise's time), quintic-faded, with its
// derivatives in x and y and its x-y Laplacian, all ANALYTIC: model::Noise's
// arithmetic, corner for corner. A lattice index wraps by its period when
// one is given (Wrap tiles the frame); time wraps every 256 cells. GLSL's %
// is undefined for a negative operand, so the wrap goes through floor.
//===========================================================================
const char* const kNoise = R"(
const vec3 kGrad[ 12 ] = vec3[ 12 ]( vec3( 1, 1, 0 ), vec3( -1, 1, 0 ), vec3( 1, -1, 0 ), vec3( -1, -1, 0 ),
                                     vec3( 1, 0, 1 ), vec3( -1, 0, 1 ), vec3( 1, 0, -1 ), vec3( -1, 0, -1 ),
                                     vec3( 0, 1, 1 ), vec3( 0, -1, 1 ), vec3( 0, 1, -1 ), vec3( 0, -1, -1 ) );

int wrapIndex( int i, int period )
{
	if( period <= 0 )
		return i;
	return i - period * int( floor( float( i ) / float( period ) ) );
}

//( value, d/dx, d/dy, d2/dx2 + d2/dy2 ), lattice units.
vec4 gradNoise( vec3 p, ivec2 period, uint salt, bool wantLap )
{
	vec3 cell = floor( p );
	vec3 f    = p - cell;
	ivec3 c   = ivec3( cell );
	vec3 fd   = f * f * f * ( f * ( f * 6.0 - 15.0 ) + 10.0 );
	vec3 dfd  = 30.0 * f * f * ( f * ( f - 2.0 ) + 1.0 );
	vec3 ddf  = 60.0 * f * ( 2.0 * f * f - 3.0 * f + 1.0 );
	int x0 = wrapIndex( c.x, period.x ), x1 = wrapIndex( c.x + 1, period.x );
	int y0 = wrapIndex( c.y, period.y ), y1 = wrapIndex( c.y + 1, period.y );
	uint hz0 = pcg( ( uint( c.z ) & 255u ) + salt ), hz1 = pcg( ( uint( c.z + 1 ) & 255u ) + salt );
	uint hy[ 4 ] = uint[ 4 ]( pcg( uint( y0 ) + hz0 ), pcg( uint( y1 ) + hz0 ), pcg( uint( y0 ) + hz1 ), pcg( uint( y1 ) + hz1 ) );
	vec4 sum = vec4( 0.0 );
	for( int k = 0; k < 8; ++k )
	{
		int ox = k & 1, oy = ( k >> 1 ) & 1, oz = ( k >> 2 ) & 1;
		uint h  = pcg( uint( ox == 0 ? x0 : x1 ) + hy[ oy + 2 * oz ] );
		vec3 g  = kGrad[ int( h % 12u ) ];
		vec3 d  = f - vec3( float( ox ), float( oy ), float( oz ) );
		float dt = g.x * d.x + g.y * d.y + g.z * d.z;
		float sx  = ox == 0 ? 1.0 - fd.x : fd.x;
		float sy  = oy == 0 ? 1.0 - fd.y : fd.y;
		float sz  = oz == 0 ? 1.0 - fd.z : fd.z;
		float dsx = ox == 0 ? -dfd.x : dfd.x;
		float dsy = oy == 0 ? -dfd.y : dfd.y;
		float w   = sx * sy * sz;
		float wx  = dsx * sy * sz;
		float wy  = sx * dsy * sz;
		sum.x += w * dt;
		sum.y += wx * dt + w * g.x;
		sum.z += wy * dt + w * g.y;
		if( wantLap )
		{
			float wxx = ( ox == 0 ? -ddf.x : ddf.x ) * sy * sz;
			float wyy = sx * ( oy == 0 ? -ddf.y : ddf.y ) * sz;
			sum.w += ( wxx + wyy ) * dt + 2.0 * ( wx * g.x + wy * g.y );
		}
	}
	return sum;
}
)";

//===========================================================================
// The field: psi, a sum of octaves, and the velocity as its curl, in
// model::TotalPsi's and model::Velocity's arithmetic. Octave k's noise time
// is OctZ[ k ] + OctDZ[ k ] s, s in steps from the pass's start (the CPU
// reduces OctZ modulo the lattice's period in double). In the Over, the
// clip's psi is added: the bilinear interpolant of a grid (ClipPsi.g), whose
// curl is divergence-free inside every cell and whose normal flux is
// continuous across every cell edge; it is always ramped to zero at the
// frame's edges.
//
// VelocityModel 1 and 2 are the --negative models: the gradient of psi, and
// a curl by central differences of psi with a coarse step.
//===========================================================================
const char* const kField = R"(
uniform int Octaves;
uniform vec2 OctN[ 5 ];
uniform ivec2 OctPeriod[ 5 ];
uniform float OctWeight[ 5 ];
uniform uint OctSalt[ 5 ];
uniform float OctZ[ 5 ];
uniform float OctDZ[ 5 ];
uniform float Aspect;
uniform int Walls;          //the noise ramped to zero at the walls
uniform float RampWidth;
uniform int VelocityModel;  //0 curl, 1 gradient, 2 differenced, 3 the clip's gradient
uniform float FdStep;
#ifdef EDDY_OVER
uniform sampler2D ClipPsi;
uniform ivec2 ClipGrid;
uniform int ClipOn;
#endif

vec4 noisePsi( vec2 p, float s, bool wantLap )
{
	vec4 sum = vec4( 0.0 );
	for( int k = 0; k < Octaves; ++k )
	{
		vec2 n  = OctN[ k ];
		vec4 g  = gradNoise( vec3( p.x * n.x, p.y * n.y, OctZ[ k ] + OctDZ[ k ] * s ), OctPeriod[ k ], OctSalt[ k ], wantLap );
		float w = OctWeight[ k ];
		float sx = n.x / Aspect, sy = n.y;
		sum.x += w * g.x;
		sum.y += w * sx * g.y;
		sum.z += w * sy * g.z;
		sum.w += w * sx * sy * g.w;
	}
	return sum;
}

//Bridson's ramp: ( r, r', r'' ).
vec3 ramp( float s )
{
	if( s >= 1.0 )
		return vec3( 1.0, 0.0, 0.0 );
	if( s <= -1.0 )
		return vec3( -1.0, 0.0, 0.0 );
	float s2 = s * s;
	return vec3( s * ( 15.0 / 8.0 + s2 * ( -10.0 / 8.0 + s2 * ( 3.0 / 8.0 ) ) ), 15.0 / 8.0 + s2 * ( -30.0 / 8.0 + s2 * ( 15.0 / 8.0 ) ),
	             s * ( -60.0 / 8.0 + s2 * ( 60.0 / 8.0 ) ) );
}

//The walls' factor: ( W, dW/dx, dW/dy, lap W ), frame heights.
vec4 wallFactor( vec2 xy )
{
	vec3 a = ramp( xy.x / RampWidth ), b = ramp( ( Aspect - xy.x ) / RampWidth );
	vec3 c = ramp( xy.y / RampWidth ), d = ramp( ( 1.0 - xy.y ) / RampWidth );
	float X = a.x * b.x, Y = c.x * d.x;
	float Xx  = ( a.y * b.x - a.x * b.y ) / RampWidth;
	float Yy  = ( c.y * d.x - c.x * d.y ) / RampWidth;
	float Xxx = ( a.z * b.x - 2.0 * a.y * b.y + a.x * b.z ) / ( RampWidth * RampWidth );
	float Yyy = ( c.z * d.x - 2.0 * c.y * d.y + c.x * d.z ) / ( RampWidth * RampWidth );
	return vec4( X * Y, Xx * Y, X * Yy, Xxx * Y + X * Yyy );
}

#ifdef EDDY_OVER
//The clip's psi, bilinear between the grid's nodes (texel centres), and its
//exact derivatives: ( psi, d/dx, d/dy ), frame heights. Past the outer nodes
//the index clamps, psi is constant across, and stays continuous.
vec3 clipPsi( vec2 p )
{
	vec2 g    = p * vec2( ClipGrid ) - 0.5;
	vec2 cell = floor( g );
	vec2 f    = g - cell;
	ivec2 i0  = clamp( ivec2( cell ), ivec2( 0 ), ClipGrid - 1 );
	ivec2 i1  = clamp( ivec2( cell ) + 1, ivec2( 0 ), ClipGrid - 1 );
	float p00 = texelFetch( ClipPsi, i0, 0 ).g;
	float p10 = texelFetch( ClipPsi, ivec2( i1.x, i0.y ), 0 ).g;
	float p01 = texelFetch( ClipPsi, ivec2( i0.x, i1.y ), 0 ).g;
	float p11 = texelFetch( ClipPsi, i1, 0 ).g;
	float a   = p00 + ( p10 - p00 ) * f.x;
	float b   = p01 + ( p11 - p01 ) * f.x;
	float gx  = ( p10 - p00 ) + ( ( p11 - p01 ) - ( p10 - p00 ) ) * f.y;
	float gy  = b - a;
	return vec3( a + gy * f.y, gx * float( ClipGrid.x ) / Aspect, gy * float( ClipGrid.y ) );
}
#endif

//The clip's psi times the walls' factor W (always: it is 0 on every edge,
//and continuous across Wrap's seam): ( psi, d/dx, d/dy ).
vec3 clipRamped( vec2 p, vec4 w )
{
#ifdef EDDY_OVER
	if( ClipOn != 0 )
	{
		vec3 c = clipPsi( p );
		return vec3( w.x * c.x, w.x * c.y + c.x * w.y, w.x * c.z + c.x * w.z );
	}
#endif
	return vec3( 0.0 );
}

//The noise's psi, ramped in Walls: ( psi, d/dx, d/dy, lap ).
vec4 noiseWalled( vec2 p, float s, bool wantLap, vec4 w )
{
	vec4 n = noisePsi( p, s, wantLap );
	if( Walls != 0 )
		return vec4( w.x * n.x, w.x * n.y + n.x * w.y, w.x * n.z + n.x * w.z, w.x * n.w + 2.0 * ( w.y * n.y + w.z * n.z ) + n.x * w.w );
	return n;
}

//The whole stream function the ink follows. Its Laplacian is the noise's
//alone (it colours Vorticity, and the clip's bilinear psi has none).
vec4 totalPsi( vec2 p, float s, bool wantLap )
{
	vec4 w = wallFactor( vec2( p.x * Aspect, p.y ) );
	return noiseWalled( p, s, wantLap, w ) + vec4( clipRamped( p, w ), 0.0 );
}

//The velocity in uv a second.
vec2 uvRate( vec2 p, float s )
{
	if( VelocityModel == 2 )
	{
		float hx = FdStep / Aspect, hy = FdStep;
		float up = totalPsi( p + vec2( 0.0, hy ), s, false ).x, dn = totalPsi( p - vec2( 0.0, hy ), s, false ).x;
		float rt = totalPsi( p + vec2( hx, 0.0 ), s, false ).x, lt = totalPsi( p - vec2( hx, 0.0 ), s, false ).x;
		return vec2( ( up - dn ) / ( 2.0 * FdStep ) / Aspect, -( rt - lt ) / ( 2.0 * FdStep ) );
	}
	vec4 w = wallFactor( vec2( p.x * Aspect, p.y ) );
	vec4 n = noiseWalled( p, s, false, w );
	vec3 c = clipRamped( p, w );
	if( VelocityModel == 1 )
		n.yz += c.yz;
	else if( VelocityModel == 3 )
		return vec2( ( n.z + c.y ) / Aspect, -n.y + c.z );//--negative: the clip's gradient, not its curl
	else
		n.yz += c.yz;
	if( VelocityModel == 1 )
		return vec2( n.y / Aspect, n.z );
	return vec2( n.z / Aspect, -n.y );
}
)";

//===========================================================================
// The seeds, and the palette coordinate a seed coordinate has: the same
// tables and rules as model::DropAt and model::OriginT. Drop[ i ] is (u, v,
// radius in frame heights, rings); DropCum the cumulative share of the
// tracers, by area.
//===========================================================================
const char* const kSeeds = R"(
uniform int DropCount;
uniform vec4 Drop[ 8 ];
uniform float DropCum[ 8 ];

float originT( int mode, vec2 o )
{
	if( mode == 0 )
		return clamp( o.y, 0.0, 1.0 );
	if( mode == 1 )
	{
		int band = clamp( int( floor( o.y * 12.0 ) ), 0, 11 );
		return 0.5 * float( band % 3 );
	}
	int best    = 0;
	float bestR = 1.0e30;
	for( int i = 0; i < DropCount; ++i )
	{
		vec2 d  = vec2( ( o.x - Drop[ i ].x ) * Aspect, o.y - Drop[ i ].y );
		float r = length( d ) / Drop[ i ].z;
		if( r < bestR )
		{
			bestR = r;
			best  = i;
		}
	}
	int rings = int( Drop[ best ].w );
	int ring  = clamp( int( floor( bestR * float( rings ) ) ), 0, rings - 1 );
	return 0.5 * float( ( best + ring ) % 3 );
}
)";

//===========================================================================
// Seed. Wash and Bands: tracer i of the grid at a hashed point of its own
// stratum, the frame cut into Grid.x by Grid.y equal cells (equal areas:
// uniform). Drops and Centre: the tracers shared among the drops by area,
// each uniform in its disc, by rejection from the square (adds, multiplies
// and compares only: Apple's software renderer's transcendentals differ from
// draw to draw). The salt is FIXED: a Reset is the same seed every time.
//===========================================================================
const char* const kSeedFragment = R"(
uniform ivec2 Grid;
uniform int SeedMode;
out vec4 fragColour;

void main()
{
	ivec2 c    = ivec2( gl_FragCoord.xy );
	uint index = uint( c.y * Grid.x + c.x );
	vec2 p;
	if( SeedMode <= 1 )
		p = ( vec2( c ) + vec2( hash01( index, 1u ), hash01( index, 2u ) ) ) / vec2( Grid );
	else
	{
		float q = ( float( index ) + 0.5 ) / float( Grid.x * Grid.y );
		int d   = 0;
		while( d < DropCount - 1 && q >= DropCum[ d ] )
			++d;
		vec2 off = vec2( 0.0 );
		for( uint k = 0u; k < 16u; ++k )
		{
			off = 2.0 * vec2( hash01( index, 3u + 2u * k ), hash01( index, 4u + 2u * k ) ) - 1.0;
			if( dot( off, off ) <= 1.0 )
				break;
			if( k == 15u )
				off *= 0.5;
		}
		off *= Drop[ d ].z;
		p = vec2( Drop[ d ].x + off.x / Aspect, Drop[ d ].y + off.y );
	}
	fragColour = vec4( p, p );
}
)";

//===========================================================================
// Step: Steps steps of Sub sub-steps of classical RK4 a tracer, H the
// sub-step, in model::Rk4's order. Wrap folds the position into [0, 1)
// after every sub-step.
//===========================================================================
const char* const kStepFragment = R"(
uniform sampler2D State;
uniform int Steps;
uniform int Sub;      //RK4 sub-steps a step
uniform float H;      //the sub-step
uniform int Euler;    //the --negative model: forward Euler
uniform int Fold;     //Wrap
out vec4 fragColour;

void main()
{
	vec4 st  = texelFetch( State, ivec2( gl_FragCoord.xy ), 0 );
	vec2 p   = st.xy;
	float hh = 0.5 * H, sixth = H / 6.0, inv = 1.0 / float( Sub );
	for( int i = 0; i < Steps; ++i )
		for( int q = 0; q < Sub; ++q )
		{
			float s  = float( i ) + float( q ) * inv;
			vec2 k1 = uvRate( p, s );
			if( Euler != 0 )
				p += H * k1;
			else
			{
				vec2 k2 = uvRate( p + hh * k1, s + 0.5 * inv );
				vec2 k3 = uvRate( p + hh * k2, s + 0.5 * inv );
				vec2 k4 = uvRate( p + H * k3, s + inv );
				p += sixth * ( k1 + 2.0 * k2 + 2.0 * k3 + k4 );
			}
			if( Fold != 0 )
				p -= floor( p );
		}
	fragColour = vec4( p, st.zw );
}
)";

//===========================================================================
// Point: one vertex a tracer, no attributes (gl_VertexID). Drawn between its
// last two steps by Blend, the fraction of a step owed (so a host whose
// frames do not divide the step evenly sees smooth motion, a step late);
// across Wrap's seam the short way round. Colour: the palette at the
// colour value (Origin, Speed, Vorticity, Age) or, in the Over, the clip at
// the landed pixel, texelFetch'ed. On Paper the splat carries absorbance,
// -ln( colour ), so the composite can multiply transmittances.
//===========================================================================
const char* const kPointVertex = R"(
uniform sampler2D StateNow;
uniform sampler2D StatePrev;
uniform ivec2 Grid;
uniform float Blend;
uniform int Fold;
uniform vec2 Raster;
uniform int ColourMode;   //0 Origin, 1 Speed, 2 Vorticity, 3 Age, 4 Clip
uniform int SeededMode;   //the Seed the ink was laid with
uniform float AgeSeconds;
uniform float SpeedRef;
uniform float VortRef;
uniform float FieldS;
uniform vec3 Low;
uniform vec3 Mid;
uniform vec3 High;
uniform mat3 HueTurn;
uniform int PaperInk;
uniform float SpriteSize;
uniform int Exact;        //the --paint view: one pixel, at its centre
#ifdef EDDY_OVER
uniform sampler2D ClipIn;
uniform int ClipFiltered; //the --negative model: a filtered read, off-centre
#endif

flat out vec2 vCentre;
flat out vec3 vColour;

vec3 palette( float t )
{
	vec3 c = t < 0.5 ? mix( Low, Mid, 2.0 * t ) : mix( Mid, High, 2.0 * t - 1.0 );
	return max( HueTurn * c, vec3( 0.0 ) );
}

void main()
{
	ivec2 c = ivec2( gl_VertexID % Grid.x, gl_VertexID / Grid.x );
	vec4 sn = texelFetch( StateNow, c, 0 );
	vec2 p  = sn.xy;
	if( Blend < 1.0 )
	{
		vec2 d = sn.xy - texelFetch( StatePrev, c, 0 ).xy;
		if( Fold != 0 )
			d -= floor( d + 0.5 );
		p -= ( 1.0 - Blend ) * d;
		if( Fold != 0 )
			p -= floor( p );
	}
	vec2 px = p * Raster;
	if( Exact != 0 )
		px = floor( px ) + 0.5;
	float t = 0.0;
	if( ColourMode == 0 )
		t = originT( SeededMode, sn.zw );
	else if( ColourMode == 1 || ColourMode == 2 )
	{
		vec4 q = totalPsi( p, FieldS, ColourMode == 2 );
		if( ColourMode == 1 )
			t = clamp( length( q.yz ) / ( 2.0 * SpeedRef ), 0.0, 1.0 );
		else
			t = 0.5 + 0.5 * clamp( -q.w / ( 2.0 * VortRef ), -1.0, 1.0 );
	}
	else if( ColourMode == 3 )
		t = 1.0 - exp( -AgeSeconds / 20.0 );
	vec3 colour = palette( t );
#ifdef EDDY_OVER
	if( ColourMode == 4 )
	{
		ivec2 at = ivec2( floor( px ) );
		if( at.x >= 0 && at.y >= 0 && float( at.x ) < Raster.x && float( at.y ) < Raster.y )
		{
			if( ClipFiltered != 0 )
				colour = texture( ClipIn, ( px + 0.5 ) / Raster ).rgb;//half a pixel off
			else
				colour = texelFetch( ClipIn, at, 0 ).rgb;
		}
		else
			colour = vec3( 0.0 );
	}
#endif
	if( PaperInk != 0 )
		colour = -log( max( colour, vec3( 1.0 / 64.0 ) ) );
	gl_Position  = vec4( 2.0 * px / Raster - 1.0, 0.0, 1.0 );
	gl_PointSize = Exact != 0 ? 1.0 : SpriteSize;
	vCentre      = px;
	vColour      = colour;
}
)";

//===========================================================================
// Splat: a soft round bump (1 - r^2/R^2)^2 of radius R pixels, whose
// integral is pi R^2 / 3; Gain divides by it and by the Count, so the
// accumulation's alpha is a density whose mean over the frame is 1 for ink
// that covers it, at any Count, Point Size or raster. rgb carries colour
// (absorbance, on Paper) times weight: the composite divides it back out.
//===========================================================================
const char* const kSplatFragment = R"(
flat in vec2 vCentre;
flat in vec3 vColour;
uniform float Radius;
uniform float Gain;
uniform int Exact;
out vec4 fragColour;

void main()
{
	if( Exact != 0 )
	{
		fragColour = vec4( vColour, 1.0 );
		return;
	}
	vec2 d   = gl_FragCoord.xy - vCentre;
	float r2 = dot( d, d ) / ( Radius * Radius );
	if( r2 >= 1.0 )
		discard;
	float k    = ( 1.0 - r2 ) * ( 1.0 - r2 ) * Gain;
	fragColour = vec4( vColour * k, k );
}
)";

//===========================================================================
// Decay: the trail's fade, multiplied in by the blend (GL_ZERO,
// GL_SRC_COLOR). The factor comes from the shader as a float uniform rather
// than glBlendColor: the spec lets an implementation hold the blend constant
// at the colour buffer's precision.
//===========================================================================
const char* const kDecayFragment = R"(
uniform float Decay;
out vec4 fragColour;
void main()
{
	fragColour = vec4( Decay );
}
)";

//===========================================================================
// Tone: the accumulation as a layer for the glow. Black: colour times cover,
// premultiplied. Paper: the absorbance times Exposure (what the composite
// exponentiates), so the glow is ink bleeding into the paper.
//===========================================================================
const char* const kToneFragment = R"(
uniform sampler2D Acc;
uniform float Exposure;
uniform int PaperInk;
out vec4 fragColour;

void main()
{
	vec4 a      = texelFetch( Acc, ivec2( gl_FragCoord.xy ), 0 );
	float cover = 1.0 - exp( -Exposure * a.a );
	if( PaperInk != 0 )
	{
		fragColour = vec4( Exposure * a.rgb, cover );
		return;
	}
	vec3 colour = a.a > 0.0 ? a.rgb / a.a : vec3( 0.0 );
	fragColour  = vec4( colour * cover, cover );
}
)";

//===========================================================================
// Blur: one axis of a separable Gaussian, Step apart in uv, Radius taps each
// side; the source is sampled linearly (the glow is a soft thing).
//===========================================================================
const char* const kBlurFragment = R"(
uniform sampler2D Source;
uniform vec2 Step;
uniform int Radius;
uniform float Sigma;
in vec2 uv;
out vec4 fragColour;

void main()
{
	vec4 sum   = vec4( 0.0 );
	float norm = 0.0;
	for( int i = -Radius; i <= Radius; ++i )
	{
		float w = exp( -0.5 * float( i * i ) / ( Sigma * Sigma ) );
		sum += w * texture( Source, uv + float( i ) * Step );
		norm += w;
	}
	fragColour = sum / norm;
}
)";

//===========================================================================
// Composite. Black and Gradient: the ink is light, colour times cover over
// the ground. Paper: the ink is ink: the paper times exp( -Exposure A ) a
// channel, A the accumulated absorbance, so a pixel of one ink at Exposure x
// density 1 is the paper times that ink's colour, and two inks multiply.
// Glow adds blurred cover (light) or blurred absorbance (a bleed). Grain is
// integer-hashed per pixel and per 1/24 s.
//
// The Over: Over puts the ink on the clip (as light, or on Paper as a stain:
// the clip is the paper); Reveal is the clip times the cover; Ink Only is
// the source's picture. Mix 0 is the clip, exactly, in every Composite.
//
// TestView: 1 the density, 2 the cover, 3 the mean colour (the harness).
//===========================================================================
const char* const kCompositeFragment = R"(
uniform sampler2D Acc;
uniform sampler2D Glow;
uniform vec2 ViewOrigin;
uniform vec2 Raster;
uniform float Exposure;
uniform float GlowAmount;
uniform int Ground;         //0 black, 1 paper, 2 gradient
uniform vec3 PaperTone;
uniform vec3 GroundBottom;
uniform vec3 GroundTop;
uniform float Grain;
uniform uint GrainSeed;
uniform int TestView;
#ifdef EDDY_OVER
uniform sampler2D ClipIn;
uniform int CompositeMode;  //0 Over, 1 Reveal, 2 Ink Only
uniform float MixAmount;
#endif
out vec4 fragColour;

void main()
{
	ivec2 p     = ivec2( gl_FragCoord.xy - ViewOrigin );
	vec4 a      = texelFetch( Acc, p, 0 );
	float d     = a.a;
	float cover = 1.0 - exp( -Exposure * d );
	if( TestView == 1 )
	{
		fragColour = vec4( d );
		return;
	}
	if( TestView == 2 )
	{
		fragColour = vec4( cover );
		return;
	}
	if( TestView == 3 )
	{
		fragColour = vec4( d > 0.0 ? a.rgb / d : vec3( 0.0 ), d > 0.0 ? 1.0 : 0.0 );
		return;
	}
	vec4 g = vec4( 0.0 );
	if( GlowAmount > 0.0 )
		g = texture( Glow, ( vec2( p ) + 0.5 ) / Raster );
	//The ink as light (cloud, alpha) or as transmittance (trans).
	vec3 colour = d > 0.0 ? a.rgb / d : vec3( 0.0 );
	vec3 cloud  = colour * cover + GlowAmount * g.rgb;
	float alpha = min( 1.0, cover + GlowAmount * g.a );
	vec3 trans  = exp( -( Exposure * a.rgb + GlowAmount * g.rgb ) );
	vec3 ground = Ground == 2 ? mix( GroundBottom, GroundTop, ( float( p.y ) + 0.5 ) / Raster.y ) : vec3( 0.0 );
	vec3 fx     = Ground == 1 ? PaperTone * trans : ground * ( 1.0 - alpha ) + cloud;
	float grain = 0.0;
	if( Grain > 0.0 )
	{
		uint index = uint( p.y ) * 65536u + uint( p.x );
		grain      = 0.12 * Grain * ( float( pcg( index + pcg( GrainSeed ) ) ) * ( 1.0 / 4294967296.0 ) - 0.5 );
	}
#ifdef EDDY_OVER
	vec4 clip = texelFetch( ClipIn, p, 0 );
	if( CompositeMode == 0 )
		fx = Ground == 1 ? clip.rgb * trans : clip.rgb * ( 1.0 - alpha ) + cloud;
	else if( CompositeMode == 1 )
		fx = clip.rgb * alpha;
	fx         = max( fx + grain, vec3( 0.0 ) );
	fragColour = vec4( ( 1.0 - MixAmount ) * clip.rgb + MixAmount * fx, ( 1.0 - MixAmount ) * clip.a + MixAmount );
#else
	fragColour = vec4( max( fx + grain, vec3( 0.0 ) ), 1.0 );
#endif
}
)";

//===========================================================================
// Probe (the harness): the field at the points of a texture, at step offset
// ProbeS: ( vx, vy ) in frame heights a second, psi, and psi's Laplacian.
//===========================================================================
const char* const kProbeFragment = R"(
uniform sampler2D Points;
uniform float ProbeS;
out vec4 fragColour;

void main()
{
	vec2 p  = texelFetch( Points, ivec2( gl_FragCoord.xy ), 0 ).xy;
	vec4 q  = totalPsi( p, ProbeS, true );
	vec2 r  = uvRate( p, ProbeS );
	fragColour = vec4( r.x * Aspect, r.y, q.x, q.w );
}
)";

//===========================================================================
// Luma (the Over): the clip's Rec. 709 luma as exact box means over a Grid
// partition of the frame, every texel counted once.
//===========================================================================
const char* const kLumaFragment = R"(
uniform sampler2D ClipIn;
uniform ivec2 ClipSize;
uniform ivec2 LumaGrid;
out vec4 fragColour;

void main()
{
	ivec2 c  = ivec2( gl_FragCoord.xy );
	ivec2 lo = ( c * ClipSize ) / LumaGrid;
	ivec2 hi = ( ( c + 1 ) * ClipSize ) / LumaGrid;
	float sum = 0.0;
	for( int y = lo.y; y < hi.y; ++y )
		for( int x = lo.x; x < hi.x; ++x )
			sum += dot( texelFetch( ClipIn, ivec2( x, y ), 0 ).rgb, vec3( 0.2126, 0.7152, 0.0722 ) );
	fragColour = vec4( sum / float( ( hi.x - lo.x ) * ( hi.y - lo.y ) ), 0.0, 0.0, 1.0 );
}
)";

//===========================================================================
// Luma blur (the Over): one axis of a Gaussian of Sigma cells over the luma
// grid, texel for texel, the weights renormalised over the taps inside the
// grid (so a flat field stays flat to the edge, and inside it the sum is
// kept).
//===========================================================================
const char* const kLumaBlurFragment = R"(
uniform sampler2D Source;
uniform ivec2 Dir;
uniform ivec2 Size;
uniform int Radius;
uniform float Sigma;
out vec4 fragColour;

void main()
{
	ivec2 c    = ivec2( gl_FragCoord.xy );
	float sum  = 0.0;
	float norm = 0.0;
	for( int i = -Radius; i <= Radius; ++i )
	{
		ivec2 q = c + i * Dir;
		if( q.x < 0 || q.y < 0 || q.x >= Size.x || q.y >= Size.y )
			continue;
		float w = exp( -0.5 * float( i * i ) / ( Sigma * Sigma ) );
		sum += w * texelFetch( Source, q, 0 ).r;
		norm += w;
	}
	fragColour = vec4( sum / norm, 0.0, 0.0, 1.0 );
}
)";

//===========================================================================
// Motion (the Over): D = ( L - L_prev ) / dt, the blurred luma's change a
// SECOND; M follows it with Motion Lag's time constant (Alpha = 1 -
// exp( -dt / lag )); the clip's psi is Flow L + Push M. A still clip has
// L - L_prev = 0 exactly, so M stays 0 and psi is Flow L, bit for bit.
//===========================================================================
const char* const kMotionFragment = R"(
uniform sampler2D Luma;
uniform sampler2D LumaPrev;
uniform sampler2D MotionOld;
uniform float InvDt;
uniform float Alpha;
uniform float Flow;
uniform float Push;
uniform int Fresh;
uniform int Hold;
out vec4 fragColour;

void main()
{
	ivec2 c  = ivec2( gl_FragCoord.xy );
	float L  = texelFetch( Luma, c, 0 ).r;
	float m  = Fresh != 0 ? 0.0 : texelFetch( MotionOld, c, 0 ).r;
	float D  = ( Fresh != 0 || Hold != 0 ) ? 0.0 : ( L - texelFetch( LumaPrev, c, 0 ).r ) * InvDt;
	float mn = m + ( D - m ) * Alpha;
	fragColour = vec4( mn, Flow * L + Push * mn, 0.0, 1.0 );
}
)";

std::string Assemble( bool over, std::initializer_list< const char* > pieces )
{
	std::string text = kVersion;
	if( over )
		text += kOverDefine;
	for( const char* piece : pieces )
		text += piece;
	return text;
}

} // namespace eddy::shaders
