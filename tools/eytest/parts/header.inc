//===========================================================================
// What every part shares: the check log, formatting, the rasters.
//===========================================================================
constexpr double kPi = 3.14159265358979323846;
constexpr double kU  = 1.0 / 16777216.0;///< 2^-24: half a float ULP at 1

using Floats = std::vector< float >;
using Bytes  = std::vector< unsigned char >;

int g_failures = 0;
std::string fmt( const char* format, ... )
{
	char buffer[ 2048 ];
	va_list args;
	va_start( args, format );
	std::vsnprintf( buffer, sizeof( buffer ), format, args );
	va_end( args );
	return buffer;
}

void Check( bool condition, const std::string& message )
{
	std::printf( "  %s  %s\n", condition ? "ok  " : "FAIL", message.c_str() );
	std::fflush( stdout );
	if( !condition )
		++g_failures;
}

/// Every check that reads pictures runs at the dev raster and at CI's.
const std::pair< int, int > kRasters[] = { { 640, 360 }, { 320, 180 } };

/// On Apple's software renderer (EYTEST_RENDERER=software) a frame of the
/// field costs seconds: the checks verify runs there shrink their tracer
/// count and frames, never their bounds.
inline bool SoftwareRenderer()
{
	const char* r = std::getenv( "EYTEST_RENDERER" );
	return r != nullptr && std::string( r ) == "software";
}

/// A finite number, and under the bound: NaN fails every comparison, so
/// `x <= bound` alone would pass a NaN bound and fail a NaN error the same
/// way -- both are spelled out.
bool within( double error, double bound )
{
	return std::isfinite( error ) && std::isfinite( bound ) && error <= bound;
}
