/**
    Deliberate errors for --negative. `flags` make the PLUGIN wrong (Eddy.h,
    TestFlag); the rest make a check expect the wrong thing.
*/
struct Perturb
{
	int flags        = 0;
	double mixSlack  = 0.0;///< --mix0 expects the clip plus this
	int extraBars    = 0;  ///< --gust expects the synced onsets this many bars late
};

//---------------------------------------------------------------------------
// Small helpers.
//---------------------------------------------------------------------------
Floats channelOf( const Floats& rgba, int c )
{
	Floats out( rgba.size() / 4 );
	for( size_t i = 0; i < out.size(); ++i )
		out[ i ] = rgba[ i * 4 + static_cast< size_t >( c ) ];
	return out;
}

double meanOf( const Floats& v )
{
	double s = 0.0;
	for( float x : v )
		s += x;
	return v.empty() ? 0.0 : s / static_cast< double >( v.size() );
}

/// Render one frame with a test view and give back its first channel.
Floats viewOf( Rig& rig, int view )
{
	rig.plugin.SetTestViewForTest( view );
	rig.Render( 1 );
	rig.plugin.SetTestViewForTest( 0 );
	return channelOf( rig.Output(), 0 );
}

/// The reference field: the plugin's own setup, with the velocity forced to
/// the model's (a --negative's wrong velocity is the thing under test, not
/// the reference).
model::FieldSetup referenceField( Rig& rig )
{
	model::FieldSetup f = rig.plugin.FieldForTest();
	f.velocity          = model::VelocityModel::Curl;
	f.noRamp            = false;
	return f;
}

/// The velocity in frame heights a second, double.
void velocityFh( const model::FieldSetup& f, double u, double v, const double* z, double& vx, double& vy )
{
	double du = 0.0, dv = 0.0;
	model::Velocity< double >( f, u, v, z, du, dv );
	vx = du * f.aspect;
	vy = dv;
}

/// What the plugin's RunSteps does, without a gust, on the CPU: passes of up
/// to 16 steps, the last step its own pass, each pass's noise times from the
/// double field time (rounded to float for T = float, as the GPU gets them).
template< typename T >
void cpuAdvance( const model::FieldSetup& f, double& fieldTime, double evolve, int steps, std::vector< T >& uv, bool euler = false )
{
	int left = steps;
	while( left > 0 )
	{
		int n = std::min( left - 1, 16 );
		if( n <= 0 )
			n = 1;
		double z[ model::kMaxOctaves ];
		model::OctaveTimes( f, fieldTime, z );
		T z0[ model::kMaxOctaves ], dz[ model::kMaxOctaves ];
		for( int k = 0; k < model::kMaxOctaves; ++k )
		{
			z0[ k ] = static_cast< T >( z[ k ] );
			dz[ k ] = static_cast< T >( std::pow( 1.5, k ) * evolve * model::kStep );
		}
		for( size_t i = 0; i + 1 < uv.size(); i += 2 )
			for( int s = 0; s < n; ++s )
			{
				T zs[ model::kMaxOctaves ];
				for( int k = 0; k < model::kMaxOctaves; ++k )
					zs[ k ] = z0[ k ] + dz[ k ] * static_cast< T >( s );
				model::Rk4< T >( f, zs, dz, static_cast< T >( model::kStep ), uv[ i ], uv[ i + 1 ], euler );//sub-steps inside
			}
		fieldTime += n * evolve * model::kStep;
		left -= n;
	}
}

/// The probe's points: an n x m lattice over the frame, inset by `inset`.
std::vector< float > probeGrid( int n, int m, double inset )
{
	std::vector< float > uv;
	for( int j = 0; j < m; ++j )
		for( int i = 0; i < n; ++i )
		{
			uv.push_back( static_cast< float >( inset + ( 1.0 - 2.0 * inset ) * ( i + 0.5 ) / n ) );
			uv.push_back( static_cast< float >( inset + ( 1.0 - 2.0 * inset ) * ( j + 0.5 ) / m ) );
		}
	return uv;
}

