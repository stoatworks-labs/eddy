//===========================================================================
// The Over.
//===========================================================================
int runMix0( const Perturb& perturb )
{
	std::printf( "\n=== mix0: the Over at Mix 0 is the clip, bit for bit (alpha too), in every Composite and Background, the ink running\n" );
	for( const auto& size : kRasters )
		for( int composite = 0; composite < static_cast< int >( Composite::Count ); ++composite )
			for( int ground = 0; ground < static_cast< int >( Background::Count ); ++ground )
			{
				const Floats picture = portrait( size.first, size.second );
				Rig rig( true );
				rig.Init( size.first, size.second, &picture );
				rig.Set( PT_COUNT, 0.0f );
				rig.Set( PT_MIX, 0.0f );
				rig.Set( PT_TRAIL, ParamFromTrail( 0.5 ) );
				rig.Set( PT_GRAIN, 0.5f );
				rig.Set( PT_GLOW, 0.5f );
				rig.Set( PT_COMPOSITE, static_cast< float >( composite ) );
				rig.Set( PT_BACKGROUND, static_cast< float >( ground ) );
				rig.Render( 5 );
				const Floats out = rig.Output();
				double worst     = 0.0;
				for( size_t i = 0; i < out.size(); ++i )
				{
					const double d = std::fabs( out[ i ] - ( picture[ i ] + perturb.mixSlack ) );
					worst          = std::max( worst, std::isfinite( d ) ? d : 1.0e30 );
				}
				Check( worst == 0.0, fmt( "%dx%d %-8s on %-8s: worst %.2e from the clip, every channel (bound 0)", size.first, size.second,
				                          CompositeName( composite ), BackgroundName( ground ), worst ) );
			}
	return 0;
}

/// The clip's psi on the CPU, from the grid the plugin read back: the same
/// bilinear interpolant as the shader's clipPsi, in double. ( psi, d/dx,
/// d/dy ), frame heights.
struct ClipGrid
{
	std::vector< float > data;//( M, psi ) a node
	int w = 0, h = 0;
	double aspect = 1.0;
	template< typename T >
	void at( T u, T v, T out[ 3 ] ) const
	{
		const T gx = u * T( w ) - T( 0.5 ), gy = v * T( h ) - T( 0.5 );
		const T cx = std::floor( gx ), cy = std::floor( gy );
		const T fx = gx - cx, fy = gy - cy;
		auto node  = [ & ]( int i, int j ) {
            i = std::clamp( i, 0, w - 1 );
            j = std::clamp( j, 0, h - 1 );
            return T( data[ 2 * ( static_cast< size_t >( j ) * w + i ) + 1 ] );
		};
		const int i0 = static_cast< int >( cx ), j0 = static_cast< int >( cy );
		const T p00 = node( i0, j0 ), p10 = node( i0 + 1, j0 ), p01 = node( i0, j0 + 1 ), p11 = node( i0 + 1, j0 + 1 );
		const T a = p00 + ( p10 - p00 ) * fx, b = p01 + ( p11 - p01 ) * fx;
		const T gxv = ( p10 - p00 ) + ( ( p11 - p01 ) - ( p10 - p00 ) ) * fy;
		out[ 0 ]    = a + ( b - a ) * fy;
		out[ 1 ]    = gxv * T( w ) / T( aspect );
		out[ 2 ]    = ( b - a ) * T( h );
	}
};

