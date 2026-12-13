
//---------------------------------------------------------------------------
// A PNG writer. zlib ships with the OS.
//---------------------------------------------------------------------------
void putU32( Bytes& out, uint32_t value )
{
	for( int shift = 24; shift >= 0; shift -= 8 )
		out.push_back( static_cast< unsigned char >( value >> shift ) );
}

void putChunk( Bytes& out, const char* type, const Bytes& data )
{
	putU32( out, static_cast< uint32_t >( data.size() ) );
	const size_t start = out.size();
	out.insert( out.end(), type, type + 4 );
	out.insert( out.end(), data.begin(), data.end() );
	uLong crc = crc32( 0L, Z_NULL, 0 );
	crc       = crc32( crc, out.data() + start, static_cast< uInt >( 4 + data.size() ) );
	putU32( out, static_cast< uint32_t >( crc ) );
}

/// `rgba` is floats, row 0 at the BOTTOM (GL's order); the file is written
/// top row first, which is the only place anything here flips.
bool writePng( const std::string& path, int width, int height, const Floats& rgba )
{
	Bytes raw;
	raw.reserve( static_cast< size_t >( height ) * ( 1 + static_cast< size_t >( width ) * 4 ) );
	for( int y = height - 1; y >= 0; --y )
	{
		raw.push_back( 0 );
		for( int x = 0; x < width; ++x )
			for( int c = 0; c < 4; ++c )
			{
				const float v = rgba[ ( static_cast< size_t >( y ) * width + x ) * 4 + c ];
				raw.push_back( static_cast< unsigned char >( std::lround( std::clamp( v, 0.0f, 1.0f ) * 255.0f ) ) );
			}
	}
	uLongf compressedSize = compressBound( static_cast< uLong >( raw.size() ) );
	Bytes compressed( compressedSize );
	if( compress2( compressed.data(), &compressedSize, raw.data(), static_cast< uLong >( raw.size() ), 6 ) != Z_OK )
		return false;
	compressed.resize( compressedSize );

	Bytes png = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
	Bytes ihdr;
	putU32( ihdr, static_cast< uint32_t >( width ) );
	putU32( ihdr, static_cast< uint32_t >( height ) );
	ihdr.insert( ihdr.end(), { 8, 6, 0, 0, 0 } );
	putChunk( png, "IHDR", ihdr );
	putChunk( png, "IDAT", compressed );
	putChunk( png, "IEND", {} );

	FILE* file = fopen( path.c_str(), "wb" );
	if( file == nullptr )
		return false;
	const size_t written = fwrite( png.data(), 1, png.size(), file );
	fclose( file );
	return written == png.size();
}

//---------------------------------------------------------------------------
// Test pictures for the Over. Rows are y = 0 first, as GL stores them.
//---------------------------------------------------------------------------
double smoothstepd( double a, double b, double x )
{
	const double t = std::clamp( ( x - a ) / ( b - a ), 0.0, 1.0 );
	return t * t * ( 3.0 - 2.0 * t );
}

/// A portrait, synthetic: a lit head and shoulders against a graded wall, a
/// darker brow, eyes and mouth, a warm skin and a blue shirt. Smooth, like a
/// camera's picture after a little blur, with structure at three scales.
/// Alpha is 1 except a soft vignette in the corners, so Mix's alpha is seen.
Floats portrait( int width, int height, double shift = 0.0 )
{
	Floats out( static_cast< size_t >( width ) * height * 4 );
	const double aspect = static_cast< double >( width ) / height;
	for( int j = 0; j < height; ++j )
		for( int i = 0; i < width; ++i )
		{
			const double x = ( i + 0.5 ) / height - 0.5 * aspect - shift, y = ( j + 0.5 ) / height - 0.5;
			//The wall: a gradient, lighter top left.
			double r = 0.25 + 0.18 * ( 0.5 + y ) - 0.08 * x;
			double g = r * 0.95, b = r * 1.05;
			//Shoulders: a wide soft ellipse low in the frame.
			const double sx = x / 0.42, sy = ( y + 0.62 ) / 0.3;
			const double shoulders = 1.0 - smoothstepd( 0.85, 1.05, std::sqrt( sx * sx + sy * sy ) );
			//The head: an ellipse, lit from the upper left.
			const double hx = x / 0.17, hy = ( y - 0.05 ) / 0.23;
			const double hr = std::sqrt( hx * hx + hy * hy );
			const double head = 1.0 - smoothstepd( 0.9, 1.04, hr );
			const double neck = ( 1.0 - smoothstepd( 0.06, 0.08, std::fabs( x ) ) ) * ( y < -0.1 && y > -0.38 ? 1.0 : 0.0 );
			double skin = 0.55 + 0.35 * ( 1.0 - hr * hr ) - 0.25 * x - 0.1 * y;
			//Brow shadow, eyes, nose and mouth.
			auto blob = [ & ]( double cx, double cy, double rx, double ry ) {
				const double dx = ( x - cx ) / rx, dy = ( y - cy ) / ry;
				return std::exp( -( dx * dx + dy * dy ) );
			};
			skin -= 0.22 * blob( 0.0, 0.11, 0.13, 0.03 );
			skin -= 0.35 * blob( -0.06, 0.07, 0.03, 0.017 ) + 0.35 * blob( 0.06, 0.07, 0.03, 0.017 );
			skin += 0.12 * blob( 0.0, 0.01, 0.015, 0.05 );
			skin -= 0.3 * blob( 0.0, -0.09, 0.05, 0.014 );
			const double hair = smoothstepd( 0.1, 0.2, y ) * head * ( hr > 0.55 ? 1.0 : 0.0 );
			const double sr = 0.95 * skin, sg = 0.72 * skin, sb = 0.6 * skin;
			const double shirt = 0.35 - 0.3 * ( y + 0.5 );
			const double body  = std::max( shoulders, neck );
			r = r + ( shirt * 0.35 - r ) * shoulders;
			g = g + ( shirt * 0.55 - g ) * shoulders;
			b = b + ( shirt * 0.95 - b ) * shoulders;
			const double face = std::max( head, neck * ( 1.0 - shoulders ) );
			r += ( sr - r ) * face;
			g += ( sg - g ) * face;
			b += ( sb - b ) * face;
			r += ( 0.12 - r ) * hair;
			g += ( 0.08 - g ) * hair;
			b += ( 0.06 - b ) * hair;
			(void)body;
			const double corner = std::sqrt( x * x / ( aspect * aspect * 0.25 ) + y * y / 0.25 );
			const size_t o = ( static_cast< size_t >( j ) * width + i ) * 4;
			out[ o + 0 ]   = static_cast< float >( std::clamp( r, 0.0, 1.0 ) );
			out[ o + 1 ]   = static_cast< float >( std::clamp( g, 0.0, 1.0 ) );
			out[ o + 2 ]   = static_cast< float >( std::clamp( b, 0.0, 1.0 ) );
			out[ o + 3 ]   = static_cast< float >( 1.0 - 0.5 * smoothstepd( 1.1, 1.4, corner ) );
		}
	return out;
}