//===========================================================================
// --offline: everything that needs no GL.
//===========================================================================
int runOffline( const Perturb& )
{
	std::printf( "\n=== offline: names, mappings, the noise's moments and derivatives, the field's speed, walls, wrap, stability, the step plan\n" );
	for( bool over : { false, true } )
	{
		EddyPlugin plugin( over );
		std::set< std::string > names;
		bool unique = true, aboutLast = true;
		const auto& order = HostOrder( over );
		for( size_t i = 0; i < order.size(); ++i )
		{
			const std::string name = plugin.GetParamName( static_cast< unsigned int >( i ) );
			unique                 = unique && names.insert( name ).second && name.size() <= 16;
			if( order[ i ] >= PT_ABOUT_TEXT )
				aboutLast = aboutLast && i >= order.size() - ( PT_COUNT_ALL - PT_ABOUT_TEXT );
		}
		Check( unique && aboutLast && order.back() == PT_COUNT_ALL - 1,
		       fmt( "%s: %zu parameters, names unique and at most 16 characters, the About block last", over ? "Over" : "source", order.size() ) );
	}
	{
		struct Pair
		{
			const char* name;
			double ( *from )( float );
			float ( *to )( double );
		};
		const Pair pairs[] = {
			{ "Speed", SpeedFromParam, ParamFromSpeed }, { "Scale", ScaleFromParam, ParamFromScale }, { "Evolve", EvolveFromParam, ParamFromEvolve },
			{ "Gust Decay", GustDecayFromParam, ParamFromGustDecay }, { "Exposure", ExposureFromParam, ParamFromExposure },
			{ "Trail", TrailFromParam, ParamFromTrail }, { "Point Size", PointSizeFromParam, ParamFromPointSize },
			{ "Glow Radius", GlowRadiusFromParam, ParamFromGlowRadius }, { "Clip Flow", ClipFlowFromParam, ParamFromClipFlow },
			{ "Clip Scale", ClipScaleFromParam, ParamFromClipScale }, { "Motion Push", MotionPushFromParam, ParamFromMotionPush },
			{ "Motion Lag", MotionLagFromParam, ParamFromMotionLag },
		};
		double worst = 0.0;
		for( const Pair& p : pairs )
			for( float v : { 0.0f, 0.1f, 0.37f, 0.5f, 0.81f, 1.0f } )
				worst = std::max( worst, static_cast< double >( std::fabs( p.to( p.from( v ) ) - v ) ) );
		Check( within( worst, 1.0e-6 ), fmt( "12 mappings round-trip: worst %.1e (bound 1e-6)", worst ) );
		Check( SpeedFromParam( 1.0f ) == kMaxSpeed && ScaleFromParam( 0.0f ) == 0.2 && ScaleFromParam( 1.0f ) == 1.0,
		       fmt( "the ranges: Speed 0..%.2f fh/s, Scale %.2f..%.2f fh", kMaxSpeed, ScaleFromParam( 0.0f ), ScaleFromParam( 1.0f ) ) );
	}

	//The noise's moments: the exact quadrature against a Monte Carlo of the
	//noise itself. Bound: 4 standard errors of the sample mean.
	{
		std::mt19937_64 rng( 7 );
		std::uniform_real_distribution< double > pos( 0.0, 64.0 ), zt( 0.0, 256.0 );
		const int n = 400000;
		double s[ 3 ] = {}, q[ 3 ] = {};
		for( int i = 0; i < n; ++i )
		{
			const auto a = model::Noise< double >( pos( rng ), pos( rng ), zt( rng ), 0, 0, 0x1234567u + static_cast< uint32_t >( i % 7 ) );
			const double v[ 3 ] = { a.dx * a.dx, a.value * a.value, a.lap * a.lap };
			for( int c = 0; c < 3; ++c )
			{
				s[ c ] += v[ c ];
				q[ c ] += v[ c ] * v[ c ];
			}
		}
		const model::Moments& m  = model::NoiseMoments();
		const double expect[ 3 ] = { m.slope2, m.value2, m.lap2 };
		const char* label[ 3 ]   = { "E[ N_x^2 ]", "E[ N^2 ]", "E[ (lap N)^2 ]" };
		for( int c = 0; c < 3; ++c )
		{
			const double mean = s[ c ] / n, se = std::sqrt( std::max( 0.0, q[ c ] / n - mean * mean ) / n );
			Check( within( std::fabs( mean - expect[ c ] ), 4.0 * se ),
			       fmt( "%-15s quadrature %.6f, Monte Carlo (400k) %.6f: off %.1e (bound 4 SE = %.1e)", label[ c ], expect[ c ], mean,
			            std::fabs( mean - expect[ c ] ), 4.0 * se ) );
		}
	}

	//The analytic derivatives against central differences. The bound is the
	//difference itself measured at two steps (Richardson: the truncation at
	//h is 4/3 of the change from h to h/2), plus double rounding.
	{
		std::mt19937_64 rng( 11 );
		std::uniform_real_distribution< double > pos( 0.0, 32.0 );
		double worstD = 0.0, worstL = 0.0, slackD = 0.0, slackL = 0.0;
		bool ok = true;
		for( int i = 0; i < 2000; ++i )
		{
			const double x = pos( rng ), y = pos( rng ), z = pos( rng );
			auto at        = [ & ]( double px, double py ) { return model::Noise< double >( px, py, z, 0, 0, 99u ); };
			const auto c   = at( x, y );
			auto fd        = [ & ]( double h, double& dx, double& dy, double& lap ) {
                dx  = ( at( x + h, y ).value - at( x - h, y ).value ) / ( 2.0 * h );
                dy  = ( at( x, y + h ).value - at( x, y - h ).value ) / ( 2.0 * h );
                lap = ( at( x + h, y ).dx - at( x - h, y ).dx + at( x, y + h ).dy - at( x, y - h ).dy ) / ( 2.0 * h );
			};
			double dx1, dy1, l1, dx2, dy2, l2;
			fd( 1.0e-3, dx1, dy1, l1 );
			fd( 0.5e-3, dx2, dy2, l2 );
			const double eD = std::max( std::fabs( c.dx - dx2 ), std::fabs( c.dy - dy2 ) );
			const double bD = 2.0 * std::max( std::fabs( dx1 - dx2 ), std::fabs( dy1 - dy2 ) ) + 1.0e-10;
			const double eL = std::fabs( c.lap - l2 ), bL = 2.0 * std::fabs( l1 - l2 ) + 1.0e-9;
			ok              = ok && within( eD, bD ) && within( eL, bL );
			worstD          = std::max( worstD, eD );
			worstL          = std::max( worstL, eL );
			slackD          = std::max( slackD, bD );
			slackL          = std::max( slackL, bL );
		}
		Check( ok, fmt( "analytic d/dx, d/dy against central differences at 2000 points: worst %.1e (each within its Richardson bound, largest %.1e)",
		                worstD, slackD ) );
		Check( ok, fmt( "analytic Laplacian against differences of the analytic gradient: worst %.1e (largest bound %.1e)", worstL, slackL ) );
	}

	//Speed is the noise's RMS velocity: a Monte Carlo over the frame, the
	//noise's time AND its realisation (a fresh hash salt every sample: one
	//periodic field has finitely many lattice gradients, and its own RMS
	//sits within about 1% of the ensemble's -- --spectrum measures the GPU's
	//one), Wrap (no walls), against Speed (1 + 2 g). Bound: 4 standard
	//errors of the RMS (half the relative SE of the mean square).
	for( const auto& c : { std::array< double, 4 > { 0.08, 0.5, 0.0, 0.0 }, { 0.08, 0.5, 0.5, 0.0 }, { 0.08, 0.5, 1.0, 0.0 },
	                       { 0.2, 0.2, 1.0, 0.0 }, { 0.08, 1.0, 0.35, 0.0 }, { 0.08, 0.5, 0.5, 0.5 } } )
	{
		model::FieldControls fc;
		fc.speed      = c[ 0 ];
		fc.scale      = c[ 1 ];
		fc.turbulence = c[ 2 ];
		fc.gust       = c[ 3 ];
		fc.walls      = false;
		fc.aspect     = 16.0 / 9.0;
		model::FieldSetup f = model::MakeField( fc );
		std::mt19937_64 rng( 3 );
		std::uniform_real_distribution< double > unit( 0.0, 1.0 ), time( 0.0, 160.0 );
		const int n = 60000;
		double s = 0.0, q = 0.0;
		for( int i = 0; i < n; ++i )
		{
			for( int k = 0; k < f.octaves; ++k )
				f.oct[ k ].salt = static_cast< uint32_t >( rng() );
			double z[ model::kMaxOctaves ];
			model::OctaveTimes( f, time( rng ), z );
			double vx, vy;
			velocityFh( f, unit( rng ), unit( rng ), z, vx, vy );
			const double e = vx * vx + vy * vy;
			s += e;
			q += e * e;
		}
		const double ms = s / n, rms = std::sqrt( ms );
		const double se     = 0.5 * std::sqrt( std::max( 0.0, q / n - ms * ms ) / n ) / ms * rms;
		const double target = c[ 0 ] * ( 1.0 + model::kGustSpeed * c[ 3 ] );
		Check( within( std::fabs( rms - target ), 4.0 * se ),
		       fmt( "Speed %.2f, Scale %.1f, Turbulence %.1f, gust %.1f: RMS %.5f fh/s against %.5f (off %.1e, bound 4 SE = %.1e; %d octaves, k^-%.2f)",
		            c[ 0 ], c[ 1 ], c[ 2 ], c[ 3 ], rms, target, std::fabs( rms - target ), 4.0 * se, f.octaves, model::SpectralExponent( c[ 2 ] ) ) );
	}

	//Walls: the normal velocity on every wall is exactly zero (psi = 0 and
	//its tangential derivative = 0 there), in double; Wrap: the velocity is
	//periodic to rounding.
	{
		model::FieldControls fc;
		fc.speed = 0.4;
		fc.scale = 0.2;
		fc.turbulence = 1.0;
		fc.walls = true;
		model::FieldSetup f = model::MakeField( fc );
		std::mt19937_64 rng( 5 );
		std::uniform_real_distribution< double > unit( 0.0, 1.0 ), time( 0.0, 200.0 );
		double worst = 0.0, worstPeriodic = 0.0;
		for( int i = 0; i < 4000; ++i )
		{
			double z[ model::kMaxOctaves ];
			model::OctaveTimes( f, time( rng ), z );
			const double t = unit( rng );
			double vx, vy;
			velocityFh( f, 0.0, t, z, vx, vy );
			worst = std::max( worst, std::fabs( vx ) );
			velocityFh( f, 1.0, t, z, vx, vy );
			worst = std::max( worst, std::fabs( vx ) );
			velocityFh( f, t, 0.0, z, vx, vy );
			worst = std::max( worst, std::fabs( vy ) );
			velocityFh( f, t, 1.0, z, vx, vy );
			worst = std::max( worst, std::fabs( vy ) );
		}
		Check( worst == 0.0, fmt( "Walls, the most violent field: the normal velocity on all four walls, 16000 points: worst %.1e fh/s (bound 0)", worst ) );
		f.walls = false;
		fc.walls = false;
		f        = model::MakeField( fc );
		for( int i = 0; i < 4000; ++i )
		{
			double z[ model::kMaxOctaves ];
			model::OctaveTimes( f, time( rng ), z );
			const double t = unit( rng );
			double a[ 2 ], b[ 2 ];
			velocityFh( f, 0.0, t, z, a[ 0 ], a[ 1 ] );
			velocityFh( f, 1.0, t, z, b[ 0 ], b[ 1 ] );
			worstPeriodic = std::max( { worstPeriodic, std::fabs( a[ 0 ] - b[ 0 ] ), std::fabs( a[ 1 ] - b[ 1 ] ) } );
			velocityFh( f, t, 0.0, z, a[ 0 ], a[ 1 ] );
			velocityFh( f, t, 1.0, z, b[ 0 ], b[ 1 ] );
			worstPeriodic = std::max( { worstPeriodic, std::fabs( a[ 0 ] - b[ 0 ] ), std::fabs( a[ 1 ] - b[ 1 ] ) } );
		}
		Check( within( worstPeriodic, 1.0e-12 ), fmt( "Wrap: the velocity at opposite edges, 8000 pairs: worst %.1e fh/s (bound 1e-12)", worstPeriodic ) );
	}

	//Stability and accuracy of the step. The largest velocity gradient (the
	//Jacobian's spectral norm, by differences of the analytic velocity) over
	//40000 points, against the field's gradient scale (the RMS Frobenius
	//gradient, = the RMS vorticity of an isotropic field, plus the walls'
	//ramp terms): the sub-step rule assumes the ratio is under kPeak. Then h / substeps times it, under 1 (RK4's
	//stability region reaches 2.78 on the real axis, 2.83 on the imaginary;
	//under 1 its error per step is small).
	for( const auto& c : { std::array< double, 5 > { 0.06, 0.5, 0.35, 0.0, 1 }, { 0.06, 0.5, 0.35, 0.0, 0 }, { 0.2, 0.5, 1.0, 0.0, 1 },
	                       { 0.2, 0.2, 1.0, 0.0, 0 }, { kMaxSpeed, 1.0, 0.0, 0.0, 1 }, { kMaxSpeed, 0.2, 1.0, 0.0, 1 }, { kMaxSpeed, 0.2, 1.0, 1.0, 1 },
	                       { kMaxSpeed, 0.2, 1.0, 1.0, 0 } } )
	{
		model::FieldControls fc;
		fc.speed      = c[ 0 ];
		fc.scale      = c[ 1 ];
		fc.turbulence = c[ 2 ];
		fc.gust       = c[ 3 ];
		fc.walls      = c[ 4 ] != 0.0;
		const model::FieldSetup f = model::MakeField( fc );
		std::mt19937_64 rng( 9 );
		std::uniform_real_distribution< double > unit( 0.0, 1.0 ), time( 0.0, 200.0 );
		double worst = 0.0;
		const double d = 1.0e-6;
		for( int i = 0; i < 40000; ++i )
		{
			double z[ model::kMaxOctaves ];
			model::OctaveTimes( f, time( rng ), z );
			const double u = unit( rng ), v = unit( rng );
			double a[ 2 ], b[ 2 ], c2[ 2 ], e[ 2 ];
			velocityFh( f, u + d / f.aspect, v, z, a[ 0 ], a[ 1 ] );
			velocityFh( f, u - d / f.aspect, v, z, b[ 0 ], b[ 1 ] );
			velocityFh( f, u, v + d, z, c2[ 0 ], c2[ 1 ] );
			velocityFh( f, u, v - d, z, e[ 0 ], e[ 1 ] );
			const double J[ 4 ] = { ( a[ 0 ] - b[ 0 ] ) / ( 2 * d ), ( c2[ 0 ] - e[ 0 ] ) / ( 2 * d ), ( a[ 1 ] - b[ 1 ] ) / ( 2 * d ),
				                    ( c2[ 1 ] - e[ 1 ] ) / ( 2 * d ) };
			//The spectral norm of a 2x2: sqrt of the largest eigenvalue of J^T J.
			const double p = J[ 0 ] * J[ 0 ] + J[ 2 ] * J[ 2 ], q = J[ 1 ] * J[ 1 ] + J[ 3 ] * J[ 3 ], r = J[ 0 ] * J[ 1 ] + J[ 2 ] * J[ 3 ];
			const double norm = std::sqrt( 0.5 * ( p + q ) + std::sqrt( 0.25 * ( p - q ) * ( p - q ) + r * r ) );
			worst             = std::max( worst, norm );
		}
		const double hs = model::kStep / f.substeps;
		Check( within( worst / f.gradScale, model::kPeak ) && within( hs * worst, model::kStepGradient ),
		       fmt( "%-5s Speed %.2f, Scale %.1f, Turbulence %.2f, gust %.0f (RMS %.2f fh/s): largest |grad v| %.1f /s = %.2f x its scale %.1f (bound %.0f); "
		            "%d sub-step%s, h |grad v| %.3f (bound 1)",
		            fc.walls ? "Walls" : "Wrap", c[ 0 ], c[ 1 ], c[ 2 ], c[ 3 ], f.rms, worst, worst / f.gradScale, f.gradScale, model::kPeak, f.substeps, f.substeps == 1 ? "" : "s",
		            hs * worst ) );
	}

	//The step plan: 10 s of frames at any rate is 1200 steps; a stall is
	//capped at 16 steps and the rest dropped.
	for( double fps : { 60.0, 118.0, 144.0, 23.976 } )
	{
		double owed = 0.0;
		long long steps = 0, dropped = 0;
		const int frames = static_cast< int >( std::llround( 10.0 * fps ) );
		double last      = 0.0;
		for( int i = 1; i <= frames; ++i )
		{
			const double now        = i / fps;
			const model::StepPlan p = model::PlanSteps( owed, now - last, 16 );
			last                    = now;
			steps += p.steps;
			dropped += p.dropped;
		}
		const double expect = frames / fps * 120.0;
		Check( std::fabs( steps - expect ) <= 1.0 && dropped == 0,
		       fmt( "%.3f fps for %d frames (%.4f s): %lld steps (expect %.1f, +-1), %lld dropped", fps, frames, frames / fps, steps, expect, dropped ) );
	}
	{
		double owed             = 0.0;
		const model::StepPlan p = model::PlanSteps( owed, 0.2, 16 );
		Check( p.steps == 16 && p.dropped == 8, fmt( "a 0.2 s stall: %d steps run, %lld dropped (16 and 8)", p.steps, p.dropped ) );
	}
	return 0;
}