/// RK4 of the clip's steady flow alone (Speed 0), on the CPU.
template< typename T >
void clipRk4( const model::FieldSetup& f, const ClipGrid& g, T& u, T& v, int steps )
{
	const T z[ model::kMaxOctaves ] = {};
	auto rate = [ & ]( T pu, T pv, T& du, T& dv ) {
		T c[ 3 ];
		g.at< T >( pu, pv, c );
		const model::NoiseSample< T > p = model::TotalPsi< T >( f, pu, pv, z, c );
		model::UvRate< T >( f, p, du, dv );
	};
	const T h = T( model::kStep ), hh = T( 0.5 ) * h;
	for( int s = 0; s < steps; ++s )
	{
		T a1, b1, a2, b2, a3, b3, a4, b4;
		rate( u, v, a1, b1 );
		rate( u + hh * a1, v + hh * b1, a2, b2 );
		rate( u + hh * a2, v + hh * b2, a3, b3 );
		rate( u + h * a3, v + h * b3, a4, b4 );
		u += h / T( 6 ) * ( a1 + T( 2 ) * a2 + T( 2 ) * a3 + a4 );
		v += h / T( 6 ) * ( b1 + T( 2 ) * b2 + T( 2 ) * b3 + b4 );
	}
}

int runContour( const Perturb& perturb )
{
	std::printf( "\n=== contour: Speed 0, a still clip: every tracer stays on its contour of psi = W Flow L for 5 s\n" );
	for( const auto& size : kRasters )
	{
		const int W = size.first, H = size.second;
		Rig rig( true );
		rig.Init( W, H );
		rig.plugin.SetTestFlagsForTest( perturb.flags );
		rig.Quiet();
		rig.Flow( 0.0, 0.5, 0.5, true );
		rig.Set( PT_CLIP_FLOW, 1.0f );
		rig.Set( PT_CLIP_SCALE, ParamFromClipScale( 0.03 ) );
		rig.SeedWith( model::Seed::Wash );
		rig.Render( 3 );
		ClipGrid g;
		g.data   = rig.plugin.ReadClipPsiForTest( g.w, g.h );
		g.aspect = static_cast< double >( W ) / H;
		model::FieldSetup f = referenceField( rig );
		auto psi = [ & ]( double u, double v ) {
			double c[ 3 ];
			g.at< double >( u, v, c );
			const double z[ model::kMaxOctaves ] = {};
			return model::TotalPsi< double >( f, u, v, z, c ).value;
		};
		const Floats a = rig.State();
		const int steps = 600;
		rig.Advance( steps );
		const Floats b = rig.State();
		//The reference drift: 2048 of the tracers in double (RK4's
		//truncation, through the bilinear's kinks) and in float (rounding).
		double driftD = 0.0, driftF = 0.0, psiMax = 0.0;
		for( size_t i = 0; i < 2048; ++i )
		{
			const size_t o = i * 31 * 4;
			double ud = a[ o ], vd = a[ o + 1 ];
			float uf = a[ o ], vf = a[ o + 1 ];
			const double p0 = psi( a[ o ], a[ o + 1 ] );
			clipRk4< double >( f, g, ud, vd, steps );
			clipRk4< float >( f, g, uf, vf, steps );
			driftD = std::max( driftD, std::fabs( psi( ud, vd ) - p0 ) );
			driftF = std::max( driftF, std::fabs( psi( uf, vf ) - p0 ) );
			psiMax = std::max( psiMax, std::fabs( p0 ) );
		}
		const double bound = 16.0 * driftF + 4.0 * driftD + 1.0e-12;
		int violators = 0;
		double worst  = 0.0, moved = 0.0;
		for( size_t i = 0; i + 3 < a.size(); i += 4 )
		{
			const double d = std::fabs( psi( b[ i ], b[ i + 1 ] ) - psi( a[ i ], a[ i + 1 ] ) );
			worst          = std::max( worst, std::isfinite( d ) ? d : 1.0e30 );
			violators += within( d, bound ) ? 0 : 1;
			moved = std::max( moved, std::hypot( ( b[ i ] - a[ i ] ) * g.aspect, b[ i + 1 ] - a[ i + 1 ] ) );
		}
		Check( violators == 0 && moved > 0.02,
		       fmt( "%dx%d: %zu tracers over 5 s, psi up to %.2e: worst drift %.2e (bound %.2e = 16 x float's %.1e + 4 x double RK4's %.1e), %d violators; "
		            "the furthest moved %.3f fh",
		            W, H, a.size() / 4, psiMax, worst, bound, driftF, driftD, violators, moved ) );
	}
	return 0;
}

