#include "Eddy.h"

#include "Diag.h"
#include "GLState.h"
#include "Model.h"
#include "Shaders.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>

using namespace ffglex;

namespace eddy
{
namespace
{
constexpr double kPi = 3.14159265358979323846;

std::string glStringOrUnknown( GLenum name )
{
	const GLubyte* value = glGetString( name );
	return value ? reinterpret_cast< const char* >( value ) : "unknown";
}

double wallSeconds()
{
	using namespace std::chrono;
	static const steady_clock::time_point start = steady_clock::now();
	return duration_cast< duration< double > >( steady_clock::now() - start ).count();
}

constexpr int kClockVotes = 4;
/// Host seconds. A bigger forward step, or any backward one, is a jump -- a
/// clip trigger or a scrub -- and no time passes across it.
constexpr double kMaxFrameDelta = 1.0;
/// Steps a frame, at most: 16 steps is 0.13 s, so a host under 7.5 fps runs
/// slow rather than stalling again to catch up.
constexpr int kMaxStepsPerFrame = 16;
/// Steps a pass runs in its loop, at most (a GPU watchdog on a slow card).
constexpr int kStepsPerPass = 16;
/// Below this a gust is over: its steps run in one pass again.
constexpr double kGustFloor = 1.0e-3;
/// The Over's luma grid: cells of a whole number of pixels, about 180 down.
constexpr int kLumaRows = 180;
/// The --negative Differenced model's step: coarse, a fifth of a small eddy.
constexpr double kCoarseStep = 0.02;

GLint location( FFGLShader& shader, const char* name )
{
	return glGetUniformLocation( shader.GetGLID(), name );
}
void setInt( FFGLShader& shader, const char* name, int value )
{
	glUniform1i( location( shader, name ), value );
}
void setUint( FFGLShader& shader, const char* name, unsigned int value )
{
	glUniform1ui( location( shader, name ), value );
}
void setFloat( FFGLShader& shader, const char* name, double value )
{
	glUniform1f( location( shader, name ), static_cast< float >( value ) );
}
void setVec2( FFGLShader& shader, const char* name, double x, double y )
{
	glUniform2f( location( shader, name ), static_cast< float >( x ), static_cast< float >( y ) );
}
void setIvec2( FFGLShader& shader, const char* name, int x, int y )
{
	glUniform2i( location( shader, name ), x, y );
}
void setVec3( FFGLShader& shader, const char* name, double x, double y, double z )
{
	glUniform3f( location( shader, name ), static_cast< float >( x ), static_cast< float >( y ), static_cast< float >( z ) );
}
void setColour( FFGLShader& shader, const char* name, const Rgb& c )
{
	setVec3( shader, name, c.r, c.g, c.b );
}
void setMat3( FFGLShader& shader, const char* name, const double m[ 9 ] )
{
	float f[ 9 ];
	for( int i = 0; i < 9; ++i )
		f[ i ] = static_cast< float >( m[ i ] );
	glUniformMatrix3fv( location( shader, name ), 1, GL_TRUE, f );
}

void bindUnit( int unit, GLuint texture )
{
	glActiveTexture( static_cast< GLenum >( GL_TEXTURE0 + unit ) );
	glBindTexture( GL_TEXTURE_2D, texture );
	glActiveTexture( GL_TEXTURE0 );
}

/// Unbind units 0 .. count-1 and leave unit 0 active: the host gets its
/// context back with none of our textures in it.
void unbindUnits( int count )
{
	for( int unit = count - 1; unit >= 0; --unit )
	{
		glActiveTexture( static_cast< GLenum >( GL_TEXTURE0 + unit ) );
		glBindTexture( GL_TEXTURE_2D, 0 );
	}
	glActiveTexture( GL_TEXTURE0 );
}

void drawInto( PassBuffer& buffer )
{
	glBindFramebuffer( GL_FRAMEBUFFER, buffer.GetGLID() );
	glViewport( 0, 0, static_cast< GLsizei >( buffer.GetWidth() ), static_cast< GLsizei >( buffer.GetHeight() ) );
}

/// Rodrigues' rotation about the grey axis: a hue turn that keeps grey grey.
void hueMatrix( double degrees, double m[ 9 ] )
{
	const double a = degrees * kPi / 180.0, c = std::cos( a ), s = std::sin( a ), k = 1.0 / std::sqrt( 3.0 );
	const double t = 1.0 - c;
	const double u[ 3 ] = { k, k, k };
	for( int r = 0; r < 3; ++r )
		for( int col = 0; col < 3; ++col )
			m[ r * 3 + col ] = ( r == col ? c : 0.0 ) + t * u[ r ] * u[ col ];
	m[ 1 ] -= s * u[ 2 ];
	m[ 2 ] += s * u[ 1 ];
	m[ 3 ] += s * u[ 2 ];
	m[ 5 ] -= s * u[ 0 ];
	m[ 6 ] -= s * u[ 1 ];
	m[ 7 ] += s * u[ 0 ];
}
} // namespace

static_assert( PT_COUNT_ALL - PT_ABOUT_TEXT == stoatworks::about::kParamCount,
               "the About run no longer matches StoatworksAbout.h" );

//---------------------------------------------------------------------------
EddyPlugin::EddyPlugin( bool effect ) :
	isEffect( effect ),
	hostOrder( HostOrder( effect ) )
{
	SetMinInputs( isEffect ? 1 : 0 );
	SetMaxInputs( isEffect ? 1 : 0 );
	SetTimeSupported( true );

	std::fill( std::begin( idToHost ), std::end( idToHost ), -1 );
	for( size_t i = 0; i < hostOrder.size(); ++i )
		idToHost[ hostOrder[ i ] ] = static_cast< int >( i );

	//-------------------------------------------------------------------
	// Defaults FIRST, every one, before a single declaration: the SDK's
	// instantiate sweep pushes the DECLARED defaults into every instance.
	// They are chosen by looking (docs/looks/, AGENTS.md "Defaults").
	//
	// The source: a marbler's drops on paper, carried by a slow, smooth flow
	// between walls, so the drops draw out into filaments and spirals and
	// never leave the frame.
	// The Over: the ink alone on black, painted by the clip where it lands,
	// the clip's luma bending the flow.
	//-------------------------------------------------------------------
	params[ PT_SPEED ]       = ParamFromSpeed( 0.06 );
	params[ PT_SCALE ]       = ParamFromScale( 0.5 );
	params[ PT_TURBULENCE ]  = 0.35f;
	params[ PT_EVOLVE ]      = ParamFromEvolve( 0.05 );
	params[ PT_BOUNDARY ]    = static_cast< float >( Boundary::Walls );
	params[ PT_GUST ]        = 0.0f;
	params[ PT_GUST_SYNC ]   = static_cast< float >( Sync::Off );
	params[ PT_GUST_DECAY ]  = ParamFromGustDecay( 1.0 );
	params[ PT_COUNT ]       = 4.0f;//1M
	params[ PT_RESET ]       = 0.0f;
	params[ PT_SEED ]        = static_cast< float >( model::Seed::Drops );
	params[ PT_COLOUR_BY ]   = static_cast< float >( isEffect ? ColourBy::Clip : ColourBy::Origin );
	params[ PT_PALETTE ]     = static_cast< float >( Palette::Marbler );
	params[ PT_HUE ]         = 0.0f;
	params[ PT_EXPOSURE ]    = ParamFromExposure( isEffect ? 2.5 : 1.0 );
	params[ PT_TRAIL ]       = 0.0f;
	params[ PT_POINT_SIZE ]  = ParamFromPointSize( 4.0 );
	params[ PT_GLOW ]        = 0.0f;
	params[ PT_GLOW_RADIUS ] = ParamFromGlowRadius( 0.01 );
	params[ PT_BACKGROUND ]  = static_cast< float >( isEffect ? Background::Black : Background::Paper );
	params[ PT_GRAIN ]       = 0.0f;
	params[ PT_COMPOSITE ]   = static_cast< float >( Composite::InkOnly );
	params[ PT_MIX ]         = 1.0f;
	params[ PT_CLIP_FLOW ]   = ParamFromClipFlow( 0.004 );
	params[ PT_CLIP_SCALE ]  = ParamFromClipScale( 0.03 );
	params[ PT_MOTION_PUSH ] = ParamFromMotionPush( 0.001 );
	params[ PT_MOTION_LAG ]  = ParamFromMotionLag( 0.3 );

	auto option = [ this ]( unsigned int host, const char* name, float value, int count, auto nameOf ) {
		SetOptionParamInfo( host, name, static_cast< unsigned int >( count ), value );
		for( int i = 0; i < count; ++i )
			SetParamElementInfo( host, static_cast< unsigned int >( i ), nameOf( i ), static_cast< float >( i ) );
	};
	for( unsigned int host = 0; host < hostOrder.size(); ++host )
	{
		const unsigned int id = hostOrder[ host ];
		const char* name      = NameOf( id );
		switch( id )
		{
		case PT_BOUNDARY: option( host, name, params[ id ], static_cast< int >( Boundary::Count ), BoundaryName ); break;
		case PT_GUST_SYNC: option( host, name, params[ id ], static_cast< int >( Sync::Count ), SyncName ); break;
		case PT_SEED: option( host, name, params[ id ], SeedCount(), SeedName ); break;
		case PT_COUNT: option( host, name, params[ id ], CountOptions(), CountName ); break;
		case PT_COLOUR_BY: option( host, name, params[ id ], ColourByCount( isEffect ), ColourByName ); break;
		case PT_PALETTE: option( host, name, params[ id ], static_cast< int >( Palette::Count ), PaletteName ); break;
		case PT_BACKGROUND: option( host, name, params[ id ], static_cast< int >( Background::Count ), BackgroundName ); break;
		case PT_COMPOSITE: option( host, name, params[ id ], static_cast< int >( Composite::Count ), CompositeName ); break;
		case PT_RESET:
		case PT_GUST: SetParamInfo( host, name, FF_TYPE_EVENT, false ); break;
		case PT_ABOUT_TEXT: SetParamInfo( host, "About", FF_TYPE_TEXT, stoatworks::about::defaultText() ); break;
		default:
			if( id > PT_ABOUT_TEXT )
				SetParamInfo( host, stoatworks::about::buttons()[ id - PT_ABOUT_TEXT - 1 ].label, FF_TYPE_EVENT, false );
			else
				SetParamInfo( host, name, FF_TYPE_STANDARD, params[ id ] );
			break;
		}
		SetParamGroup( host, GroupOf( id ) );
	}
}

//---------------------------------------------------------------------------
FFResult EddyPlugin::InitGL( const FFGLViewportStruct* vp )
{
	diag::init();
	diag::info( std::string( "GL vendor=" ) + glStringOrUnknown( GL_VENDOR ) + " renderer="
	            + glStringOrUnknown( GL_RENDERER ) + " version=" + glStringOrUnknown( GL_VERSION ) );

	using namespace shaders;
	const std::string quadVertex  = Assemble( false, { kQuadVertex } );
	const std::string pointVertex = Assemble( isEffect, { kHash, kNoise, kField, kSeeds, kPointVertex } );
	struct Stage
	{
		FFGLShader* shader;
		const std::string* vertex;
		std::string fragment;
		const char* name;
		bool needed;
	};
	const Stage stages[] = {
		{ &seedShader, &quadVertex, Assemble( false, { kHash, kNoise, kField, kSeeds, kSeedFragment } ), "seed", true },
		{ &stepShader, &quadVertex, Assemble( isEffect, { kHash, kNoise, kField, kStepFragment } ), "step", true },
		{ &pointShader, &pointVertex, Assemble( false, { kSplatFragment } ), "point", true },
		{ &decayShader, &quadVertex, Assemble( false, { kDecayFragment } ), "decay", true },
		{ &toneShader, &quadVertex, Assemble( false, { kToneFragment } ), "tone", true },
		{ &blurShader, &quadVertex, Assemble( false, { kBlurFragment } ), "blur", true },
		{ &compositeShader, &quadVertex, Assemble( isEffect, { kHash, kCompositeFragment } ), "composite", true },
		{ &probeShader, &quadVertex, Assemble( isEffect, { kHash, kNoise, kField, kProbeFragment } ), "probe", true },
		{ &lumaShader, &quadVertex, Assemble( false, { kLumaFragment } ), "luma", isEffect },
		{ &lumaBlurShader, &quadVertex, Assemble( false, { kLumaBlurFragment } ), "luma blur", isEffect },
		{ &motionShader, &quadVertex, Assemble( false, { kMotionFragment } ), "motion", isEffect },
	};
	for( const Stage& stage : stages )
	{
		if( !stage.needed || stage.shader->Compile( stage.vertex->c_str(), stage.fragment.c_str() ) )
			continue;
		diag::error( std::string( "the " ) + stage.name + " shader failed to compile - the plugin will do nothing" );
		FFGLLog::LogToHost( "Eddy: shader failed to compile" );
		DeInitGL();
		return FF_FAIL;
	}
	if( !quad.Initialise() )
	{
		diag::error( "quad geometry failed to initialise" );
		DeInitGL();
		return FF_FAIL;
	}
	glGenVertexArrays( 1, &emptyVao );
	needSeed      = true;
	accFresh      = true;
	lumaPrevValid = false;
	diag::info( isEffect ? "initialised (Over)" : "initialised (source)" );
	return CFFGLPlugin::InitGL( vp );
}

//---------------------------------------------------------------------------
void EddyPlugin::UpdateClock()
{
	const double wallNow = wallSeconds();
	if( wallStart < 0.0 )
		wallStart = wallNow;
	const double raw = hostTime;

	//Resolume sends milliseconds through SetTime and harnesses send seconds:
	//vote on the unit against the wall clock (rosette's code, via fanfold),
	//and run on the wall clock until it is settled.
	if( clockScale == 0.0 && raw >= 0.0 && lastRawTime >= 0.0 && lastWallTime >= 0.0 )
	{
		const double hostDelta = raw - lastRawTime;
		const double wallDelta = wallNow - lastWallTime;
		if( hostDelta > 0.0 && wallDelta >= 0.0005 )
		{
			const double ratio = hostDelta / wallDelta;
			if( ratio > 0.1 && ratio < 10.0 )
				++secondsVotes;
			else if( ratio > 100.0 && ratio < 10000.0 )
				++millisVotes;
			if( secondsVotes >= kClockVotes || millisVotes >= kClockVotes )
			{
				clockScale  = millisVotes > secondsVotes ? 0.001 : 1.0;
				settledJump = true;
				diag::info( clockScale < 1.0 ? "host clock is in milliseconds" : "host clock is in seconds" );
			}
		}
	}
	if( raw >= 0.0 )
		lastRawTime = raw;
	lastWallTime = wallNow;
	now          = ( raw >= 0.0 && clockScale != 0.0 ) ? raw * clockScale : wallNow - wallStart;
}

//---------------------------------------------------------------------------
// The state. A new Count re-seeds (the ink is laid again at the new count:
// a count is a sampling of the seed, and there is no honest way to invent
// the tracers between the ones that have been stretched apart).
//---------------------------------------------------------------------------
bool EddyPlugin::EnsureState( int w, int h, bool& fresh )
{
	fresh = false;
	if( w == gridW && h == gridH && state[ 0 ].IsValid() && state[ 1 ].IsValid() )
		return true;
	if( !state[ 0 ].Ensure( w, h, GL_RGBA32F, PassBuffer::Sampling::Nearest )
	    || !state[ 1 ].Ensure( w, h, GL_RGBA32F, PassBuffer::Sampling::Nearest ) )
		return false;
	gridW = w;
	gridH = h;
	fresh = true;
	return true;
}

bool EddyPlugin::EnsureRaster( int w, int h )
{
	if( w == rasterW && h == rasterH && acc.IsValid() )
		return true;
	const int hw = std::max( 1, w / 2 ), hh = std::max( 1, h / 2 );
	if( !acc.Ensure( w, h, GL_RGBA32F, PassBuffer::Sampling::Nearest )
	    || !layer.Ensure( w, h, GL_RGBA16F, PassBuffer::Sampling::Linear )
	    || !glowTmp.Ensure( hw, hh, GL_RGBA16F, PassBuffer::Sampling::Linear )
	    || !glow.Ensure( hw, hh, GL_RGBA16F, PassBuffer::Sampling::Linear ) )
		return false;
	if( isEffect )
	{
		const int cell = std::max( 1, h / kLumaRows );
		lumaW          = std::max( 2, w / cell );
		lumaH          = std::max( 2, h / cell );
		for( PassBuffer* b : { &lumaGrid, &lumaTmp, &lumaNow, &lumaPrev } )
			if( !b->Ensure( lumaW, lumaH, GL_R32F, PassBuffer::Sampling::Nearest ) )
				return false;
		for( PassBuffer* b : { &motion[ 0 ], &motion[ 1 ] } )
			if( !b->Ensure( lumaW, lumaH, GL_RG32F, PassBuffer::Sampling::Nearest ) )
				return false;
		motion[ 0 ].Clear();
		motion[ 1 ].Clear();
		lumaPrevValid = false;
	}
	rasterW  = w;
	rasterH  = h;
	accFresh = true;
	return true;
}

void EddyPlugin::UploadDrops( FFGLShader& shader, int seedMode )
{
	const model::Seed seed = static_cast< model::Seed >( seedMode );
	const int count        = model::DropCount( seed );
	float drops[ 32 ] = {}, cum[ 8 ] = {};
	double total = 0.0;
	for( int i = 0; i < count; ++i )
		total += model::DropAt( seed, i ).radius * model::DropAt( seed, i ).radius;
	double run = 0.0;
	for( int i = 0; i < count; ++i )
	{
		const model::Drop d = model::DropAt( seed, i );
		drops[ 4 * i ]      = static_cast< float >( d.u );
		drops[ 4 * i + 1 ]  = static_cast< float >( d.v );
		drops[ 4 * i + 2 ]  = static_cast< float >( d.radius );
		drops[ 4 * i + 3 ]  = static_cast< float >( d.rings );
		run += d.radius * d.radius;
		cum[ i ] = static_cast< float >( run / total );
	}
	setInt( shader, "DropCount", count );
	glUniform4fv( location( shader, "Drop" ), 8, drops );
	glUniform1fv( location( shader, "DropCum" ), 8, cum );
}

void EddyPlugin::Seed()
{
	seededMode = OptionIndex( params[ PT_SEED ], SeedCount() );
	ScopedShaderBinding bind( seedShader.GetGLID() );
	setIvec2( seedShader, "Grid", gridW, gridH );
	setInt( seedShader, "SeedMode", seededMode );
	setFloat( seedShader, "Aspect", aspect );
	UploadDrops( seedShader, seededMode );
	//Both of the pair: the drawn position runs between them.
	for( PassBuffer* b : { &state[ 0 ], &state[ 1 ] } )
	{
		drawInto( *b );
		quad.Draw();
	}
	ageSeconds = 0.0;
	++frameState.seeds;
	frameState.seededMode = seededMode;
}

//---------------------------------------------------------------------------
// The field.
//---------------------------------------------------------------------------
model::FieldSetup EddyPlugin::BuildField( double gust ) const
{
	model::FieldControls c;
	c.speed      = SpeedFromParam( params[ PT_SPEED ] );
	c.scale      = ScaleFromParam( params[ PT_SCALE ] );
	c.turbulence = TurbulenceFromParam( params[ PT_TURBULENCE ] );
	c.aspect     = aspect;
	c.walls      = OptionIndex( params[ PT_BOUNDARY ], static_cast< int >( Boundary::Count ) ) == static_cast< int >( Boundary::Walls );
	c.gust       = gust;
	model::FieldSetup f = model::MakeField( c );
	if( ( testFlags & kTestGradient ) != 0 )
		f.velocity = model::VelocityModel::Gradient;
	if( ( testFlags & kTestDifferenced ) != 0 )
	{
		f.velocity = model::VelocityModel::Differenced;
		f.fdStep   = testFdStep > 0.0 ? testFdStep : kCoarseStep;
	}
	f.noRamp = ( testFlags & kTestNoRamp ) != 0;
	if( octaveOnly >= 0 )
		for( int k = 0; k < f.octaves; ++k )
			if( k != octaveOnly )
				f.oct[ k ].weight = 0.0;
	return f;
}

model::FieldSetup EddyPlugin::FieldForTest() const
{
	return BuildField( GustAt( modelTime ) );
}

double EddyPlugin::GustAt( double t ) const
{
	if( t < gustStart )
		return 0.0;
	const double tau = GustDecayFromParam( params[ PT_GUST_DECAY ] );
	return std::exp( -( t - gustStart ) / tau );
}

void EddyPlugin::UploadField( FFGLShader& s, const model::FieldSetup& f, const float z[], const float dz[] )
{
	float n[ 10 ] = {}, w[ 5 ] = {};
	int period[ 10 ] = {};
	unsigned int salt[ 5 ] = {};
	for( int k = 0; k < model::kMaxOctaves; ++k )
	{
		n[ 2 * k ]          = static_cast< float >( f.oct[ k ].nx );
		n[ 2 * k + 1 ]      = static_cast< float >( f.oct[ k ].ny );
		period[ 2 * k ]     = f.oct[ k ].periodX;
		period[ 2 * k + 1 ] = f.oct[ k ].periodY;
		w[ k ]              = static_cast< float >( f.oct[ k ].weight );
		salt[ k ]           = f.oct[ k ].salt;
	}
	setInt( s, "Octaves", f.octaves );
	glUniform2fv( location( s, "OctN" ), 5, n );
	glUniform2iv( location( s, "OctPeriod" ), 5, period );
	glUniform1fv( location( s, "OctWeight" ), 5, w );
	glUniform1uiv( location( s, "OctSalt" ), 5, salt );
	glUniform1fv( location( s, "OctZ" ), 5, z );
	glUniform1fv( location( s, "OctDZ" ), 5, dz );
	setFloat( s, "Aspect", f.aspect );
	setInt( s, "Walls", f.walls && !f.noRamp ? 1 : 0 );
	setFloat( s, "RampWidth", f.ramp );
	int model = 0;
	if( f.velocity == model::VelocityModel::Gradient )
		model = 1;
	else if( f.velocity == model::VelocityModel::Differenced )
		model = 2;
	else if( ( testFlags & kTestClipGradient ) != 0 )
		model = 3;
	setInt( s, "VelocityModel", model );
	setFloat( s, "FdStep", f.fdStep );
}

void EddyPlugin::BindClipPsi( FFGLShader& s, int unit )
{
	if( !isEffect )
		return;
	const bool on = ClipFlowFromParam( params[ PT_CLIP_FLOW ] ) > 0.0 || MotionPushFromParam( params[ PT_MOTION_PUSH ] ) > 0.0;
	bindUnit( unit, motion[ motionCur ].TextureID() );
	setInt( s, "ClipPsi", unit );
	setIvec2( s, "ClipGrid", lumaW, lumaH );
	setInt( s, "ClipOn", on && motion[ motionCur ].IsValid() ? 1 : 0 );
}

/// One pass of `steps` steps, the field fixed at `gust` through it, the
/// noise's time running on from fieldTime.
void EddyPlugin::StepPass( int steps, double gust )
{
	const model::FieldSetup f = BuildField( gust );
	const double evolve       = EvolveFromParam( params[ PT_EVOLVE ] );
	double z[ model::kMaxOctaves ];
	model::OctaveTimes( f, fieldTime, z );
	float zf[ model::kMaxOctaves ], dzf[ model::kMaxOctaves ];
	for( int k = 0; k < model::kMaxOctaves; ++k )
	{
		zf[ k ]  = static_cast< float >( z[ k ] );
		dzf[ k ] = static_cast< float >( std::pow( 1.5, k ) * evolve * model::kStep );
	}
	ScopedShaderBinding bind( stepShader.GetGLID() );
	FFGLShader& s = stepShader;
	UploadField( s, f, zf, dzf );
	bindUnit( 0, state[ cur ].TextureID() );
	setInt( s, "State", 0 );
	BindClipPsi( s, 1 );
	setInt( s, "Steps", steps );
	setInt( s, "Sub", f.substeps );
	setFloat( s, "H", model::kStep / f.substeps );
	setInt( s, "Euler", ( testFlags & kTestEuler ) != 0 ? 1 : 0 );
	setInt( s, "Fold", f.walls ? 0 : 1 );
	drawInto( state[ 1 - cur ] );
	quad.Draw();
	unbindUnits( 2 );
	cur = 1 - cur;
	frameState.steps += steps;
	modelTime += steps * model::kStep;
	ageSeconds += steps * model::kStep;
	fieldTime += steps * evolve * model::kStep;
	frameState.field = f;
	std::copy( zf, zf + model::kMaxOctaves, frameState.passZ );
	std::copy( dzf, dzf + model::kMaxOctaves, frameState.passDZ );
}

/// `steps` steps in passes. The last step is always a pass of its own, so
/// the other texture of the pair is the state one step before; while a gust
/// is blowing every step is its own pass, with the gust's level at its
/// start.
void EddyPlugin::RunSteps( int steps )
{
	int left = steps;
	while( left > 0 )
	{
		const double g = GustAt( modelTime );
		int n          = std::min( left - 1, kStepsPerPass );
		if( n <= 0 || g > kGustFloor )
			n = 1;
		StepPass( n, g > kGustFloor ? g : 0.0 );
		left -= n;
	}
}

//---------------------------------------------------------------------------
// The Over's clip: Rec. 709 luma as exact box means on a grid of whole-pixel
// cells, blurred (Clip Scale), differenced against the last frame's a SECOND
// and smoothed (Motion Lag); psi = Flow L + Push M, read by the step.
//---------------------------------------------------------------------------
void EddyPlugin::UpdateMotion( const FFGLTextureStruct* input, double dt )
{
	drawInto( lumaGrid );
	{
		ScopedShaderBinding bind( lumaShader.GetGLID() );
		bindUnit( 0, input->Handle );
		setInt( lumaShader, "ClipIn", 0 );
		setIvec2( lumaShader, "ClipSize", static_cast< int >( input->Width ), static_cast< int >( input->Height ) );
		setIvec2( lumaShader, "LumaGrid", lumaW, lumaH );
		quad.Draw();
		unbindUnits( 1 );
	}
	const double sigma = std::max( 0.25, ClipScaleFromParam( params[ PT_CLIP_SCALE ] ) * lumaH );//cells
	const int taps     = static_cast< int >( std::ceil( 3.0 * sigma ) );
	auto blur          = [ & ]( PassBuffer& from, PassBuffer& to, int dx, int dy ) {
        drawInto( to );
        ScopedShaderBinding bind( lumaBlurShader.GetGLID() );
        bindUnit( 0, from.TextureID() );
        setInt( lumaBlurShader, "Source", 0 );
        setIvec2( lumaBlurShader, "Dir", dx, dy );
        setIvec2( lumaBlurShader, "Size", lumaW, lumaH );
        setInt( lumaBlurShader, "Radius", taps );
        setFloat( lumaBlurShader, "Sigma", sigma );
        quad.Draw();
        unbindUnits( 1 );
	};
	std::swap( lumaNow, lumaPrev );
	blur( lumaGrid, lumaTmp, 1, 0 );
	blur( lumaTmp, lumaNow, 0, 1 );

	const double lag = MotionLagFromParam( params[ PT_MOTION_LAG ] );
	double invDt     = dt > 0.0 ? 1.0 / dt : 0.0;
	if( ( testFlags & kTestMotionPerFrame ) != 0 && dt > 0.0 )
		invDt = 60.0;//the bug: a frame's change taken as a sixtieth of a second's
	const double alpha = dt <= 0.0 ? 0.0 : ( lag > 0.0 ? 1.0 - std::exp( -dt / lag ) : 1.0 );
	drawInto( motion[ 1 - motionCur ] );
	{
		ScopedShaderBinding bind( motionShader.GetGLID() );
		FFGLShader& s = motionShader;
		bindUnit( 0, lumaNow.TextureID() );
		bindUnit( 1, lumaPrev.TextureID() );
		bindUnit( 2, motion[ motionCur ].TextureID() );
		setInt( s, "Luma", 0 );
		setInt( s, "LumaPrev", 1 );
		setInt( s, "MotionOld", 2 );
		setFloat( s, "InvDt", invDt );
		setFloat( s, "Alpha", alpha );
		setFloat( s, "Flow", ClipFlowFromParam( params[ PT_CLIP_FLOW ] ) );
		setFloat( s, "Push", MotionPushFromParam( params[ PT_MOTION_PUSH ] ) );
		setInt( s, "Fresh", lumaPrevValid ? 0 : 1 );
		//A new Clip Scale re-blurs the clip: the difference from last frame's
		//blur is the knob, not the clip moving, so this frame adds no motion
		//(the smoothed motion carries on decaying).
		const bool rescaled = lumaPrevValid && sigma != lumaPrevSigma && ( testFlags & kTestScaleAsMotion ) == 0;
		setInt( s, "Hold", rescaled ? 1 : 0 );
		quad.Draw();
		unbindUnits( 3 );
	}
	motionCur     = 1 - motionCur;
	lumaPrevValid = true;
	lumaPrevSigma = sigma;
}

//---------------------------------------------------------------------------
FFResult EddyPlugin::ProcessOpenGL( ProcessOpenGLStruct* pgl )
{
	if( pgl == nullptr || !compositeShader.IsReady() )
		return FF_FAIL;
	const FFGLTextureStruct* input = nullptr;
	if( isEffect )
	{
		if( pgl->numInputTextures < 1 || pgl->inputTextures[ 0 ] == nullptr )
			return FF_FAIL;
		input = pgl->inputTextures[ 0 ];
	}

	ScopedGLState restore;
	const GLint* hostViewport = restore.saved.viewport;
	const int width           = input ? static_cast< int >( input->Width ) : hostViewport[ 2 ];
	const int height          = input ? static_cast< int >( input->Height ) : hostViewport[ 3 ];
	if( width <= 0 || height <= 0 )
		return FF_FAIL;
	glDisable( GL_BLEND );
	aspect = static_cast< double >( width ) / height;

	//-------------------------------------------------------------------
	// Time: the host's, as real elapsed seconds, frame to frame, in double.
	//-------------------------------------------------------------------
	UpdateClock();
	if( settledJump )
	{
		lastNow     = -1.0;
		settledJump = false;
	}
	double dt = 0.0;
	if( lastNow >= 0.0 )
	{
		const double step = now - lastNow;
		if( step >= 0.0 && step <= kMaxFrameDelta )
			dt = step;
	}
	lastNow = now;
	if( ( testFlags & kTestPerFrameClock ) != 0 && dt > 0.0 )
		dt = 1.0 / 60.0;//the bug: every frame is a sixtieth

	//-------------------------------------------------------------------
	// Buffers, every one allocated before anything is bound.
	//-------------------------------------------------------------------
	int gw = 0, gh = 0;
	CountGrid( OptionIndex( params[ PT_COUNT ], CountOptions() ), gw, gh );
	if( testGridW > 0 && testGridH > 0 )
	{
		gw = testGridW;
		gh = testGridH;
	}
	bool freshState = false;
	if( !EnsureRaster( width, height ) || !EnsureState( gw, gh, freshState ) )
		return FF_FAIL;
	frameState.width      = width;
	frameState.height     = height;
	frameState.gridWidth  = gw;
	frameState.gridHeight = gh;

	//-------------------------------------------------------------------
	// Seeding: the first frame, Reset, a new Count. The same seed every
	// time: the salts are fixed.
	//-------------------------------------------------------------------
	if( params[ PT_RESET ] > 0.5f && lastReset <= 0.5f )
		needSeed = true;
	lastReset = params[ PT_RESET ];
	if( needSeed || freshState )
	{
		Seed();
		needSeed = false;
		owed     = 0.0;
	}

	//-------------------------------------------------------------------
	// Gusts: the event, or a bar crossing at Gust Sync's period.
	//-------------------------------------------------------------------
	ownBeats += dt * ( beatSeen ? hostBpm : 120.0 ) / 60.0;
	const double bars     = beatSeen ? barsCounted + hostBarPhase : ownBeats / 4.0;
	const double syncBars = SyncBars( OptionIndex( params[ PT_GUST_SYNC ], static_cast< int >( Sync::Count ) ) );
	bool gustNow          = params[ PT_GUST ] > 0.5f && lastGust <= 0.5f;
	lastGust              = params[ PT_GUST ];
	if( syncBars > 0.0 )
	{
		//A small epsilon: a host's bar phase of 0.99999 at a downbeat is
		//the downbeat.
		const double count = std::floor( bars / syncBars + 1.0e-6 );
		if( lastSyncCount >= 0.0 && count > lastSyncCount )
			gustNow = true;
		lastSyncCount = count;
	}
	else
		lastSyncCount = -1.0;
	if( gustNow )
	{
		gustStart = modelTime;
		++frameState.gusts;
		frameState.gustStart = gustStart;
	}

	//-------------------------------------------------------------------
	// The clip (the Over), then the steps: one every 1/120 s of host time.
	//-------------------------------------------------------------------
	if( isEffect )
		UpdateMotion( input, dt );
	const model::StepPlan plan = model::PlanSteps( owed, dt, kMaxStepsPerFrame );
	frameState.dropped += plan.dropped;
	frameState.stepsThisFrame = plan.steps;
	RunSteps( plan.steps );
	if( plan.steps == 0 )
		frameState.field = BuildField( GustAt( modelTime ) );
	frameState.modelTime = modelTime;
	frameState.fieldTime = fieldTime;
	frameState.age       = ageSeconds;
	frameState.gust      = GustAt( modelTime );
	//Drawn a step late, between the pair: the time owed past the last step.
	const double blend = exactPoints ? 1.0 : std::clamp( owed, 0.0, 1.0 );
	frameState.blend   = blend;

	//-------------------------------------------------------------------
	// The accumulation: cleared (Trail 0, a fresh buffer, a change between
	// light and ink), or decayed by exp( -dt / Trail ) with this frame's
	// splats weighted by what decayed, so still ink is equally dense at any
	// Trail and any fps.
	//-------------------------------------------------------------------
	const int ground  = OptionIndex( params[ PT_BACKGROUND ], static_cast< int >( Background::Count ) );
	const bool paper  = ground == static_cast< int >( Background::Paper );
	if( paper != accPaper )
		accFresh = true;
	accPaper           = paper;
	const double trail = TrailFromParam( params[ PT_TRAIL ] );
	double decay = 0.0, weight = 1.0;
	drawInto( acc );
	const bool fresh = accFresh || trail <= 0.0;
	if( fresh )
	{
		glClearColor( 0.0f, 0.0f, 0.0f, 0.0f );
		glClear( GL_COLOR_BUFFER_BIT );
	}
	else
	{
		decay  = static_cast< float >( dt > 0.0 ? std::exp( -dt / trail ) : 1.0 );
		weight = 1.0 - decay;
		ScopedShaderBinding bind( decayShader.GetGLID() );
		setFloat( decayShader, "Decay", decay );
		glEnable( GL_BLEND );
		glBlendFunc( GL_ZERO, GL_SRC_COLOR );
		quad.Draw();
		glDisable( GL_BLEND );
	}
	accFresh               = false;
	frameState.decay       = fresh ? 0.0 : decay;
	frameState.frameWeight = weight;

	//Point Size is in pixels of a 1080-line frame, scaled to this one: the
	//same Count and Point Size give the same picture at every raster (the
	//tracers a splat covers, and so the grain, do not change with it).
	const double pointSize = PointSizeFromParam( params[ PT_POINT_SIZE ] ) * height / 1080.0;
	const double radius    = 0.5 + 0.5 * pointSize;
	const double mass      = exactPoints ? 1.0 : kPi * radius * radius / 3.0;
	const double points    = static_cast< double >( gw ) * gh;
	//Density 1 is the ink as it was laid: the mean over the frame would be 1
	//for ink covering all of it, and the seed covers its share.
	const double share     = model::SeedShare( static_cast< model::Seed >( seededMode ), aspect );
	const double gain      = static_cast< double >( width ) * height * share / ( ( ( testFlags & kTestRawGain ) != 0 ? 65536.0 : points ) * mass ) * weight;
	frameState.gain        = gain;
	const PaletteStops stops = Stops( OptionIndex( params[ PT_PALETTE ], static_cast< int >( Palette::Count ) ) );
	if( weight > 0.0 )
	{
		const model::FieldSetup& f = frameState.field;
		ScopedShaderBinding bind( pointShader.GetGLID() );
		FFGLShader& s = pointShader;
		//The field at the drawn time: the last pass's start, plus the steps
		//it ran, minus the step the ink is drawn behind.
		float zf[ model::kMaxOctaves ], dzf[ model::kMaxOctaves ];
		double z[ model::kMaxOctaves ];
		model::OctaveTimes( f, fieldTime, z );
		const double evolve = EvolveFromParam( params[ PT_EVOLVE ] );
		for( int k = 0; k < model::kMaxOctaves; ++k )
		{
			zf[ k ]  = static_cast< float >( z[ k ] );
			dzf[ k ] = static_cast< float >( std::pow( 1.5, k ) * evolve * model::kStep );
		}
		UploadField( s, f, zf, dzf );
		setFloat( s, "FieldS", blend - 1.0 );
		UploadDrops( s, seededMode );
		bindUnit( 0, state[ cur ].TextureID() );
		bindUnit( 1, state[ 1 - cur ].TextureID() );
		setInt( s, "StateNow", 0 );
		setInt( s, "StatePrev", 1 );
		BindClipPsi( s, 3 );
		setIvec2( s, "Grid", gw, gh );
		setFloat( s, "Blend", blend );
		setInt( s, "Fold", f.walls ? 0 : 1 );
		setVec2( s, "Raster", width, height );
		setInt( s, "ColourMode", OptionIndex( params[ PT_COLOUR_BY ], ColourByCount( isEffect ) ) );
		setInt( s, "SeededMode", seededMode );
		setFloat( s, "AgeSeconds", ageSeconds );
		setFloat( s, "SpeedRef", std::max( f.rms, 0.01 ) );
		setFloat( s, "VortRef", std::max( f.vortRms, 1.0e-6 ) );
		setColour( s, "Low", stops.low );
		setColour( s, "Mid", stops.mid );
		setColour( s, "High", stops.high );
		double hue[ 9 ];
		hueMatrix( HueFromParam( params[ PT_HUE ] ), hue );
		setMat3( s, "HueTurn", hue );
		setInt( s, "PaperInk", paper ? 1 : 0 );
		setFloat( s, "SpriteSize", std::ceil( 2.0 * radius ) + 1.0 );
		setFloat( s, "Radius", radius );
		setFloat( s, "Gain", gain );
		setInt( s, "Exact", exactPoints ? 1 : 0 );
		if( isEffect )
		{
			bindUnit( 2, input->Handle );
			setInt( s, "ClipIn", 2 );
			setInt( s, "ClipFiltered", ( testFlags & kTestClipFiltered ) != 0 ? 1 : 0 );
		}
		drawInto( acc );
		glEnable( GL_BLEND );
		glBlendFunc( GL_ONE, GL_ONE );
		glEnable( GL_PROGRAM_POINT_SIZE );
		glBindVertexArray( emptyVao );
		glDrawArrays( GL_POINTS, 0, gw * gh );
		glDisable( GL_BLEND );
		unbindUnits( 4 );
	}

	//-------------------------------------------------------------------
	// The glow: the tone-mapped layer, blurred at half resolution.
	//-------------------------------------------------------------------
	const double exposure   = ExposureFromParam( params[ PT_EXPOSURE ] );
	const double glowAmount = GlowFromParam( params[ PT_GLOW ] );
	if( glowAmount > 0.0 )
	{
		drawInto( layer );
		{
			ScopedShaderBinding bind( toneShader.GetGLID() );
			bindUnit( 0, acc.TextureID() );
			setInt( toneShader, "Acc", 0 );
			setFloat( toneShader, "Exposure", exposure );
			setInt( toneShader, "PaperInk", paper ? 1 : 0 );
			quad.Draw();
			unbindUnits( 1 );
		}
		const double sigma = std::max( 0.5, GlowRadiusFromParam( params[ PT_GLOW_RADIUS ] ) * height * 0.5 );//half-res pixels
		const int taps     = static_cast< int >( std::ceil( 2.5 * sigma ) );
		auto blur = [ & ]( PassBuffer& from, PassBuffer& to, double sx, double sy ) {
			drawInto( to );
			ScopedShaderBinding bind( blurShader.GetGLID() );
			bindUnit( 0, from.TextureID() );
			setInt( blurShader, "Source", 0 );
			setVec2( blurShader, "Step", sx, sy );
			setInt( blurShader, "Radius", taps );
			setFloat( blurShader, "Sigma", sigma );
			quad.Draw();
			unbindUnits( 1 );
		};
		blur( layer, glowTmp, 2.0 / width, 0.0 );
		blur( glowTmp, glow, 0.0, 1.0 / glow.GetHeight() );
	}

	//-------------------------------------------------------------------
	// The picture, into the host's framebuffer.
	//-------------------------------------------------------------------
	glBindFramebuffer( GL_FRAMEBUFFER, pgl->HostFBO );
	glViewport( hostViewport[ 0 ], hostViewport[ 1 ], hostViewport[ 2 ], hostViewport[ 3 ] );
	{
		ScopedShaderBinding bind( compositeShader.GetGLID() );
		FFGLShader& s = compositeShader;
		bindUnit( 0, acc.TextureID() );
		bindUnit( 1, glow.TextureID() );
		setInt( s, "Acc", 0 );
		setInt( s, "Glow", 1 );
		setVec2( s, "ViewOrigin", hostViewport[ 0 ], hostViewport[ 1 ] );
		setVec2( s, "Raster", width, height );
		setFloat( s, "Exposure", exposure );
		setFloat( s, "GlowAmount", glowAmount );
		setInt( s, "Ground", ground );
		setColour( s, "PaperTone", PaperColour() );
		setColour( s, "GroundBottom", stops.groundBottom );
		setColour( s, "GroundTop", stops.groundTop );
		setFloat( s, "Grain", GrainFromParam( params[ PT_GRAIN ] ) );
		setUint( s, "GrainSeed", static_cast< unsigned int >( static_cast< long long >( std::floor( now * 24.0 ) ) & 0x7fffffff ) );
		setInt( s, "TestView", testView );
		if( isEffect )
		{
			bindUnit( 2, input->Handle );
			setInt( s, "ClipIn", 2 );
			setInt( s, "CompositeMode", OptionIndex( params[ PT_COMPOSITE ], static_cast< int >( Composite::Count ) ) );
			setFloat( s, "MixAmount", MixFromParam( params[ PT_MIX ] ) );
		}
		quad.Draw();
		unbindUnits( isEffect ? 3 : 2 );
	}
	return FF_SUCCESS;
}

//---------------------------------------------------------------------------
std::vector< float > EddyPlugin::ReadStateForTest()
{
	if( !state[ cur ].IsValid() )
		return {};
	std::vector< float > data( static_cast< size_t >( gridW ) * gridH * 4 );
	glBindTexture( GL_TEXTURE_2D, state[ cur ].TextureID() );
	glPixelStorei( GL_PACK_ALIGNMENT, 1 );
	glGetTexImage( GL_TEXTURE_2D, 0, GL_RGBA, GL_FLOAT, data.data() );
	glBindTexture( GL_TEXTURE_2D, 0 );
	return data;
}

bool EddyPlugin::LoadStateForTest( const std::vector< float >& xyzw )
{
	if( !state[ cur ].IsValid() || xyzw.size() != static_cast< size_t >( gridW ) * gridH * 4 )
		return false;
	for( PassBuffer* b : { &state[ 0 ], &state[ 1 ] } )
	{
		glBindTexture( GL_TEXTURE_2D, b->TextureID() );
		glPixelStorei( GL_UNPACK_ALIGNMENT, 1 );
		glTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, gridW, gridH, GL_RGBA, GL_FLOAT, xyzw.data() );
	}
	glBindTexture( GL_TEXTURE_2D, 0 );
	return true;
}

