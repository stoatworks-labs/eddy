//===========================================================================
// --fps: every rate is per second of the host's clock.
//===========================================================================
int runFps( const Perturb& perturb )
{
	std::printf( "\n=== fps: 10 s of a host at 60, 118 and 144 fps; and Speed by tracer travel: 0.5x for 2 s is 1x for 1 s (Evolve 0)\n" );
	Floats reference;
	for( double fps : { 60.0, 118.0, 144.0 } )
	{
		Rig rig( false );
		rig.Init( 320, 180 );
		rig.plugin.SetTestFlagsForTest( perturb.flags );
		rig.Quiet();
		rig.plugin.SetGridForTest( 64, 64 );
		rig.Flow( 0.06, 0.5, 0.35, true );
		rig.Set( PT_EVOLVE, ParamFromEvolve( 0.05 ) );
		rig.SeedWith( model::Seed::Wash );
		rig.fps = fps;
		rig.Render( static_cast< int >( std::llround( 10.0 * fps ) ) + 1 );
		const FrameState& s = rig.plugin.LastFrame();
		//The state after 1200 steps is the same at every rate but for the
		//passes' boundaries (where the float noise times are rounded): the
		//tracers agree to well under a pixel.
		const Floats st = rig.State();
		double worst    = 0.0;
		if( reference.empty() )
			reference = st;
		else
			for( size_t i = 0; i + 3 < st.size(); i += 4 )
				worst = std::max( worst, std::hypot( ( st[ i ] - reference[ i ] ) * 16.0 / 9.0, st[ i + 1 ] - reference[ i + 1 ] ) );
		Check( std::fabs( s.modelTime - 10.0 ) <= model::kStep && s.dropped == 0 && within( worst, 1.0e-3 ),
		       fmt( "%5.1f fps: model time %.4f s after 10 s (bound +-1 step), %lld dropped, field time %.4f; tracers %.1e fh from 60 fps' (bound 1e-3)",
		            fps, s.modelTime, s.dropped, s.fieldTime, worst ) );
	}
	for( const auto& size : kRasters )
	{
		auto travel = [ & ]( double speed, double seconds ) {
			Rig rig( false );
			rig.Init( size.first, size.second );
			rig.plugin.SetTestFlagsForTest( perturb.flags );
			rig.Quiet();
			rig.plugin.SetGridForTest( 64, 64 );
			rig.Flow( speed, 0.5, 0.35, true );
			rig.SeedWith( model::Seed::Wash );
			rig.fps = 118.0;
			rig.Render( static_cast< int >( std::llround( seconds * 118.0 ) ) + 1 );
			return rig.State();
		};
		const Floats seed = travel( 0.06, 0.0 );
		const Floats a = travel( 0.03, 2.0 ), b = travel( 0.06, 1.0 );
		double meanA = 0.0, meanB = 0.0, worst = 0.0;
		for( size_t i = 0; i + 3 < a.size(); i += 4 )
		{
			meanA += std::hypot( ( a[ i ] - seed[ i ] ) * size.first / size.second, a[ i + 1 ] - seed[ i + 1 ] );
			meanB += std::hypot( ( b[ i ] - seed[ i ] ) * size.first / size.second, b[ i + 1 ] - seed[ i + 1 ] );
			worst = std::max< double >( worst, std::hypot( ( a[ i ] - b[ i ] ) * size.first / size.second, a[ i + 1 ] - b[ i + 1 ] ) );
		}
		meanA /= a.size() / 4;
		meanB /= b.size() / 4;
		//The same streamlines at half the speed for twice the time: the two
		//differ only by RK4's truncation at two step sizes and rounding
		//(--rk4 measures both at under 1e-5 fh in 2 s).
		Check( within( worst, 1.0e-4 ) && meanB > 0.01,
		       fmt( "%dx%d, 118 fps: mean travel %.5f fh at 0.03 fh/s for 2 s, %.5f at 0.06 for 1 s; worst tracer %.1e fh apart (bound 1e-4)", size.first,
		            size.second, meanA, meanB, worst ) );
	}
	return 0;
}