//===========================================================================
// --div: the GPU's velocity is divergence-free.
//===========================================================================
int runDiv( const Perturb& perturb )
{
	std::printf( "\n=== div: the GPU field's divergence by central differences, against the same differences of the exact curl in double\n" );
	struct Setting
	{
		const char* name;
		double speed, scale, turbulence;
		bool walls;
	};
	const Setting settings[] = {
		{ "defaults, Walls", 0.06, 0.5, 0.35, true },
		{ "Wrap, Turbulence 1", 0.1, 0.5, 1.0, false },
		{ "most violent, Walls", kMaxSpeed, 0.2, 1.0, true },
	};
	for( const Setting& s : settings )
	{
		Rig rig( false );
		rig.Init( 320, 180 );
		rig.plugin.SetTestFlagsForTest( perturb.flags );
		rig.Quiet();
		rig.Flow( s.speed, s.scale, s.turbulence, s.walls );
		rig.Set( PT_EVOLVE, ParamFromEvolve( 0.1 ) );
		rig.Render( 1 );
		rig.plugin.SetFieldTimeForTest( 37.25 );
		const model::FieldSetup f = referenceField( rig );
		//The stencil's step: small enough that the truncation is a small part
		//of the field's own gradient, large enough that float rounding over
		//2 delta is too.
		const double delta = 2.0e-3;//frame heights
		const std::vector< float > centres = probeGrid( 48, 27, 0.01 );
		const size_t n = centres.size() / 2;
		std::vector< float > pts;
		for( size_t i = 0; i < n; ++i )
		{
			const float u = centres[ 2 * i ], v = centres[ 2 * i + 1 ];
			const float du = static_cast< float >( delta / f.aspect ), dv = static_cast< float >( delta );
			for( const auto& o : { std::pair< float, float > { du, 0.0f }, { -du, 0.0f }, { 0.0f, dv }, { 0.0f, -dv }, { 0.0f, 0.0f } } )
			{
				pts.push_back( u + o.first );
				pts.push_back( v + o.second );
			}
		}
		const std::vector< float > got = rig.plugin.ProbeForTest( pts, 0.0 );
		double z[ model::kMaxOctaves ];
		model::OctaveTimes( f, 37.25, z );
		//Float rounding of the GPU's velocity: the same arithmetic in float
		//on the CPU, against double, at every probe point -- the rounding
		//scale a float evaluation of this field has. The GPU is allowed 8
		//times it (fused multiply-adds, another order of the sums).
		float zf[ model::kMaxOctaves ];
		for( int k = 0; k < model::kMaxOctaves; ++k )
			zf[ k ] = static_cast< float >( z[ k ] );
		double roundV = 0.0, gradScale = 0.0;
		std::vector< double > ref( pts.size() );
		for( size_t p = 0; p < pts.size() / 2; ++p )
		{
			double vx, vy;
			velocityFh( f, pts[ 2 * p ], pts[ 2 * p + 1 ], z, vx, vy );
			ref[ 2 * p ]     = vx;
			ref[ 2 * p + 1 ] = vy;
			float du, dv;
			model::Velocity< float >( f, pts[ 2 * p ], pts[ 2 * p + 1 ], zf, du, dv );
			roundV = std::max( { roundV, std::fabs( du * f.aspect - vx ), std::fabs( dv - vy ) } );
		}
		const double tolV = 8.0 * roundV + 8.0 * kU * f.rms;
		double worstV = 0.0, worstDiv = 0.0, worstRef = 0.0;
		for( size_t i = 0; i < n; ++i )
		{
			const float* g    = &got[ i * 20 ];
			const double* r   = &ref[ i * 10 ];
			const double divG = ( g[ 0 ] - g[ 4 ] ) / ( 2.0 * delta ) + ( g[ 9 ] - g[ 13 ] ) / ( 2.0 * delta );
			const double divR = ( r[ 0 ] - r[ 2 ] ) / ( 2.0 * delta ) + ( r[ 5 ] - r[ 7 ] ) / ( 2.0 * delta );
			worstDiv          = std::max( worstDiv, std::isfinite( divG - divR ) ? std::fabs( divG - divR ) : 1.0e30 );
			worstRef          = std::max( worstRef, std::fabs( divR ) );
			for( int k = 0; k < 5; ++k )
				worstV = std::max( { worstV, std::fabs( g[ 4 * k ] - r[ 2 * k ] ), std::fabs( g[ 4 * k + 1 ] - r[ 2 * k + 1 ] ) } );
			gradScale = std::max( gradScale, std::hypot( ( r[ 0 ] - r[ 2 ] ) / ( 2.0 * delta ), ( r[ 5 ] - r[ 7 ] ) / ( 2.0 * delta ) ) );
		}
		//Four velocities enter a difference, each within tolV.
		const double bound = 4.0 * tolV / ( 2.0 * delta );
		Check( within( worstV, tolV ), fmt( "%-20s velocity at %zu points: worst %.2e fh/s from double (bound %.2e: 8x float's rounding here)", s.name,
		                                     pts.size() / 2, worstV, tolV ) );
		Check( within( worstDiv, bound ),
		       fmt( "%-20s divergence at %zu points: worst %.2e /s from the double stencil (bound %.2e /s), the stencil's own truncation %.2e, "
		            "the field's gradient up to %.1f /s",
		            s.name, n, worstDiv, bound, worstRef, gradScale ) );
	}
	return 0;
}