bool EddyPlugin::AdvanceForTest( int steps )
{
	if( !state[ cur ].IsValid() || !stepShader.IsReady() )
		return false;
	GLint viewport[ 4 ], fbo = 0;
	glGetIntegerv( GL_VIEWPORT, viewport );
	glGetIntegerv( GL_FRAMEBUFFER_BINDING, &fbo );
	RunSteps( steps );
	glBindFramebuffer( GL_FRAMEBUFFER, static_cast< GLuint >( fbo ) );
	glViewport( viewport[ 0 ], viewport[ 1 ], viewport[ 2 ], viewport[ 3 ] );
	return true;
}

std::vector< float > EddyPlugin::ProbeForTest( const std::vector< float >& uv, double s )
{
	const int n = static_cast< int >( uv.size() / 2 );
	if( n <= 0 || !probeShader.IsReady() )
		return {};
	const int w = std::min( n, 1024 ), h = ( n + w - 1 ) / w;
	std::vector< float > points( static_cast< size_t >( w ) * h * 4, 0.5f );
	for( int i = 0; i < n; ++i )
	{
		points[ 4 * i ]     = uv[ 2 * i ];
		points[ 4 * i + 1 ] = uv[ 2 * i + 1 ];
	}
	if( !probePoints.Ensure( w, h, GL_RGBA32F, PassBuffer::Sampling::Nearest )
	    || !probeOut.Ensure( w, h, GL_RGBA32F, PassBuffer::Sampling::Nearest ) )
		return {};
	GLint viewport[ 4 ], fbo = 0;
	glGetIntegerv( GL_VIEWPORT, viewport );
	glGetIntegerv( GL_FRAMEBUFFER_BINDING, &fbo );
	glBindTexture( GL_TEXTURE_2D, probePoints.TextureID() );
	glPixelStorei( GL_UNPACK_ALIGNMENT, 1 );
	glTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_FLOAT, points.data() );
	glBindTexture( GL_TEXTURE_2D, 0 );
	const model::FieldSetup f = FieldForTest();
	double z[ model::kMaxOctaves ];
	model::OctaveTimes( f, fieldTime, z );
	const double evolve = EvolveFromParam( params[ PT_EVOLVE ] );
	float zf[ model::kMaxOctaves ], dzf[ model::kMaxOctaves ];
	for( int k = 0; k < model::kMaxOctaves; ++k )
	{
		zf[ k ]  = static_cast< float >( z[ k ] );
		dzf[ k ] = static_cast< float >( std::pow( 1.5, k ) * evolve * model::kStep );
	}
	std::vector< float > out( static_cast< size_t >( w ) * h * 4 );
	{
		drawInto( probeOut );
		ScopedShaderBinding bind( probeShader.GetGLID() );
		UploadField( probeShader, f, zf, dzf );
		bindUnit( 0, probePoints.TextureID() );
		setInt( probeShader, "Points", 0 );
		BindClipPsi( probeShader, 1 );
		setFloat( probeShader, "ProbeS", s );
		quad.Draw();
		unbindUnits( 2 );
		glPixelStorei( GL_PACK_ALIGNMENT, 1 );
		glReadPixels( 0, 0, w, h, GL_RGBA, GL_FLOAT, out.data() );
	}
	glBindFramebuffer( GL_FRAMEBUFFER, static_cast< GLuint >( fbo ) );
	glViewport( viewport[ 0 ], viewport[ 1 ], viewport[ 2 ], viewport[ 3 ] );
	out.resize( static_cast< size_t >( n ) * 4 );
	return out;
}

