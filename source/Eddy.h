#pragma once

#include "Controls.h"
#include "Model.h"
#include "PassBuffer.h"

#include <FFGLSDK.h>

// After FFGLSDK.h, which is where FFUInt32 comes from.
#include "StoatworksAboutParams.h"

#include <string>
#include <vector>

namespace eddy
{
/// What a frame did, for the harness and the log.
struct FrameState
{
	int width = 0, height = 0;
	int gridWidth = 0, gridHeight = 0;
	long long steps    = 0;    ///< RK4 steps since InitGL
	long long dropped  = 0;    ///< steps the per-frame cap dropped
	int stepsThisFrame = 0;
	double modelTime   = 0.0;  ///< steps * h, seconds
	double fieldTime   = 0.0;  ///< the noise's time (Evolve-seconds)
	double age         = 0.0;  ///< model seconds since the last seed
	int seeds          = 0;    ///< seeds so far (first frame, Reset, a new Count)
	int seededMode     = 0;    ///< the Seed the ink was laid with
	double gust        = 0.0;  ///< the gust's level at the frame's end
	int gusts          = 0;    ///< gusts started so far
	double gustStart   = -1.0; ///< the model time the last one started
	double blend       = 1.0;  ///< where between its last two steps the ink is drawn
	double gain        = 0.0;
	double frameWeight = 1.0;
	double decay       = 1.0;
	double motionMean  = 0.0;  ///< the Over: mean |M| over the grid (read back only for the harness)
	model::FieldSetup field;   ///< the field of the last step (or, with none, the frame's)
	float passZ[ model::kMaxOctaves ]  = {};///< the last pass's noise times, as uploaded
	float passDZ[ model::kMaxOctaves ] = {};
};

/// Test flags (harness only). Each makes the plugin wrong on purpose: the
/// --negative models.
enum TestFlag : int
{
	kTestEuler          = 1,   ///< forward Euler in place of RK4
	kTestGradient       = 2,   ///< v = grad psi, not curl psi
	kTestDifferenced    = 4,   ///< curl psi by central differences, a coarse step
	kTestPerFrameClock  = 8,   ///< every frame taken as 1/60 s: the fps bug
	kTestRawGain        = 16,  ///< the splat gain not divided by the Count
	kTestNoRamp         = 32,  ///< Walls without the ramp
	kTestMotionPerFrame = 64,  ///< the Over's motion a frame (times 60), not a second
	kTestClipFiltered   = 128, ///< the Over's Clip colour read filtered, off-centre
	kTestClipGradient   = 256, ///< the Over: the clip's luma gradient as velocity
	kTestScaleAsMotion  = 512, ///< the Over: a Clip Scale change counted as the clip moving
};

/**
    The plugin: the source (`isEffect` false), ink carried by a curl-noise
    flow; and the Over (`isEffect` true), the same ink over a clip whose luma
    is part of the stream function. One class, two registrations; see
    SourcePlugin.cpp and EffectPlugin.cpp.

    Host indices are NOT ParamIds: each plugin declares its own dense list,
    `HostOrder( isEffect )`. The host-facing calls translate; everything
    inside works in ParamIds.

    Time is the host's, frame to frame in double. Every rate is per second of
    it: the steps (one every 1/120 s), the noise's evolution, the gust's
    decay, the trail's fade, the clip's motion.
*/
class EddyPlugin : public CFFGLPlugin
{
public:
	explicit EddyPlugin( bool isEffect );
	~EddyPlugin() override = default;

	FFResult InitGL( const FFGLViewportStruct* viewport ) override;
	FFResult ProcessOpenGL( ProcessOpenGLStruct* input ) override;
	FFResult DeInitGL() override;

	FFResult SetFloatParameter( unsigned int index, float value ) override;
	float GetFloatParameter( unsigned int index ) override;
	char* GetTextParameter( unsigned int index ) override;
	/// The base class's stub fails, and a failed default deletes the instance
	/// -- so without this no real host can load the plugin.
	FFResult SetTextParameter( unsigned int index, const char* value ) override;
	char* GetParameterDisplay( unsigned int index ) override;
	FFResult SetTime( double time ) override;
	void SetBeatInfo( float bpm, float barPhase ) override;

	bool IsEffect() const
	{
		return isEffect;
	}
	unsigned int ParamCount() const
	{
		return static_cast< unsigned int >( hostOrder.size() );
	}
	int HostIndexOf( unsigned int id ) const
	{
		return id < PT_COUNT_ALL ? idToHost[ id ] : -1;
	}
	void SetById( unsigned int id, float value );
	float GetById( unsigned int id ) const
	{
		return id < PT_COUNT_ALL ? params[ id ] : 0.0f;
	}