Floats uniformGrey( int width, int height, float value )
{
	Floats out( static_cast< size_t >( width ) * height * 4, value );
	for( size_t i = 3; i < out.size(); i += 4 )
		out[ i ] = 1.0f;
	return out;
}


/// An 8-bit RGB or RGBA, non-interlaced PNG into floats, bottom row first (as
/// GL stores it). The --clip reader for the gallery's real-footage frame.
bool readPng( const std::string& path, int& width, int& height, Floats& out )
{
	std::ifstream file( path, std::ios::binary );
	Bytes data( ( std::istreambuf_iterator< char >( file ) ), std::istreambuf_iterator< char >() );
	if( data.size() < 33 || std::memcmp( data.data(), "\x89PNG\r\n\x1a\n", 8 ) != 0 )
		return false;
	auto u32 = [ & ]( size_t at ) {
		return ( static_cast< uint32_t >( data[ at ] ) << 24 ) | ( static_cast< uint32_t >( data[ at + 1 ] ) << 16 )
		       | ( static_cast< uint32_t >( data[ at + 2 ] ) << 8 ) | data[ at + 3 ];
	};
	Bytes idat;
	int channels = 0;
	for( size_t at = 8; at + 12 <= data.size(); )
	{
		const uint32_t length = u32( at );
		const std::string type( reinterpret_cast< const char* >( &data[ at + 4 ] ), 4 );
		if( at + 12 + length > data.size() )
			return false;
		const unsigned char* body = &data[ at + 8 ];
		if( type == "IHDR" )
		{
			width  = static_cast< int >( u32( at + 8 ) );
			height = static_cast< int >( u32( at + 12 ) );
			if( body[ 8 ] != 8 || body[ 12 ] != 0 || ( body[ 9 ] != 2 && body[ 9 ] != 6 ) )
				return false;
			channels = body[ 9 ] == 6 ? 4 : 3;
		}
		else if( type == "IDAT" )
			idat.insert( idat.end(), body, body + length );
		else if( type == "IEND" )
			break;
		at += 12 + length;
	}
	if( channels == 0 || width <= 0 || height <= 0 )
		return false;
	const size_t stride = static_cast< size_t >( width ) * channels;
	Bytes raw( ( stride + 1 ) * height );
	uLongf rawSize = static_cast< uLongf >( raw.size() );
	if( uncompress( raw.data(), &rawSize, idat.data(), static_cast< uLong >( idat.size() ) ) != Z_OK || rawSize != raw.size() )
		return false;
	Bytes previous( stride, 0 ), row( stride );
	out.assign( static_cast< size_t >( width ) * height * 4, 1.0f );
	for( int y = 0; y < height; ++y )
	{
		const unsigned char filter = raw[ y * ( stride + 1 ) ];
		const unsigned char* line  = &raw[ y * ( stride + 1 ) + 1 ];
		for( size_t i = 0; i < stride; ++i )
		{
			const int a = i >= static_cast< size_t >( channels ) ? row[ i - channels ] : 0;
			const int b = previous[ i ];
			const int c = i >= static_cast< size_t >( channels ) ? previous[ i - channels ] : 0;
			int pred    = 0;
			switch( filter )
			{
			case 1: pred = a; break;
			case 2: pred = b; break;
			case 3: pred = ( a + b ) / 2; break;
			case 4:
			{
				const int p = a + b - c, pa = std::abs( p - a ), pb = std::abs( p - b ), pc = std::abs( p - c );
				pred        = ( pa <= pb && pa <= pc ) ? a : ( pb <= pc ? b : c );
				break;
			}
			default: break;
			}
			row[ i ] = static_cast< unsigned char >( line[ i ] + pred );
		}
		for( int x = 0; x < width; ++x )
			for( int ch = 0; ch < channels; ++ch )
				out[ ( static_cast< size_t >( height - 1 - y ) * width + x ) * 4 + ch ] = row[ static_cast< size_t >( x ) * channels + ch ] / 255.0f;
		previous = row;
	}
	return true;
}