//===========================================================================
// --count: the density is the same at any Count; its noise falls as 1/sqrt(N).
//===========================================================================
int runCount( const Perturb& perturb )
{
	std::printf( "\n=== count: Drops at 64k, 1M and 4M tracers: the density inside the drops is 1, the frame's mean their share; noise as 1/sqrt(N)\n" );
	for( const auto& size : kRasters )
	{
		const int W = size.first, H = size.second;
		double area = 0.0;
		for( int i = 0; i < model::DropCount( model::Seed::Drops ); ++i )
		{
			const model::Drop d = model::DropAt( model::Seed::Drops, i );
			area += kPi * d.radius * d.radius;
		}
		const double share = area / ( static_cast< double >( W ) / H );
		//The interior: pixels inside a drop by at least 3 px, so no splat
		//reaches past the edge.
		std::vector< char > inside( static_cast< size_t >( W ) * H, 0 );
		for( int y = 0; y < H; ++y )
			for( int x = 0; x < W; ++x )
				for( int i = 0; i < model::DropCount( model::Seed::Drops ); ++i )
				{
					const model::Drop d = model::DropAt( model::Seed::Drops, i );
					const double dx = ( ( x + 0.5 ) / W - d.u ) * W / H, dy = ( y + 0.5 ) / H - d.v;
					if( std::hypot( dx, dy ) < d.radius - 3.0 / H )
						inside[ static_cast< size_t >( y ) * W + x ] = 1;
				}
		struct Result
		{
			double mean, sd, total;
			int n;
		};
		std::vector< Result > results;
		bool ok          = true;
		std::string line = fmt( "%dx%d:", W, H );
		for( int count : { 0, 4, 6 } )
		{
			Rig rig( false );
			rig.Init( W, H );
			rig.plugin.SetTestFlagsForTest( perturb.flags );
			rig.Quiet();
			rig.Set( PT_SPEED, 0.0f );
			rig.Set( PT_COUNT, static_cast< float >( count ) );
			rig.SeedWith( model::Seed::Drops );
			rig.Render( 1 );
			const Floats d = viewOf( rig, 1 );
			double s = 0.0, q = 0.0, total = 0.0;
			int n = 0;
			for( size_t i = 0; i < d.size(); ++i )
			{
				total += d[ i ];
				if( !inside[ i ] )
					continue;
				s += d[ i ];
				q += static_cast< double >( d[ i ] ) * d[ i ];
				++n;
			}
			const double mean = s / n, sd = std::sqrt( std::max( 0.0, q / n - mean * mean ) );
			int gw = 0, gh = 0;
			CountGrid( count, gw, gh );
			results.push_back( { mean, sd * std::sqrt( static_cast< double >( gw ) * gh ), total / d.size(), gw * gh } );
			//The mean inside: 1 (the ink as laid), to the splat's sampled mass
			//(a splat's pixel sum varies with where in a pixel it lands, about
			//1% at Point Size 1) and the sampling noise of the interior; the
			//frame's mean is the drops' share of it, 2%.
			const double expect = 1.0;
			const double bound  = 0.02 * expect + 4.0 * sd / std::sqrt( static_cast< double >( n ) );
			ok = ok && within( std::fabs( mean - expect ), bound ) && within( std::fabs( total / d.size() - share ), 0.02 * share );
			line += fmt( " %s: inside %.3f (expect 1, bound %.3f), frame mean %.4f (share %.4f +- 2%%), sd %.3f;", CountName( count ), mean, bound,
			             total / d.size(), share, sd );
		}
		//sd sqrt( N ) is the same at every Count: the noise falls as
		//1/sqrt(N). Two decades of N; the bound allows 15%.
		const double r1 = results[ 1 ].sd / results[ 0 ].sd, r2 = results[ 2 ].sd / results[ 0 ].sd;
		ok              = ok && within( std::fabs( r1 - 1.0 ), 0.15 ) && within( std::fabs( r2 - 1.0 ), 0.15 );
		Check( ok, line + fmt( " sd sqrt(N) at 1M and 4M over 64k's: %.3f, %.3f (1 +- 0.15)", r1, r2 ) );
	}
	return 0;
}

