//---------------------------------------------------------------------------
// A rig: the real plugin, a float input (the Over's), a float output, at one
// size, on a synthetic clock in seconds at `fps`.
//---------------------------------------------------------------------------
struct Rig
{
	EddyPlugin plugin;
	int width = 0, height = 0;
	GLuint inputTexture = 0, outputTexture = 0, outputFBO = 0;
	int frame     = 0;
	double fps    = 60.0;
	bool beat     = false;///< feed a 120 BPM transport
	double bpm    = 0.0;  ///< feed a transport at this tempo (0: --beat's 120, if set)
	bool moving   = false;///< the Over's portrait sways from side to side
	/// The Over's clip as a function of the frame's time (seconds), when set.
	std::function< Floats( double ) > clip;

	ProcessOpenGLStruct process    = {};
	FFGLTextureStruct inputStruct  = {};
	FFGLTextureStruct* inputs[ 1 ] = { nullptr };

	explicit Rig( bool over ) :
		plugin( over )
	{
	}
	~Rig()
	{
		plugin.DeInitGL();
		release();
		if( inputTexture )
			glDeleteTextures( 1, &inputTexture );
	}

	void release()
	{
		if( outputFBO )
			glDeleteFramebuffers( 1, &outputFBO );
		if( outputTexture )
			glDeleteTextures( 1, &outputTexture );
		outputFBO = outputTexture = 0;
	}

	bool allocate( int w, int h )
	{
		release();
		width         = w;
		height        = h;
		outputTexture = makeTexture( width, height, nullptr );
		glGenFramebuffers( 1, &outputFBO );
		glBindFramebuffer( GL_FRAMEBUFFER, outputFBO );
		glFramebufferTexture2D( GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, outputTexture, 0 );
		return glCheckFramebufferStatus( GL_FRAMEBUFFER ) == GL_FRAMEBUFFER_COMPLETE;
	}

	bool Init( int w, int h, const Floats* picture = nullptr )
	{
		FFGLViewportStruct viewport = {};
		viewport.width              = static_cast< FFUInt32 >( w );
		viewport.height             = static_cast< FFUInt32 >( h );
		if( plugin.InitGL( &viewport ) != FF_SUCCESS )
		{
			std::fprintf( stderr, "InitGL failed -- see the diagnostics log for which shader\n" );
			return false;
		}
		plugin.SetClockScaleForTest( 1.0 );
		if( !allocate( w, h ) )
			return false;
		if( plugin.IsEffect() )
			SetInput( picture ? *picture : portrait( w, h ), w, h );
		process.HostFBO = outputFBO;
		return true;
	}

	void SetInput( const Floats& picture, int w, int h )
	{
		if( inputTexture )
			glDeleteTextures( 1, &inputTexture );
		inputTexture      = makeTexture( w, h, picture.data() );
		inputStruct.Width = inputStruct.HardwareWidth = static_cast< FFUInt32 >( w );
		inputStruct.Height = inputStruct.HardwareHeight = static_cast< FFUInt32 >( h );
		inputStruct.Handle                              = inputTexture;
		inputs[ 0 ]                                     = &inputStruct;
		process.numInputTextures                        = 1;
		process.inputTextures                           = inputs;
	}