	//-------------------------------------------------------------------
	// For the harness. Nothing in the plugin's own operation calls these.
	//-------------------------------------------------------------------
	void SetClockScaleForTest( double scale )
	{
		clockScale = scale;
	}
	void SetTestFlagsForTest( int flags )
	{
		testFlags = flags;
	}
	void SetTestViewForTest( int view )
	{
		testView = view;
	}
	/// The --paint view: every tracer one pixel, at its pixel's centre.
	void SetExactPointsForTest( bool on )
	{
		exactPoints = on;
	}
	/// A state grid of this size instead of Count's (0, 0: Count's).
	void SetGridForTest( int w, int h )
	{
		testGridW = w;
		testGridH = h;
	}
	/// Only octave k of the field (-1: all), for --spectrum.
	void SetOctaveOnlyForTest( int k )
	{
		octaveOnly = k;
	}
	/// The --negative Differenced model's step, frame heights.
	void SetDifferenceStepForTest( double fh )
	{
		testFdStep = fh;
	}
	void SetFieldTimeForTest( double t )
	{
		fieldTime = t;
	}
	/// The state, xyzw a tracer (u, v, origin u, origin v), row 0 first.
	std::vector< float > ReadStateForTest();
	bool LoadStateForTest( const std::vector< float >& xyzw );
	/// `steps` steps now, outside any frame (context current).
	bool AdvanceForTest( int steps );
	/// The field at (u, v) points, `s` steps past the current field time:
	/// ( vx, vy, psi, lap psi ) a point.
	std::vector< float > ProbeForTest( const std::vector< float >& uv, double s );
	/// The Over's grid: ( M, the clip's psi ) a node, row 0 first.
	std::vector< float > ReadClipPsiForTest( int& gridWidth, int& gridHeight );
	/// The field the plugin would use now (current controls, the gust now).
	model::FieldSetup FieldForTest() const;
	const FrameState& LastFrame() const
	{
		return frameState;
	}

private:
	void UpdateClock();
	bool EnsureState( int gridWidth, int gridHeight, bool& fresh );
	bool EnsureRaster( int width, int height );
	void Seed();
	void RunSteps( int steps );
	void StepPass( int steps, double gust );
	model::FieldSetup BuildField( double gust ) const;
	double GustAt( double t ) const;
	void UploadField( ffglex::FFGLShader& shader, const model::FieldSetup& f, const float z[], const float dz[] );
	void UploadDrops( ffglex::FFGLShader& shader, int seedMode );
	void BindClipPsi( ffglex::FFGLShader& shader, int unit );
	void UpdateMotion( const FFGLTextureStruct* input, double dt );

	const bool isEffect;
	const std::vector< unsigned int >& hostOrder;
	int idToHost[ PT_COUNT_ALL ];
	float params[ PT_COUNT_ALL ] = {};
	std::string displayValue;

	ffglex::FFGLShader seedShader, stepShader, pointShader, decayShader, toneShader, blurShader, compositeShader, probeShader,
		lumaShader, lumaBlurShader, motionShader;
	ffglex::FFGLScreenQuad quad;
	GLuint emptyVao = 0;
	PassBuffer state[ 2 ];
	int cur = 0;
	PassBuffer acc, layer, glowTmp, glow;
	PassBuffer lumaGrid, lumaTmp, lumaNow, lumaPrev, motion[ 2 ];
	int motionCur = 0;
	PassBuffer probePoints, probeOut;
	int gridW = 0, gridH = 0;
	int rasterW = 0, rasterH = 0;
	int lumaW = 0, lumaH = 0;
	bool accFresh = true, accPaper = false;
	bool lumaPrevValid = false;
	double lumaPrevSigma = -1.0; ///< the blur (cells) lumaPrev was made with
	double aspect = 16.0 / 9.0;

	double owed        = 0.0;
	double modelTime   = 0.0;
	double fieldTime   = 0.0;
	double ageSeconds  = 0.0;
	float lastReset    = 0.0f;
	float lastGust     = 0.0f;
	bool needSeed      = true;
	int seededMode     = 0;
	double gustStart   = -1.0e9;
	double lastSyncCount = -1.0;

	//The host's tempo: its bars counted from the bar phase wrapping.
	bool beatSeen       = false;
	float hostBpm       = 120.0f;
	double lastBarPhase = -1.0;
	double barsCounted  = 0.0;
	double hostBarPhase = 0.0;
	double ownBeats     = 0.0;

	//Time. Resolume sends milliseconds, harnesses seconds: voted on.
	double hostTime = -1.0, lastRawTime = -1.0, lastWallTime = -1.0, wallStart = -1.0;
	double clockScale = 0.0;
	int secondsVotes = 0, millisVotes = 0;
	double now = 0.0, lastNow = -1.0;
	bool settledJump = false;

	FrameState frameState;
	int testFlags      = 0;
	int testView       = 0;
	bool exactPoints   = false;
	int testGridW = 0, testGridH = 0;
	int octaveOnly     = -1;
	double testFdStep  = 0.0;
};

} // namespace eddy