//===========================================================================
// --liouville: a uniform wash stays uniform.
//===========================================================================
/// Pearson's chi^2 of tracer counts in a G x H grid over the frame, against
/// equal counts. Escaped tracers (Walls) are counted out of every cell.
double chiSquared( const Floats& state, int G, int H, int& outside )
{
	std::vector< double > counts( static_cast< size_t >( G ) * H, 0.0 );
	outside      = 0;
	size_t total = 0;
	for( size_t i = 0; i + 3 < state.size(); i += 4 )
	{
		const double u = state[ i ], v = state[ i + 1 ];
		++total;
		if( !( u >= 0.0 && u < 1.0 && v >= 0.0 && v < 1.0 ) )
		{
			++outside;
			continue;
		}
		counts[ static_cast< size_t >( std::floor( v * H ) ) * G + static_cast< size_t >( std::floor( u * G ) ) ] += 1.0;
	}
	const double e = static_cast< double >( total ) / ( G * H );
	double chi     = 0.0;
	for( double c : counts )
		chi += ( c - e ) * ( c - e ) / e;
	return chi;
}

int runLiouville( const Perturb& perturb )
{
	std::printf( "\n=== liouville: a stratified wash of 256k tracers stays uniform: chi^2 of the counts in 16 x 9 cells against equal counts\n" );
	const int G = 16, H = 9, df = G * H - 1;
	//An incompressible flow maps the wash's cells to regions of equal area,
	//and a stratified sample's count in a region varies at most as an iid
	//sample's: chi^2 is at most df on average. The bound is df plus 6 of its
	//standard deviations sqrt( 2 df ).
	const double bound = df + 6.0 * std::sqrt( 2.0 * df );
	struct Setting
	{
		const char* name;
		bool over, walls;
		double speed, turbulence;
	};
	const Setting settings[] = {
		{ "source, Walls", false, true, 0.12, 0.6 },
		{ "source, Wrap", false, false, 0.12, 0.6 },
		{ "Over, clip only, Walls", true, true, 0.0, 0.6 },
		{ "Over, clip and noise, Wrap", true, false, 0.08, 0.6 },
	};
	for( const Setting& s : settings )
	{
		Rig rig( s.over );
		rig.Init( 320, 180 );
		rig.plugin.SetTestFlagsForTest( perturb.flags );
		rig.Quiet();
		rig.Flow( s.speed, 0.4, s.turbulence, s.walls );
		rig.Set( PT_EVOLVE, ParamFromEvolve( 0.15 ) );
		rig.Set( PT_COUNT, 2.0f );
		rig.SeedWith( model::Seed::Wash );
		if( s.over )
		{
			rig.Set( PT_CLIP_FLOW, 1.0f );
			rig.Set( PT_CLIP_SCALE, ParamFromClipScale( 0.03 ) );
		}
		rig.Render( 2 );
		int outside        = 0;
		const double chi0  = chiSquared( rig.State(), G, H, outside );
		std::string line   = fmt( "%-28s chi^2 at 0 s %.1f", s.name, chi0 );
		bool ok            = true;
		double last        = 0.0;
		for( double t : { 2.0, 8.0, 20.0 } )
		{
			rig.Warm( t - last );
			last           = t;
			const double c = chiSquared( rig.State(), G, H, outside );
			ok             = ok && within( c, bound ) && outside == 0;
			line += fmt( ", %g s %.1f", t, c );
		}
		Check( ok, line + fmt( " (df %d, bound %.1f); %d tracers outside the frame", df, bound, outside ) );
	}
	return 0;
}