/// Four flat quadrants whose colours are sums of few binary digits: a sum of
/// n of them, and that sum over n, are exact in float.
Floats quadrants( int width, int height )
{
	const float colours[ 4 ][ 3 ] = { { 1.0f, 0.25f, 0.0f }, { 0.0f, 0.5f, 1.0f }, { 0.75f, 0.75f, 0.25f }, { 0.25f, 0.0f, 0.5f } };
	Floats out( static_cast< size_t >( width ) * height * 4 );
	for( int y = 0; y < height; ++y )
		for( int x = 0; x < width; ++x )
		{
			const int q    = ( x >= width / 2 ? 1 : 0 ) + ( y >= height / 2 ? 2 : 0 );
			const size_t o = ( static_cast< size_t >( y ) * width + x ) * 4;
			for( int c = 0; c < 3; ++c )
				out[ o + c ] = colours[ q ][ c ];
			out[ o + 3 ] = 1.0f;
		}
	return out;
}

int runPaint( const Perturb& perturb )
{
	std::printf( "\n=== paint: every tracer is drawn in the clip's colour at the pixel it lands on (Colour By Clip, exact points)\n" );
	for( const auto& size : kRasters )
	{
		const int W = size.first, H = size.second;
		const Floats card = quadrants( W, H );
		Rig rig( true );
		rig.Init( W, H, &card );
		rig.plugin.SetTestFlagsForTest( perturb.flags );
		rig.Quiet();
		rig.Flow( 0.1, 0.4, 0.5, false );
		rig.Set( PT_COLOUR_BY, static_cast< float >( ColourBy::Clip ) );
		rig.Set( PT_COUNT, SoftwareRenderer() ? 0.0f : 2.0f );//256k (64k in software)
		rig.SeedWith( model::Seed::Wash );
		rig.plugin.SetExactPointsForTest( true );
		rig.Render( SoftwareRenderer() ? 6 : 30 );
		rig.plugin.SetTestViewForTest( 3 );
		rig.Render( 1 );
		const Floats out = rig.Output();
		int lit = 0, mismatches = 0;
		double worst = 0.0;
		int perQuadrant[ 4 ] = {};
		for( int y = 0; y < H; ++y )
			for( int x = 0; x < W; ++x )
			{
				const size_t o = ( static_cast< size_t >( y ) * W + x ) * 4;
				if( out[ o + 3 ] == 0.0f )
					continue;
				++lit;
				++perQuadrant[ ( x >= W / 2 ? 1 : 0 ) + ( y >= H / 2 ? 2 : 0 ) ];
				bool off = false;
				for( int c = 0; c < 3; ++c )
				{
					const double d = std::fabs( static_cast< double >( out[ o + c ] ) - card[ o + c ] );
					worst          = std::max( worst, std::isfinite( d ) ? d : 1.0e9 );
					//rgb / a, a sum of n equal colours over n: a GPU's divide
					//is a reciprocal and a multiply, good to a few ULPs.
					off = off || !( d <= 4.0 * 2.0 * kU * std::max( 1.0, static_cast< double >( card[ o + c ] ) ) );
				}
				mismatches += off ? 1 : 0;
			}
		Check( mismatches == 0 && lit > W * H / 4 && *std::min_element( perQuadrant, perQuadrant + 4 ) > 50,
		       fmt( "%dx%d: %d lit pixels (%d / %d / %d / %d by quadrant), %d not the clip's colour (bound 0; worst channel off by %.1e)", W, H, lit,
		            perQuadrant[ 0 ], perQuadrant[ 1 ], perQuadrant[ 2 ], perQuadrant[ 3 ], mismatches, worst ) );
	}
	return 0;
}