//===========================================================================
// --trail: the accumulation fades as exp( -t / Trail ) at any fps.
//===========================================================================
int runTrail( const Perturb& perturb )
{
	std::printf( "\n=== trail: Reset from Centre to Drops with Trail 1 s: the Centre's old ink fades as exp( -t / 1 s ) at 60 and 144 fps\n" );
	for( const auto& size : kRasters )
		for( double fps : { 60.0, 144.0 } )
		{
			const int W = size.first, H = size.second;
			Rig rig( false );
			rig.Init( W, H );
			rig.plugin.SetTestFlagsForTest( perturb.flags );
			rig.Quiet();
			rig.fps = fps;
			rig.Set( PT_SPEED, 0.0f );
			rig.Set( PT_TRAIL, ParamFromTrail( 1.0 ) );
			const double tau = TrailFromParam( ParamFromTrail( 1.0 ) );
			rig.SeedWith( model::Seed::Centre );
			rig.Render( static_cast< int >( 4.0 * fps ) );//settled: the steady density
			//Pixels in the Centre's disc and in no drop, by a margin.
			const model::Drop c = model::DropAt( model::Seed::Centre, 0 );
			std::vector< size_t > only;
			for( int y = 0; y < H; ++y )
				for( int x = 0; x < W; ++x )
				{
					const double u = ( x + 0.5 ) / W, v = ( y + 0.5 ) / H;
					bool inDrop     = false;
					for( int i = 0; i < model::DropCount( model::Seed::Drops ); ++i )
					{
						const model::Drop d = model::DropAt( model::Seed::Drops, i );
						inDrop = inDrop || std::hypot( ( u - d.u ) * W / H, v - d.v ) < d.radius + 4.0 / H;
					}
					if( !inDrop && std::hypot( ( u - c.u ) * W / H, v - c.v ) < c.radius - 4.0 / H )
						only.push_back( static_cast< size_t >( y ) * W + x );
				}
			auto meanOver = [ & ]( const Floats& d ) {
				double s = 0.0;
				for( size_t i : only )
					s += d[ i ];
				return s / only.size();
			};
			const double steady = meanOver( viewOf( rig, 1 ) );
			rig.SeedWith( model::Seed::Drops );
			rig.Reset();
			const int frames = static_cast< int >( std::llround( fps ) );//1 s after the reset frame
			rig.Render( frames - 1 );
			const double after = meanOver( viewOf( rig, 1 ) );
			//The reset frame and the 1 s of frames after it: frames + 1 decays
			//of exp( -1/fps / tau ) since the steady state was read (the view
			//frame was the steady one's last).
			const double expect = steady * std::exp( -( frames + 1 ) / fps / tau );
			//Float: each frame's decay factor is rounded once (2^-24), the
			//sum of products a few ULPs over 150 frames.
			Check( within( std::fabs( after - expect ), 1.0e-4 * expect ) && steady > 0.5,
			       fmt( "%dx%d at %3.0f fps: the Centre's ink at density %.4f, 1 s after the reset %.5f, expect %.5f (exp(-%d/%g)), off %.1e (bound 1e-4 "
			            "relative); %zu pixels",
			            W, H, fps, steady, after, expect, frames + 1, fps, std::fabs( after - expect ) / expect, only.size() ) );
		}
	return 0;
}