//===========================================================================
// --rk4: the GPU integrates as double RK4 does, to float rounding, up to the
// horizon where chaos (not error) separates them.
//===========================================================================
int runRk4( const Perturb& perturb )
{
	std::printf( "\n=== rk4: 4096 tracers on the GPU against double RK4 through the same field; float RK4 on the CPU sets the rounding scale\n" );
	struct Setting
	{
		const char* name;
		double speed, scale, turbulence, evolve;
		bool walls;
	};
	const Setting settings[] = {
		{ "defaults, Walls", 0.06, 0.5, 0.35, 0.05, true },
		{ "fast, Wrap", 0.2, 0.3, 0.8, 0.2, false },
	};
	for( const Setting& s : settings )
	{
		Rig rig( false );
		rig.Init( 320, 180 );
		rig.plugin.SetTestFlagsForTest( perturb.flags );
		rig.Quiet();
		rig.plugin.SetGridForTest( 64, 64 );
		rig.Flow( s.speed, s.scale, s.turbulence, s.walls );
		rig.Set( PT_EVOLVE, ParamFromEvolve( s.evolve ) );
		rig.SeedWith( model::Seed::Wash );
		rig.Set( PT_SPEED, 0.0f );
		rig.Render( 1 );//seeded, nothing moves
		rig.Flow( s.speed, s.scale, s.turbulence, s.walls );
		const Floats start          = rig.State();
		const model::FieldSetup f   = referenceField( rig );
		const double evolve         = EvolveFromParam( ParamFromEvolve( s.evolve ) );
		double fieldTime            = rig.plugin.LastFrame().fieldTime;
		double ftD = fieldTime, ftF = fieldTime, ftP = fieldTime;
		std::vector< double > dbl, pair;
		std::vector< float > flt;
		for( size_t i = 0; i + 3 < start.size(); i += 4 )
		{
			dbl.push_back( start[ i ] );
			dbl.push_back( start[ i + 1 ] );
			flt.push_back( start[ i ] );
			flt.push_back( start[ i + 1 ] );
			pair.push_back( start[ i ] + 1.0e-9 );
			pair.push_back( start[ i + 1 ] );
		}
		auto sep = [ & ]( double du, double dv ) {
			if( !f.walls )
			{
				du -= std::round( du );
				dv -= std::round( dv );
			}
			return std::hypot( du * f.aspect, dv );
		};
		std::string line = fmt( "%-16s", s.name );
		bool ok          = true;
		double horizon   = 0.0, lyap = 0.0;
		int done         = 0;
		for( double t : { 0.5, 1.0, 2.0, 4.0, 8.0 } )
		{
			const int steps = static_cast< int >( std::llround( t / model::kStep ) ) - done;
			done += steps;
			rig.Advance( steps );
			cpuAdvance< double >( f, ftD, evolve, steps, dbl );
			cpuAdvance< float >( f, ftF, evolve, steps, flt );
			cpuAdvance< double >( f, ftP, evolve, steps, pair );
			const Floats gpu = rig.State();
			std::vector< double > eG, eF;
			double logGrowth = 0.0;
			for( size_t i = 0; i < dbl.size() / 2; ++i )
			{
				eG.push_back( sep( gpu[ 4 * i ] - dbl[ 2 * i ], gpu[ 4 * i + 1 ] - dbl[ 2 * i + 1 ] ) );
				eF.push_back( sep( flt[ 2 * i ] - dbl[ 2 * i ], flt[ 2 * i + 1 ] - dbl[ 2 * i + 1 ] ) );
				logGrowth += std::log( std::max( 1.0e-300, sep( pair[ 2 * i ] - dbl[ 2 * i ], pair[ 2 * i + 1 ] - dbl[ 2 * i + 1 ] ) ) / ( 1.0e-9 * f.aspect ) );
			}
			lyap = logGrowth / ( dbl.size() / 2 ) / t;
			std::vector< double > sG = eG, sF = eF;
			std::sort( sG.begin(), sG.end() );
			std::sort( sF.begin(), sF.end() );
			const double medF = sF[ sF.size() / 2 ], p99F = sF[ sF.size() * 99 / 100 ];
			const double medG = sG[ sG.size() / 2 ], p99G = sG[ sG.size() * 99 / 100 ];
			//Past the horizon float's own error has grown to a visible
			//fraction of a pixel and the comparison measures chaos.
			if( medF < 1.0e-4 )
			{
				horizon = t;
				//The GPU's error distribution is float's, scaled: its median
				//and 99th percentile within 16 times float's (a GPU rounds
				//differently, not worse), and every tracer finite.
				const bool here = within( medG, 16.0 * medF + 4.0 * kU ) && within( p99G, 16.0 * p99F + 4.0 * kU );
				ok              = ok && here;
				line += fmt( "; %g s: GPU median %.1e p99 %.1e, float %.1e %.1e", t, medG, p99G, medF, p99F );
			}
		}
		Check( ok && horizon > 0.0,
		       line + fmt( " fh (bound 16x float's; horizon %g s, mean finite-time Lyapunov exponent %.2f /s)", horizon, lyap ) );
	}
	return 0;
}