std::vector< float > EddyPlugin::ReadClipPsiForTest( int& gridWidth, int& gridHeight )
{
	gridWidth  = lumaW;
	gridHeight = lumaH;
	if( !isEffect || !motion[ motionCur ].IsValid() )
		return {};
	std::vector< float > data( static_cast< size_t >( lumaW ) * lumaH * 2 );
	glBindTexture( GL_TEXTURE_2D, motion[ motionCur ].TextureID() );
	glPixelStorei( GL_PACK_ALIGNMENT, 1 );
	glGetTexImage( GL_TEXTURE_2D, 0, GL_RG, GL_FLOAT, data.data() );
	glBindTexture( GL_TEXTURE_2D, 0 );
	return data;
}

//---------------------------------------------------------------------------
FFResult EddyPlugin::DeInitGL()
{
	for( FFGLShader* shader : { &seedShader, &stepShader, &pointShader, &decayShader, &toneShader, &blurShader, &compositeShader,
	                            &probeShader, &lumaShader, &lumaBlurShader, &motionShader } )
		shader->FreeGLResources();
	quad.Release();
	if( emptyVao != 0 )
		glDeleteVertexArrays( 1, &emptyVao );
	emptyVao = 0;
	for( PassBuffer* buffer : { &state[ 0 ], &state[ 1 ], &acc, &layer, &glowTmp, &glow, &lumaGrid, &lumaTmp, &lumaNow, &lumaPrev,
	                            &motion[ 0 ], &motion[ 1 ], &probePoints, &probeOut } )
		buffer->Destroy();
	gridW = gridH = rasterW = rasterH = 0;
	needSeed      = true;
	accFresh      = true;
	lumaPrevValid = false;
	return FF_SUCCESS;
}