//===========================================================================
// --gust: a gust multiplies the RMS by 1 + 2 g, g = exp( -t / Gust Decay );
// Gust Sync starts one on the host's bars.
//===========================================================================
int runGust( const Perturb& perturb )
{
	std::printf( "\n=== gust: the field's RMS through a gust (Decay 1 s), and its GPU velocity against the double field; synced onsets on the bars\n" );
	for( double fps : { 60.0, 144.0 } )
	{
		Rig rig( false );
		rig.Init( 320, 180 );
		rig.plugin.SetTestFlagsForTest( perturb.flags );
		rig.Quiet();
		rig.fps = fps;
		rig.plugin.SetGridForTest( 16, 16 );
		rig.Flow( 0.05, 0.5, 0.5, false );
		rig.Set( PT_GUST_DECAY, ParamFromGustDecay( 1.0 ) );
		const double tau = GustDecayFromParam( ParamFromGustDecay( 1.0 ) );
		rig.Render( static_cast< int >( fps ) );
		rig.Set( PT_GUST, 1.0f );
		rig.Render( 1 );
		rig.Set( PT_GUST, 0.0f );
		const double start = rig.plugin.LastFrame().gustStart;
		bool ok            = rig.plugin.LastFrame().gusts == 1;
		std::string line   = fmt( "%3.0f fps:", fps );
		int done           = 1;
		for( double t : { 0.25, 1.0, 2.5 } )
		{
			const int target = static_cast< int >( std::llround( t * fps ) );
			rig.Render( target - done );
			done                      = target;
			const FrameState& s       = rig.plugin.LastFrame();
			//The harness's own clock: frames since the gust's frame, against
			//which the plugin's model time may lag by the step owed (< h).
			const double wall   = target / fps;
			const double g      = std::exp( -wall / tau );
			const double expect = 0.05 * ( 1.0 + model::kGustSpeed * g );
			const double rms    = rig.plugin.FieldForTest().rms;
			const double bound  = 0.05 * model::kGustSpeed * g * ( 2.0 * model::kStep / tau ) + 1.0e-12;
			ok                  = ok && within( std::fabs( rms - expect ), bound );
			//The GPU field at this gust is the double field's.
			const model::FieldSetup f = referenceField( rig );
			const std::vector< float > pts = probeGrid( 32, 18, 0.02 );
			const std::vector< float > v   = rig.plugin.ProbeForTest( pts, 0.0 );
			double z[ model::kMaxOctaves ], worst = 0.0;
			model::OctaveTimes( f, s.fieldTime, z );
			for( size_t i = 0; i < pts.size() / 2; ++i )
			{
				double vx, vy;
				velocityFh( f, pts[ 2 * i ], pts[ 2 * i + 1 ], z, vx, vy );
				worst = std::max( { worst, std::fabs( v[ 4 * i ] - vx ), std::fabs( v[ 4 * i + 1 ] - vy ) } );
			}
			ok = ok && within( worst, 1.0e-4 * f.rms );
			line += fmt( " %.2f s: RMS %.5f (expect %.5f, bound %.1e), GPU off %.1e fh/s;", t, rms, expect, bound, worst );
			(void)start;
		}
		Check( ok, line + " (GPU bound 1e-4 RMS)" );
	}
	//Sync: 1 Bar at 120 BPM is a bar every 2 s; 8 s of frames from frame 0
	//cross bars at 2, 4 and 6 s exactly on frames 2 fps, 4 fps, 6 fps.
	for( double fps : { 60.0, 144.0 } )
	{
		Rig rig( false );
		rig.Init( 320, 180 );
		rig.plugin.SetTestFlagsForTest( perturb.flags );
		rig.Quiet();
		rig.fps  = fps;
		rig.beat = true;
		rig.plugin.SetGridForTest( 16, 16 );
		rig.Set( PT_GUST_SYNC, static_cast< float >( Sync::Bar1 ) );
		std::vector< int > onsets;
		int last = 0;
		for( int frame = 0; frame < static_cast< int >( 8.0 * fps ); ++frame )
		{
			rig.Render( 1 );
			if( rig.plugin.LastFrame().gusts != last )
			{
				onsets.push_back( frame );
				last = rig.plugin.LastFrame().gusts;
			}
		}
		std::vector< int > expect;
		for( int bar = 1 + perturb.extraBars; bar <= 3 + perturb.extraBars; ++bar )
			expect.push_back( static_cast< int >( std::llround( 2.0 * bar * fps ) ) );
		std::string got;
		for( int o : onsets )
			got += fmt( " %d", o );
		Check( onsets == expect, fmt( "Gust Sync 1 Bar at 120 BPM, %3.0f fps: gusts on frames%s (expect %d, %d, %d)", fps, got.c_str(), expect[ 0 ],
		                              expect[ 1 ], expect[ 2 ] ) );
	}
	return 0;
}