//===========================================================================
// --walls: no tracer leaves through a wall; Wrap's seams balance.
//===========================================================================
int runWalls( const Perturb& perturb )
{
	std::printf( "\n=== walls: no tracer leaves through a wall, the normal velocity there is exactly 0; Wrap's crossings balance\n" );
	{
		Rig rig( false );
		rig.Init( 320, 180 );
		rig.plugin.SetTestFlagsForTest( perturb.flags );
		rig.Quiet();
		rig.Set( PT_COUNT, 2.0f );
		rig.SeedWith( model::Seed::Wash );
		rig.Flow( kMaxSpeed, 0.2, 1.0, true );
		rig.Set( PT_EVOLVE, ParamFromEvolve( 0.3 ) );
		rig.Render( 1 );
		rig.Warm( 30.0 );
		int outside = 0;
		const Floats st = rig.State();
		for( size_t i = 0; i + 3 < st.size(); i += 4 )
			if( !( st[ i ] >= 0.0f && st[ i ] <= 1.0f && st[ i + 1 ] >= 0.0f && st[ i + 1 ] <= 1.0f ) )
				++outside;
		Check( outside == 0, fmt( "Walls, the most violent field, 256k tracers for 30 model s: %d outside the frame (bound 0)", outside ) );
		std::vector< float > wall;
		for( int i = 0; i <= 256; ++i )
		{
			const float t = i / 256.0f;
			for( const auto& p : { std::pair< float, float > { 0.0f, t }, { 1.0f, t }, { t, 0.0f }, { t, 1.0f } } )
			{
				wall.push_back( p.first );
				wall.push_back( p.second );
			}
		}
		const std::vector< float > v = rig.plugin.ProbeForTest( wall, 0.0 );
		double worst = 0.0;
		for( size_t i = 0; i < v.size() / 4; ++i )
		{
			const int side = static_cast< int >( i % 4 );
			const double n = side < 2 ? v[ 4 * i ] : v[ 4 * i + 1 ];
			worst          = std::max( worst, std::isfinite( n ) ? std::fabs( n ) : 1.0e30 );
		}
		Check( worst == 0.0, fmt( "the GPU's normal velocity at %zu wall points: worst %.1e fh/s (bound 0: the ramp is 0 there in float too)",
		                          v.size() / 4, worst ) );
	}
	{
		//Wrap: the net flux through the seam x = 0 is psi's difference along
		//it, zero for a periodic psi; the count of signed crossings is a sum
		//of +-1s with that mean, within 4 sqrt( crossings ).
		Rig rig( false );
		rig.Init( 320, 180 );
		rig.plugin.SetTestFlagsForTest( perturb.flags );
		rig.Quiet();
		rig.Set( PT_COUNT, 2.0f );
		rig.SeedWith( model::Seed::Wash );
		rig.Flow( 0.2, 0.3, 0.6, false );
		rig.Set( PT_EVOLVE, ParamFromEvolve( 0.2 ) );
		rig.Render( 1 );
		Floats before = rig.State();
		long long net[ 2 ] = {}, all[ 2 ] = {};
		for( int chunk = 0; chunk < 100; ++chunk )
		{
			rig.Advance( 12 );//0.1 s: at most a few hundredths of the frame
			const Floats after = rig.State();
			for( size_t i = 0; i + 3 < after.size(); i += 4 )
				for( int a = 0; a < 2; ++a )
				{
					const double d = after[ i + a ] - before[ i + a ];
					if( d < -0.5 )
					{
						++net[ a ];
						++all[ a ];
					}
					else if( d > 0.5 )
					{
						--net[ a ];
						++all[ a ];
					}
				}
			before = after;
		}
		const bool ok = all[ 0 ] > 1000 && all[ 1 ] > 1000 && std::llabs( net[ 0 ] ) <= 4.0 * std::sqrt( static_cast< double >( all[ 0 ] ) )
		                && std::llabs( net[ 1 ] ) <= 4.0 * std::sqrt( static_cast< double >( all[ 1 ] ) );
		Check( ok, fmt( "Wrap, 256k tracers for 10 model s: %lld crossings of the side seam, net %+lld (bound %.0f); %lld of the top, net %+lld (bound %.0f)",
		                all[ 0 ], net[ 0 ], 4.0 * std::sqrt( static_cast< double >( all[ 0 ] ) ), all[ 1 ], net[ 1 ],
		                4.0 * std::sqrt( static_cast< double >( all[ 1 ] ) ) ) );
	}
	return 0;
}