/// A grey square of luma L, side `side` px, its left edge at x0 px, drawn
/// with exact area coverage on black.
Floats squareClip( int W, int H, double x0, double side, double L )
{
	Floats out( static_cast< size_t >( W ) * H * 4, 0.0f );
	const double y0 = 0.5 * ( H - side );
	for( int y = 0; y < H; ++y )
	{
		const double cy = std::max( 0.0, std::min( y + 1.0, y0 + side ) - std::max( static_cast< double >( y ), y0 ) );
		for( int x = 0; x < W; ++x )
		{
			const double cx = std::max( 0.0, std::min( x + 1.0, x0 + side ) - std::max( static_cast< double >( x ), x0 ) );
			const size_t o  = ( static_cast< size_t >( y ) * W + x ) * 4;
			out[ o ] = out[ o + 1 ] = out[ o + 2 ] = static_cast< float >( L * cx * cy );
			out[ o + 3 ]                           = 1.0f;
		}
	}
	return out;
}

int runMotion( const Perturb& perturb )
{
	std::printf( "\n=== motion: a square of luma 0.8 moving at W/8 px a second: mean |M| = 2 h v L / (W H) at any fps; still, M is 0 exactly; the lag "
	             "is exp( -t / tau )\n" );
	for( const auto& size : kRasters )
		for( double fps : { 60.0, 118.0, 144.0 } )
		{
			//In software: CI's raster at the two ends of the fps range.
			if( SoftwareRenderer() && ( size.second != 180 || fps == 118.0 ) )
				continue;
			const int W = size.first, H = size.second;
			const double side = H / 3.0, L = 0.8, speed = W / 8.0;
			Rig rig( true );
			Floats first = squareClip( W, H, W * 0.2, side, L );
			rig.Init( W, H, &first );
			rig.plugin.SetTestFlagsForTest( perturb.flags );
			rig.Quiet();
			rig.fps = fps;
			rig.Set( PT_SPEED, 0.0f );
			rig.Set( PT_CLIP_SCALE, 0.0f );
			rig.Set( PT_MOTION_LAG, 0.0f );
			rig.Set( PT_MOTION_PUSH, 0.5f );
			//Still first: M is exactly 0 and psi exactly Flow L.
			rig.Render( 5 );
			int gw = 0, gh = 0;
			std::vector< float > grid = rig.plugin.ReadClipPsiForTest( gw, gh );
			double stillWorst         = 0.0;
			for( size_t i = 0; i < grid.size(); i += 2 )
				stillWorst = std::max( stillWorst, std::fabs( static_cast< double >( grid[ i ] ) ) );
			//Still, with Clip Scale turned and turned back: re-blurring the
			//clip is not the clip moving, so M stays exactly 0.
			double rescaleWorst = 0.0;
			for( float scale : { 0.5f, 0.0f } )
			{
				rig.Set( PT_CLIP_SCALE, scale );
				for( int f = 0; f < 2; ++f )//read every frame: with lag 0 a spike lasts one
				{
					rig.Render( 1 );
					grid = rig.plugin.ReadClipPsiForTest( gw, gh );
					for( size_t i = 0; i < grid.size(); i += 2 )
						rescaleWorst = std::max( rescaleWorst, std::fabs( static_cast< double >( grid[ i ] ) ) );
				}
			}
			//Moving.
			rig.clip = [ & ]( double seconds ) { return squareClip( W, H, W * 0.2 + speed * ( seconds - 8.0 / fps ), side, L ); };
			rig.Render( static_cast< int >( fps * 0.5 ) );
			grid = rig.plugin.ReadClipPsiForTest( gw, gh );
			double sum = 0.0;
			for( size_t i = 0; i < grid.size(); i += 2 )
				sum += std::fabs( static_cast< double >( grid[ i ] ) );
			const double mean   = sum / ( grid.size() / 2 );
			const double expect = 2.0 * side * speed * L / ( static_cast< double >( W ) * H );
			//Stopped: the lag, 0.3 s, over 0.5 s.
			rig.Set( PT_MOTION_LAG, ParamFromMotionLag( 0.3 ) );
			const double lag  = MotionLagFromParam( ParamFromMotionLag( 0.3 ) );
			const double stop = ( rig.frame - 1 ) / fps;
			rig.clip          = [ & ]( double ) { return squareClip( W, H, W * 0.2 + speed * ( stop - 8.0 / fps ), side, L ); };
			rig.Render( 1 );//the last motion, still at full weight with lag 0 -- now the stopped frame
			grid = rig.plugin.ReadClipPsiForTest( gw, gh );
			double m0 = 0.0;
			for( size_t i = 0; i < grid.size(); i += 2 )
				m0 += std::fabs( static_cast< double >( grid[ i ] ) );
			const int n = static_cast< int >( fps * 0.5 );
			rig.Render( n );
			grid = rig.plugin.ReadClipPsiForTest( gw, gh );
			double m1 = 0.0;
			for( size_t i = 0; i < grid.size(); i += 2 )
				m1 += std::fabs( static_cast< double >( grid[ i ] ) );
			const double decay = m0 > 0.0 ? m1 / m0 : 0.0, want = std::exp( -n / fps / lag );
			Check( stillWorst == 0.0 && rescaleWorst == 0.0 && within( std::fabs( mean - expect ), 0.02 * expect ) && within( std::fabs( decay - want ), 1.0e-4 * want + 1.0e-7 ),
			       fmt( "%dx%d %3.0f fps: still M %.1e, with Clip Scale turned %.1e (bound 0); moving mean |M| %.5f luma/s, analytic %.5f (off %.2f%%, bound 2%%); after it stops, "
			            "%.0f%% left at 0.5 s (exp(-0.5/0.3) = %.2f%%, bound 1e-4 relative)",
			            W, H, fps, stillWorst, rescaleWorst, mean, expect, 100.0 * std::fabs( mean - expect ) / expect, 100.0 * decay, 100.0 * want ) );
		}
	return 0;
}

