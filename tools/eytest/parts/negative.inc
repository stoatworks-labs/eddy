//===========================================================================
// --negative: each check against a wrong model; every one must FAIL.
//===========================================================================
int runNegative()
{
	struct Case
	{
		const char* name;
		std::function< int( const Perturb& ) > run;
		Perturb perturb;
		const char* what;
	};
	std::vector< Case > cases;
	auto add = [ & ]( const char* name, std::function< int( const Perturb& ) > run, auto edit, const char* what ) {
		Perturb p;
		edit( p );
		cases.push_back( { name, run, p, what } );
	};
	add( "div", runDiv, []( Perturb& p ) { p.flags = kTestGradient; }, "the plugin: v = grad psi, not curl psi" );
	add( "liouville", runLiouville, []( Perturb& p ) { p.flags = kTestGradient; }, "the plugin: v = grad psi, not curl psi" );
	add( "contour", runContour, []( Perturb& p ) { p.flags = kTestGradient; }, "the plugin: v = grad psi, not curl psi" );
	add( "div", runDiv, []( Perturb& p ) { p.flags = kTestDifferenced; }, "the plugin: curl psi by central differences, 0.02 fh apart" );
	add( "rk4", runRk4, []( Perturb& p ) { p.flags = kTestEuler; }, "the plugin: forward Euler for RK4" );
	add( "fps", runFps, []( Perturb& p ) { p.flags = kTestPerFrameClock; }, "the plugin: every frame 1/60 s" );
	add( "trail", runTrail, []( Perturb& p ) { p.flags = kTestPerFrameClock; }, "the plugin: every frame 1/60 s (the trail)" );
	add( "gust", runGust, []( Perturb& p ) { p.flags = kTestPerFrameClock; }, "the plugin: every frame 1/60 s (the gust's decay)" );
	add( "count", runCount, []( Perturb& p ) { p.flags = kTestRawGain; }, "the plugin: the splat gain not divided by Count" );
	add( "walls", runWalls, []( Perturb& p ) { p.flags = kTestNoRamp; }, "the plugin: Walls without the ramp" );
	add( "contour", runContour, []( Perturb& p ) { p.flags = kTestClipGradient; }, "the plugin: the clip's luma gradient as velocity" );
	add( "flux", runFlux, []( Perturb& p ) { p.flags = kTestClipGradient; }, "the plugin: the clip's luma gradient as velocity" );
	add( "liouville", runLiouville, []( Perturb& p ) { p.flags = kTestClipGradient; }, "the plugin: the clip's luma gradient as velocity" );
	add( "motion", runMotion, []( Perturb& p ) { p.flags = kTestMotionPerFrame; }, "the plugin: the clip's motion a frame (x60), not a second" );
	add( "motion", runMotion, []( Perturb& p ) { p.flags = kTestPerFrameClock; }, "the plugin: every frame 1/60 s (the motion and its lag)" );
	add( "motion", runMotion, []( Perturb& p ) { p.flags = kTestScaleAsMotion; }, "the plugin: a Clip Scale change counted as the clip moving" );
	add( "paint", runPaint, []( Perturb& p ) { p.flags = kTestClipFiltered; }, "the plugin: the clip's colour read filtered, half a pixel off" );
	add( "mix0", runMix0, []( Perturb& p ) { p.mixSlack = 1.0 / 4096.0; }, "expect the clip 1/4096 brighter" );
	add( "gust", runGust, []( Perturb& p ) { p.extraBars = 1; }, "expect the synced gusts a bar late" );

	std::printf( "\n=== negative: %zu wrong models, each must FAIL its check\n", cases.size() );
	int caught = 0;
	for( const Case& c : cases )
	{
		const int before = g_failures;
		std::FILE* saved = stdout;
		stdout           = std::fopen( "/dev/null", "w" );
		c.run( c.perturb );
		std::fclose( stdout );
		stdout            = saved;
		const bool failed = g_failures > before;
		g_failures        = before;
		std::printf( "  %s  --%-10s %s\n", failed ? "ok  " : "MISS", c.name, c.what );
		std::fflush( stdout );
		if( failed )
			++caught;
	}
	std::printf( "\n  %d of %zu wrong models caught\n", caught, cases.size() );
	if( caught != static_cast< int >( cases.size() ) )
		++g_failures;
	return 0;
}

//===========================================================================
// --bench: ms a frame.
//===========================================================================
int runBench()
{
	std::printf( "\n=== bench: ms a frame, glFinish both sides, 60 frames at 60 fps, the defaults but Count; just after Reset / 20 model s on\n" );
	std::printf( "  %-26s %16s %16s %16s\n", "", "720p", "1080p", "4K" );
	struct Row
	{
		const char* name;
		bool over;
		std::vector< std::pair< unsigned int, float > > set;
	};
	const Row rows[] = {
		{ "source, 256k", false, { { PT_COUNT, 2.0f } } },
		{ "source, 1M", false, { { PT_COUNT, 4.0f } } },
		{ "source, 4M", false, { { PT_COUNT, 6.0f } } },
		{ "source, 1M, Turbulence 1", false, { { PT_COUNT, 4.0f }, { PT_TURBULENCE, 1.0f } } },
		{ "source, 1M, Speed colour", false, { { PT_COUNT, 4.0f }, { PT_COLOUR_BY, 1.0f } } },
		{ "Over, 256k", true, { { PT_COUNT, 2.0f } } },
		{ "Over, 1M", true, { { PT_COUNT, 4.0f } } },
		{ "Over, 4M", true, { { PT_COUNT, 6.0f } } },
	};
	for( const Row& row : rows )
	{
		std::printf( "  %-26s", row.name );
		for( const auto& size : { std::pair< int, int > { 1280, 720 }, { 1920, 1080 }, { 3840, 2160 } } )
		{
			Rig rig( row.over );
			rig.Init( size.first, size.second );
			for( const auto& s : row.set )
				rig.Set( s.first, s.second );
			auto time60 = [ & ]() {
				glFinish();
				const auto start = std::chrono::steady_clock::now();
				rig.Render( 60 );
				glFinish();
				return std::chrono::duration< double, std::milli >( std::chrono::steady_clock::now() - start ).count() / 60.0;
			};
			rig.Render( 10 );
			const double seeded = time60();
			rig.Warm( 20.0 );
			rig.Render( 5 );
			const double spread = time60();
			std::printf( "   %6.2f /%6.2f", seeded, spread );
			std::fflush( stdout );
		}
		std::printf( "\n" );
	}
	return 0;
}