//===========================================================================
// --spectrum: the GPU field's octave energies and its RMS are the stated ones.
//===========================================================================
/// In-place radix-2 FFT of a complex row (re, im interleaved).
void fft( std::vector< double >& a, int n )
{
	for( int i = 1, j = 0; i < n; ++i )
	{
		int bit = n >> 1;
		for( ; j & bit; bit >>= 1 )
			j ^= bit;
		j ^= bit;
		if( i < j )
		{
			std::swap( a[ 2 * i ], a[ 2 * j ] );
			std::swap( a[ 2 * i + 1 ], a[ 2 * j + 1 ] );
		}
	}
	for( int len = 2; len <= n; len <<= 1 )
	{
		const double ang = -2.0 * kPi / len;
		for( int i = 0; i < n; i += len )
			for( int k = 0; k < len / 2; ++k )
			{
				const double wr = std::cos( ang * k ), wi = std::sin( ang * k );
				double* p = &a[ 2 * ( i + k ) ];
				double* q = &a[ 2 * ( i + k + len / 2 ) ];
				const double tr = q[ 0 ] * wr - q[ 1 ] * wi, ti = q[ 0 ] * wi + q[ 1 ] * wr;
				q[ 0 ] = p[ 0 ] - tr;
				q[ 1 ] = p[ 1 ] - ti;
				p[ 0 ] += tr;
				p[ 1 ] += ti;
			}
	}
}

/// Energy of a W x H periodic velocity grid in octave bands of the
/// wavenumber in cycles per frame HEIGHT: band b holds [ 2^(b-2), 2^(b-1) ),
/// from a quarter cycle (a frame of aspect 2 has modes at half a cycle).
std::vector< double > bandEnergy( const std::vector< float >& probe, int W, int H, double aspect, int bands )
{
	std::vector< double > out( bands, 0.0 );
	for( int c = 0; c < 2; ++c )
	{
		std::vector< double > grid( static_cast< size_t >( W ) * H * 2 );
		for( int j = 0; j < H; ++j )
			for( int i = 0; i < W; ++i )
				grid[ 2 * ( static_cast< size_t >( j ) * W + i ) ] = probe[ 4 * ( static_cast< size_t >( j ) * W + i ) + c ];
		std::vector< double > row( 2 * W ), col( 2 * H );
		for( int j = 0; j < H; ++j )
		{
			std::copy( grid.begin() + 2 * j * W, grid.begin() + 2 * ( j + 1 ) * W, row.begin() );
			fft( row, W );
			std::copy( row.begin(), row.end(), grid.begin() + 2 * j * W );
		}
		for( int i = 0; i < W; ++i )
		{
			for( int j = 0; j < H; ++j )
			{
				col[ 2 * j ]     = grid[ 2 * ( j * W + i ) ];
				col[ 2 * j + 1 ] = grid[ 2 * ( j * W + i ) + 1 ];
			}
			fft( col, H );
			for( int j = 0; j < H; ++j )
			{
				const int ki = i <= W / 2 ? i : i - W, kj = j <= H / 2 ? j : j - H;
				//Cycles per frame height: the frame is aspect heights across.
				const double k = std::hypot( ki / aspect, static_cast< double >( kj ) );
				if( k < 0.25 )
					continue;
				const int b = static_cast< int >( std::floor( std::log2( k ) ) ) + 2;
				if( b < bands )
					out[ b ] += ( col[ 2 * j ] * col[ 2 * j ] + col[ 2 * j + 1 ] * col[ 2 * j + 1 ] ) / ( static_cast< double >( W ) * H * W * H );
			}
		}
	}
	return out;
}