//---------------------------------------------------------------------------
FFResult EddyPlugin::SetTime( double time )
{
	hostTime = time;
	return FF_SUCCESS;
}

void EddyPlugin::SetBeatInfo( float newBpm, float newBarPhase )
{
	CFFGLPlugin::SetBeatInfo( newBpm, newBarPhase );
	if( newBpm > 0.0f )
	{
		beatSeen = true;
		hostBpm  = newBpm;
	}
	const double phase = std::clamp( static_cast< double >( newBarPhase ), 0.0, 1.0 );
	//The phase wraps at every downbeat: a fall of more than half a bar is
	//one, a small step back is the host's jitter.
	if( lastBarPhase >= 0.0 && phase < lastBarPhase - 0.5 )
		barsCounted += 1.0;
	lastBarPhase = phase;
	hostBarPhase = phase;
}

char* EddyPlugin::GetTextParameter( unsigned int index )
{
	if( index < hostOrder.size() && hostOrder[ index ] == PT_ABOUT_TEXT )
	{
		static const std::string text = stoatworks::about::textParam( 0 );
		return const_cast< char* >( text.c_str() );
	}
	return CFFGLPlugin::GetTextParameter( index );
}

FFResult EddyPlugin::SetTextParameter( unsigned int index, const char* value )
{
	if( index < hostOrder.size() && hostOrder[ index ] == PT_ABOUT_TEXT )
		return FF_SUCCESS;
	return CFFGLPlugin::SetTextParameter( index, value );
}