//===========================================================================
// --div for the Over: the clip's flux through every cell edge is psi's
// difference along it (the curl of a continuous psi), and the field is
// divergence-free across the bilinear's kinks.
//===========================================================================
int runFlux( const Perturb& perturb )
{
	std::printf( "\n=== flux (the Over): through 400 segments crossing the clip grid's cell edges, the integral of v.n is psi's change along it\n" );
	for( const auto& size : kRasters )
	{
		const int W = size.first, H = size.second;
		Rig rig( true );
		rig.Init( W, H );
		rig.plugin.SetTestFlagsForTest( perturb.flags );
		rig.Quiet();
		rig.Flow( 0.0, 0.5, 0.5, true );
		rig.Set( PT_CLIP_FLOW, 1.0f );
		rig.Set( PT_CLIP_SCALE, ParamFromClipScale( 0.012 ) );
		rig.Render( 3 );
		int gw = 0, gh = 0;
		const std::vector< float > grid = rig.plugin.ReadClipPsiForTest( gw, gh );
		double psiMax = 0.0;
		for( size_t i = 1; i < grid.size(); i += 2 )
			psiMax = std::max( psiMax, std::fabs( static_cast< double >( grid[ i ] ) ) );
		const double aspect = static_cast< double >( W ) / H;
		std::mt19937_64 rng( 21 );
		//Inside the walls' ramp, where W = 1: the integrand is then the
		//bilinear's derivative, piecewise linear with breaks on the grid's
		//node lines, and 4-point Gauss-Legendre on every piece is exact.
		std::uniform_real_distribution< double > unit( 0.2, 0.8 );
		const double gx[ 4 ] = { -0.8611363115940526, -0.3399810435848563, 0.3399810435848563, 0.8611363115940526 };
		const double gwt[ 4 ] = { 0.3478548451374538, 0.6521451548625461, 0.6521451548625461, 0.3478548451374538 };
		std::vector< float > pts;
		struct Piece
		{
			size_t first;
			double length;
		};
		std::vector< std::vector< Piece > > pieces;
		std::vector< std::array< size_t, 2 > > ends;
		for( int s = 0; s < 400; ++s )
		{
			const double u = unit( rng ), v = unit( rng ), len = 0.05;
			const bool horizontal = s % 2 == 0;
			//The node lines the segment crosses, in its own coordinate.
			const double a = horizontal ? u : v, b = horizontal ? u + len / aspect : v + len;
			const int cells = horizontal ? gw : gh;
			std::vector< double > cuts = { a };
			for( int i = static_cast< int >( std::ceil( a * cells - 0.5 ) ); ( i + 0.5 ) / cells < b; ++i )
				if( ( i + 0.5 ) / cells > a )
					cuts.push_back( ( i + 0.5 ) / cells );
			cuts.push_back( b );
			std::vector< Piece > list;
			for( size_t c = 0; c + 1 < cuts.size(); ++c )
			{
				const double mid = 0.5 * ( cuts[ c ] + cuts[ c + 1 ] ), half = 0.5 * ( cuts[ c + 1 ] - cuts[ c ] );
				list.push_back( { pts.size() / 2, half * 2.0 * ( horizontal ? aspect : 1.0 ) } );
				for( int k = 0; k < 4; ++k )
				{
					const double t = mid + half * gx[ k ];
					pts.push_back( static_cast< float >( horizontal ? t : u ) );
					pts.push_back( static_cast< float >( horizontal ? v : t ) );
				}
			}
			pieces.push_back( list );
			ends.push_back( { pts.size() / 2, pts.size() / 2 + 1 } );
			pts.push_back( static_cast< float >( horizontal ? a : u ) );
			pts.push_back( static_cast< float >( horizontal ? v : a ) );
			pts.push_back( static_cast< float >( horizontal ? b : u ) );
			pts.push_back( static_cast< float >( horizontal ? v : b ) );
		}
		const std::vector< float > got = rig.plugin.ProbeForTest( pts, 0.0 );
		//Float: a sample's velocity is a difference of two node psis over a
		//cell, rounded to a few ULPs of psi a cell; over a 0.05 fh segment
		//and with the two end psis, 64 ULPs of the largest psi each.
		const double cell  = std::max( gw / aspect, static_cast< double >( gh ) );
		const double bound = 64.0 * kU * psiMax * ( 2.0 + 0.05 * cell );
		double worst = 0.0, scale = 0.0;
		int bad = 0, kinks = 0;
		for( size_t s = 0; s < pieces.size(); ++s )
		{
			const bool horizontal = s % 2 == 0;
			double flux           = 0.0;
			for( const Piece& p : pieces[ s ] )
				for( int k = 0; k < 4; ++k )
				{
					const float* q  = &got[ 4 * ( p.first + k ) ];
					//Direction +x: the clockwise normal is -y; direction +y: +x.
					const double vn = horizontal ? -static_cast< double >( q[ 1 ] ) : static_cast< double >( q[ 0 ] );
					flux += 0.5 * p.length * gwt[ k ] * vn;
				}
			kinks += static_cast< int >( pieces[ s ].size() ) - 1;
			const double dpsi = static_cast< double >( got[ 4 * ends[ s ][ 1 ] + 2 ] ) - got[ 4 * ends[ s ][ 0 ] + 2 ];
			const double err  = std::fabs( flux - dpsi );
			bad += within( err, bound ) ? 0 : 1;
			worst = std::max( worst, std::isfinite( err ) ? err : 1.0e30 );
			scale = std::max( scale, std::fabs( dpsi ) );
		}
		Check( bad == 0 && scale > 0.0 && kinks > 400,
		       fmt( "%dx%d: %d cell edges crossed; worst |flux - dpsi| %.2e fh^2/s (bound %.2e), psi changing by up to %.2e along a segment; %d outside", W, H,
		            kinks, worst, bound, scale, bad ) );
	}
	return 0;
}