int runSpectrum( const Perturb& perturb )
{
	std::printf( "\n=== spectrum: the GPU field's RMS is Speed and its octave band energies are the k^-n law's, over 48 noise times, Wrap\n" );
	//512 x 256 samples: 256 a frame height, Nyquist 128 cycles; the bands
	//compared stop at half of it (32-64), past which the top octave aliases.
	const int W = 512, H = 256, T = 48, bands = 8;
	for( double turbulence : { 0.0, 0.5, 1.0 } )
	{
		Rig rig( false );
		rig.Init( 512, 256 );//aspect 2: Wrap tiles 4 x 2 cells at Scale 0.5
		rig.plugin.SetTestFlagsForTest( perturb.flags );
		rig.Quiet();
		rig.Flow( 0.1, 0.5, turbulence, false );
		rig.Render( 1 );
		const model::FieldSetup f = referenceField( rig );
		const double n            = model::SpectralExponent( turbulence );
		//Per time: the RMS, every octave's energy alone (the octave mask), and
		//the whole field's band energies.
		std::vector< double > rms2( T ), octE[ model::kMaxOctaves ], bandAll( bands, 0.0 ), bandSum( bands, 0.0 );
		const std::vector< float > grid = probeGrid( W, H, 0.0 );
		for( int t = 0; t < T; ++t )
		{
			rig.plugin.SetFieldTimeForTest( 5.0 * t + 0.37 );
			rig.plugin.SetOctaveOnlyForTest( -1 );
			const std::vector< float > all = rig.plugin.ProbeForTest( grid, 0.0 );
			double e = 0.0;
			for( size_t i = 0; i < all.size(); i += 4 )
				e += all[ i ] * all[ i ] + all[ i + 1 ] * all[ i + 1 ];
			rms2[ t ]                     = e / ( all.size() / 4 );
			const std::vector< double > b = bandEnergy( all, W, H, f.aspect, bands );
			for( int k = 0; k < bands; ++k )
				bandAll[ k ] += b[ k ] / T;
			for( int k = 0; k < f.octaves; ++k )
			{
				rig.plugin.SetOctaveOnlyForTest( k );
				const std::vector< float > one = rig.plugin.ProbeForTest( grid, 0.0 );
				double ek                      = 0.0;
				for( size_t i = 0; i < one.size(); i += 4 )
					ek += one[ i ] * one[ i ] + one[ i + 1 ] * one[ i + 1 ];
				octE[ k ].push_back( ek / ( one.size() / 4 ) );
				const std::vector< double > bk = bandEnergy( one, W, H, f.aspect, bands );
				for( int q = 0; q < bands; ++q )
					bandSum[ q ] += bk[ q ] / T;
			}
		}
		rig.plugin.SetOctaveOnlyForTest( -1 );
		auto meanSe = []( const std::vector< double >& v, double& se ) {
			double s = 0.0, q = 0.0;
			for( double x : v )
			{
				s += x;
				q += x * x;
			}
			const double m = s / v.size();
			se             = std::sqrt( std::max( 0.0, q / v.size() - m * m ) / ( v.size() - 1 ) );
			return m;
		};
		double se2           = 0.0;
		const double ms      = meanSe( rms2, se2 );
		const double rms     = std::sqrt( ms ), seRms = 0.5 * se2 / rms;
		Check( within( std::fabs( rms - 0.1 ), 4.0 * seRms ),
		       fmt( "Turbulence %.1f (%d octaves, n = %.3f): RMS %.4f fh/s against Speed 0.1 (off %.1e, bound 4 SE = %.1e)", turbulence, f.octaves, n, rms,
		            std::fabs( rms - 0.1 ), 4.0 * seRms ) );
		//Octave k's energy over octave 0's is c_k^2 = 2^( k (1 - n) ) times
		//the top octave's fade, squared.
		double se0       = 0.0;
		const double e0  = meanSe( octE[ 0 ], se0 );
		bool ok          = true;
		std::string line = fmt( "Turbulence %.1f octave energies over octave 0's:", turbulence );
		const double count = model::OctaveCount( turbulence );
		for( int k = 1; k < f.octaves; ++k )
		{
			double sek       = 0.0;
			const double ek  = meanSe( octE[ k ], sek );
			const double fade = std::clamp( count - k, 0.0, 1.0 );
			const double want = std::pow( 2.0, k * ( 1.0 - n ) ) * fade * fade;
			const double got  = ek / e0;
			const double se   = got * std::sqrt( ( sek / ek ) * ( sek / ek ) + ( se0 / e0 ) * ( se0 / e0 ) );
			ok                = ok && within( std::fabs( got - want ), 4.0 * se );
			line += fmt( " %d: %.4f (law %.4f, 4 SE %.4f)", k, got, want, 4.0 * se );
		}
		if( f.octaves > 1 )
			Check( ok, line );
		//The whole field's FFT band energies against the sum of its octaves'
		//own: the octaves are independent (their hashes are salted apart),
		//so their energies add in every band, in the mean over the 48 times.
		//And the spectrum's slope: band energy goes as k^(1 - n), so the
		//log-log slope of E(k) between the bands the middle octaves dominate
		//is -n. (A single octave's shape cannot predict the others by
		//shifting: the coarse octaves' periodic lattices hold fewer modes.)
		if( f.octaves > 1 )
		{
			std::string bl = fmt( "Turbulence %.1f FFT bands (cycles per frame height), whole field over the sum of its octaves:", turbulence );
			bool bandOk    = true;
			for( int b = 2; b < bands; ++b )
			{
				const double ratio = bandAll[ b ] / bandSum[ b ];
				bandOk             = bandOk && std::isfinite( ratio ) && std::fabs( ratio - 1.0 ) <= 0.1;
				bl += fmt( " %g-%g: %.3f", std::ldexp( 1.0, b - 2 ), std::ldexp( 1.0, b - 1 ), ratio );
			}
			//From band 2-4 (index 3: octave 1's) to the top octave's band
			//(index 1 + octaves); E(k) is a band's energy over its width.
			const int top      = 1 + f.octaves;
			const double slope = std::log2( ( bandAll[ top ] / std::ldexp( 1.0, top - 2 ) ) / ( bandAll[ 3 ] / 2.0 ) ) / ( top - 3 );
			bandOk             = bandOk && within( std::fabs( slope + n ), 0.15 );
			Check( bandOk, bl + fmt( " (bound 1 +- 0.1); E(k) slope from 2-4 to the top octave's band: %.2f (the law: -%.2f, bound 0.15)", slope, n ) );
		}
	}
	return 0;
}