char* EddyPlugin::GetParameterDisplay( unsigned int index )
{
	//Never CFFGLPlugin's: it dereferences the host pointer, which an offline
	//harness does not have.
	if( index >= hostOrder.size() )
		return nullptr;
	const unsigned int id = hostOrder[ index ];
	if( id == PT_ABOUT_TEXT )
		return GetTextParameter( index );
	displayValue = DisplayOf( id, params[ id ] );
	if( displayValue.empty() )
	{
		char buffer[ 32 ] = {};
		std::snprintf( buffer, sizeof( buffer ), "%.4g", params[ id ] );
		displayValue = buffer;
	}
	return displayValue.data();
}

FFResult EddyPlugin::SetFloatParameter( unsigned int index, float value )
{
	if( index >= hostOrder.size() )
		return FF_FAIL;
	const unsigned int id = hostOrder[ index ];
	if( id >= PT_ABOUT_TEXT )
		return stoatworks::about::handleParam( id - PT_ABOUT_TEXT, value ) ? FF_SUCCESS : FF_FAIL;
	params[ id ] = value;
	return FF_SUCCESS;
}

float EddyPlugin::GetFloatParameter( unsigned int index )
{
	return index < hostOrder.size() ? params[ hostOrder[ index ] ] : 0.0f;
}

void EddyPlugin::SetById( unsigned int id, float value )
{
	const int host = HostIndexOf( id );
	if( host >= 0 )
		SetFloatParameter( static_cast< unsigned int >( host ), value );
}

} // namespace eddy