//===========================================================================
// --state: the host's GL state comes back as it went in.
//===========================================================================
int runState( const Perturb& )
{
	std::printf( "\n=== state: the host's GL state comes back as it went in\n" );
	for( bool over : { false, true } )
	{
		Rig rig( over );
		rig.Init( 320, 180 );
		rig.Set( PT_TRAIL, ParamFromTrail( 1.0 ) );
		rig.Set( PT_GLOW, 0.5f );
		rig.Set( PT_COUNT, 0.0f );
		GLuint vao = 0, dummy = 0;
		glGenVertexArrays( 1, &vao );
		glBindVertexArray( vao );
		glGenTextures( 1, &dummy );
		bool same = true;
		for( int i = 0; i < 3; ++i )
		{
			glActiveTexture( GL_TEXTURE0 + 5 );
			glBindTexture( GL_TEXTURE_2D, dummy );
			glActiveTexture( GL_TEXTURE0 );
			glBindTexture( GL_TEXTURE_2D, 0 );
			glClearColor( 0.1f, 0.2f, 0.3f, 0.4f );
			glBlendColor( 0.5f, 0.25f, 0.125f, 1.0f );
			glEnable( GL_BLEND );
			glBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
			rig.plugin.SetTime( rig.frame / 60.0 );
			++rig.frame;
			glBindFramebuffer( GL_FRAMEBUFFER, rig.outputFBO );
			glViewport( 0, 0, 320, 180 );
			rig.plugin.ProcessOpenGL( &rig.process );
			GLint viewport[ 4 ], program, active, fbo, va, units[ 5 ], src, dst, unit5;
			GLfloat clear[ 4 ], blendColour[ 4 ];
			glGetIntegerv( GL_VIEWPORT, viewport );
			glGetIntegerv( GL_CURRENT_PROGRAM, &program );
			glGetIntegerv( GL_ACTIVE_TEXTURE, &active );
			glGetIntegerv( GL_FRAMEBUFFER_BINDING, &fbo );
			glGetIntegerv( GL_VERTEX_ARRAY_BINDING, &va );
			glGetFloatv( GL_COLOR_CLEAR_VALUE, clear );
			glGetFloatv( GL_BLEND_COLOR, blendColour );
			glGetIntegerv( GL_BLEND_SRC_RGB, &src );
			glGetIntegerv( GL_BLEND_DST_RGB, &dst );
			bool empty = true;
			for( int u = 0; u < 5; ++u )
			{
				glActiveTexture( GL_TEXTURE0 + u );
				glGetIntegerv( GL_TEXTURE_BINDING_2D, &units[ u ] );
				empty = empty && units[ u ] == 0;
			}
			glActiveTexture( GL_TEXTURE5 );
			glGetIntegerv( GL_TEXTURE_BINDING_2D, &unit5 );
			glActiveTexture( GL_TEXTURE0 );
			same = same && viewport[ 2 ] == 320 && viewport[ 3 ] == 180 && program == 0 && active == GL_TEXTURE0
			       && fbo == static_cast< GLint >( rig.outputFBO ) && va == static_cast< GLint >( vao ) && clear[ 2 ] == 0.3f
			       && blendColour[ 1 ] == 0.25f && glIsEnabled( GL_BLEND ) && !glIsEnabled( GL_PROGRAM_POINT_SIZE ) && src == GL_SRC_ALPHA
			       && dst == GL_ONE_MINUS_SRC_ALPHA && empty && unit5 == static_cast< GLint >( dummy ) && glGetError() == GL_NO_ERROR;
		}
		Check( same, fmt( "%s, 3 frames with Trail and Glow: viewport, program, framebuffer, vertex array, clear and blend colours, blend, point "
		                  "size, units 0-4 empty, unit 5 untouched, no GL error",
		                  over ? "Over" : "source" ) );
		glBindVertexArray( 0 );
		glDeleteVertexArrays( 1, &vao );
		glDeleteTextures( 1, &dummy );
	}
	return 0;
}