	/// A new picture into the Over's input texture, same size (--pipe).
	void Upload( const Floats& picture )
	{
		glBindTexture( GL_TEXTURE_2D, inputTexture );
		glTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_FLOAT, picture.data() );
		glBindTexture( GL_TEXTURE_2D, 0 );
	}

	void Set( unsigned int id, float value )
	{
		plugin.SetById( id, value );
	}

	/// What most checks start from: a frozen field (Evolve 0), no gusts,
	/// Black, no trail, glow or grain, Point Size 1, Colour By Origin, the
	/// Over's clip out of the flow and Mix 1. 64k tracers. Speed is left alone:
	/// every check says what it wants.
	void Quiet()
	{
		Set( PT_EVOLVE, 0.0f );
		Set( PT_GUST_SYNC, static_cast< float >( Sync::Off ) );
		Set( PT_COUNT, 0.0f );
		Set( PT_TRAIL, 0.0f );
		Set( PT_GLOW, 0.0f );
		Set( PT_GRAIN, 0.0f );
		Set( PT_HUE, 0.0f );
		Set( PT_POINT_SIZE, ParamFromPointSize( 1080.0 / height ) );//1 px here
		Set( PT_BACKGROUND, static_cast< float >( Background::Black ) );
		Set( PT_COLOUR_BY, static_cast< float >( ColourBy::Origin ) );
		Set( PT_CLIP_FLOW, 0.0f );
		Set( PT_MOTION_PUSH, 0.0f );
		Set( PT_MIX, 1.0f );
	}
	/// The flow by its model values.
	void Flow( double speed, double scale, double turbulence, bool walls )
	{
		Set( PT_SPEED, ParamFromSpeed( speed ) );
		Set( PT_SCALE, ParamFromScale( scale ) );
		Set( PT_TURBULENCE, static_cast< float >( turbulence ) );
		Set( PT_BOUNDARY, static_cast< float >( walls ? Boundary::Walls : Boundary::Wrap ) );
	}
	void SeedWith( model::Seed seed )
	{
		Set( PT_SEED, static_cast< float >( seed ) );
	}
	/// Reset: the event, pressed for one frame and released.
	bool Reset()
	{
		Set( PT_RESET, 1.0f );
		const bool ok = Render( 1 );
		Set( PT_RESET, 0.0f );
		return ok;
	}

	bool Render( int frames = 1 )
	{
		for( int i = 0; i < frames; ++i )
		{
			const double seconds = static_cast< double >( frame ) / fps;
			plugin.SetTime( seconds );
			if( beat || bpm > 0.0 )
			{
				//The bar phase from integers, so a bar that lands on a frame
				//lands on it exactly (phase 0, not 0.99999).
				const double tempo = bpm > 0.0 ? bpm : 120.0;
				const long long num = static_cast< long long >( frame ) * static_cast< long long >( std::llround( tempo * 1000.0 ) );
				const long long den = static_cast< long long >( std::llround( fps * 240.0 * 1000.0 ) );
				const double phase  = static_cast< double >( num % den ) / static_cast< double >( den );
				plugin.SetBeatInfo( static_cast< float >( tempo ), static_cast< float >( phase ) );
			}
			if( clip && plugin.IsEffect() )
				Upload( clip( seconds ) );
			else if( moving && plugin.IsEffect() )
				SetInput( portrait( width, height, 0.08 * std::sin( 2.0 * kPi * seconds ) ), width, height );
			++frame;
			glBindFramebuffer( GL_FRAMEBUFFER, outputFBO );
			glViewport( 0, 0, width, height );
			glClearColor( 0.0f, 0.0f, 0.0f, 0.0f );
			glClear( GL_COLOR_BUFFER_BIT );
			if( plugin.ProcessOpenGL( &process ) != FF_SUCCESS )
			{
				std::fprintf( stderr, "ProcessOpenGL failed\n" );
				return false;
			}
		}
		return true;
	}

	Floats Output() const
	{
		Floats pixels( static_cast< size_t >( width ) * height * 4 );
		glBindFramebuffer( GL_FRAMEBUFFER, outputFBO );
		glPixelStorei( GL_PACK_ALIGNMENT, 1 );
		glReadPixels( 0, 0, width, height, GL_RGBA, GL_FLOAT, pixels.data() );
		return pixels;
	}

	Floats State()
	{
		return plugin.ReadStateForTest();
	}
	bool Advance( int steps )
	{
		const bool ok = plugin.AdvanceForTest( steps );
		glFinish();
		return ok;
	}
	/// Model time outside any frame.
	bool Warm( double modelSeconds )
	{
		const int steps = static_cast< int >( std::llround( modelSeconds / model::kStep ) );
		for( int done = 0; done < steps; done += 1024 )
			if( !Advance( std::min( 1024, steps - done ) ) )
				return false;
		return true;
	}
};
