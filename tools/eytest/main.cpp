/**
    eytest -- render Eddy offline, and measure what its flow does.

    It drives the REAL plugin class, through the same ProcessOpenGL a host
    calls, with the shaders the plugin compiles. A test that exercises a
    reimplementation tests the reimplementation.

        eytest --out /tmp/frame.png         the source
        eytest --over --out /tmp/over.png   the Over, on the harness's portrait
        eytest --over --clip F.png          the Over on a PNG (8-bit RGB or RGBA)
        eytest --list [--over]              every parameter, kind and default
        eytest --set "Seed=Bands"           by name; an option by its element's name
        eytest --warm T                     T model seconds after the first frame
        eytest [--over] --pipe              raw RGBA frames in on stdin, out on stdout
        eytest [--over] --film N            N frames, raw RGBA on stdout

    `--script` is the fleet's cue format for --pipe/--film: `frame  Name  value`,
    ramped between cues (options, booleans and events step).

    The claims:

        --offline    no GL: names, mappings, the noise's moments and derivatives,
                     Speed as the field's RMS, the walls, the wrap, the step's
                     stability, the step plan
        --div        the GPU velocity is the double curl's, and divergence-free
        --liouville  a uniform wash stays uniform (chi^2), Walls and Wrap, the clip on
        --rk4        the GPU integrates as double RK4, to float's rounding, up to
                     the horizon; the finite-time Lyapunov exponent
        --walls      no tracer leaves; the normal velocity on a wall is 0; Wrap's
                     crossings balance
        --spectrum   the GPU field's RMS is Speed; octave energies follow k^-n
        --fps        10 s at 60, 118 and 144 fps; Speed by tracer travel
        --count      the density at 64k, 1M and 4M; noise as 1/sqrt(N)
        --trail      the accumulation decays as exp( -t / Trail ), at any fps
        --gust       a gust's RMS through its decay; synced onsets on the bars
        --state      the GL state the host hands over is the state it gets back
        --mix0       (the Over) Mix 0 is the clip, exactly
        --contour    (the Over) with Speed 0 every tracer stays on its contour of psi
        --flux       (the Over) flux through segments is psi's change along them
        --paint      (the Over) every tracer drawn in the clip's colour at its pixel
        --motion     (the Over) the clip's motion a second, analytic, at any fps;
                     a still clip gives exactly 0; the lag is exp( -t / tau )

        --negative   every check above against a wrong model, each must FAIL
        --bench      ms a frame at 720p, 1080p and 4K, at 256k, 1M and 4M

    EYTEST_RENDERER=software runs on Apple's software renderer.

    Every part of the harness is tracked in git: main.cpp and the parts/ it includes.
*/

#include "Controls.h"
#include "Eddy.h"
#include "Model.h"

#include <OpenGL/OpenGL.h>
#include <OpenGL/gl3.h>
#include <zlib.h>

#include <unistd.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <numeric>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace eddy;

namespace
{
#include "parts/header.inc"
#include "parts/pictures.inc"
#include "parts/gl.inc"
#include "parts/rig.inc"
#include "parts/pipe.inc"
#include "parts/flow.inc"
#include "parts/frame.inc"
#include "parts/over.inc"
#include "parts/negative.inc"
} // namespace

int main( int argc, char** argv )
{
	std::string outPath = "/tmp/eddy.png";
	std::vector< std::string > settings;
	int width = 1280, height = 720, frames = 3;
	double warm = 0.0;
	bool over = false, beat = false, moving = false;
	double bpm = 120.0;
	int filmFrames = 0;
	std::string mode, scriptPath, clipPath, dumpPath;

	for( int i = 1; i < argc; ++i )
	{
		const std::string argument = argv[ i ];
		const bool hasNext         = i + 1 < argc;
		if( argument == "--help" || argument == "-h" )
		{
			std::printf( "eytest -- render Eddy offline and measure what its flow does\n\n"
			             "  --out PATH        render and write a PNG here (default /tmp/eddy.png)\n"
			             "  --over            the Over (SW Eddy Over), on the harness's portrait\n"
			             "  --clip PATH.png   the Over's clip from an 8-bit RGBA or RGB PNG, at its own size\n"
			             "  --size WxH        render size (default 1280x720)\n"
			             "  --frames N        frames after the warm-up (default 3), at 60 fps\n"
			             "  --warm T          T model seconds after the first frame\n"
			             "  --beat            drive a 120 BPM transport\n"
			             "  --moving          the Over's portrait sways side to side, once a second\n"
			             "  --set \"Name=V\"    a parameter by name; an option by number or element name\n"
			             "  --dump PATH       write the state (float u, v, origin u, origin v a tracer) instead of a PNG\n"
			             "  --list            every parameter, kind and default, then exit\n"
			             "  --pipe            raw RGBA frames in on stdin, out on stdout (the Over's clip)\n"
			             "  --film N          N frames, raw RGBA on stdout (the Over on its swaying portrait)\n"
			             "  --script PATH     cues for --pipe/--film: 'frame Name value', ramped (options step)\n"
			             "  --bpm N           --pipe/--film's transport (default 120; 0 sends none)\n\n"
			             "  --offline --div --liouville --rk4 --walls --spectrum --fps --count --trail --gust --state\n"
			             "  --mix0 --contour --flux --paint --motion --negative --bench\n" );
			return 0;
		}
		else if( argument == "--out" && hasNext )
			outPath = argv[ ++i ];
		else if( argument == "--set" && hasNext )
			settings.push_back( argv[ ++i ] );
		else if( argument == "--frames" && hasNext )
			frames = std::max( 1, std::atoi( argv[ ++i ] ) );
		else if( argument == "--warm" && hasNext )
			warm = std::max( 0.0, std::strtod( argv[ ++i ], nullptr ) );
		else if( argument == "--dump" && hasNext )
			dumpPath = argv[ ++i ];
		else if( argument == "--clip" && hasNext )
			clipPath = argv[ ++i ];
		else if( argument == "--over" )
			over = true;
		else if( argument == "--beat" )
			beat = true;
		else if( argument == "--moving" )
			moving = true;
		else if( argument == "--list" )
			mode = "list";
		else if( argument == "--pipe" )
			mode = "pipe";
		else if( argument == "--film" && hasNext )
		{
			mode       = "film";
			filmFrames = std::max( 1, std::atoi( argv[ ++i ] ) );
		}
		else if( argument == "--script" && hasNext )
			scriptPath = argv[ ++i ];
		else if( argument == "--bpm" && hasNext )
			bpm = std::strtod( argv[ ++i ], nullptr );
		else if( argument == "--size" && hasNext )
		{
			const std::string value = argv[ ++i ];
			if( std::sscanf( value.c_str(), "%dx%d", &width, &height ) != 2 || width <= 0 || height <= 0 )
			{
				std::fprintf( stderr, "--size wants WxH, not '%s'\n", value.c_str() );
				return 2;
			}
		}
		else if( argument.rfind( "--", 0 ) == 0
		         && std::set< std::string > { "offline", "div", "liouville", "rk4", "walls", "spectrum", "fps", "count", "trail", "gust", "state",
		                                      "mix0", "contour", "flux", "paint", "motion", "negative", "bench" }
		                .count( argument.substr( 2 ) ) )
			mode = argument.substr( 2 );
		else
		{
			std::fprintf( stderr, "unknown argument '%s' (try --help)\n", argument.c_str() );
			return 2;
		}
	}

	if( mode == "list" )
	{
		EddyPlugin plugin( over );
		std::printf( "%-3s %-16s %-9s %s\n", "id", "name", "kind", "default" );
		for( const NamedParameter& p : listParameters( plugin ) )
		{
			std::string extra;
			if( p.type == FF_TYPE_OPTION )
			{
				extra = "  (";
				for( unsigned int e = 0; e < plugin.GetNumParamElements( p.index ); ++e )
					extra += std::string( e ? ", " : "" ) + plugin.GetParamElementName( p.index, e );
				extra += ")";
			}
			const char* display = plugin.GetParameterDisplay( p.index );
			std::printf( "%-3u %-16s %-9s %.4f  %s%s\n", p.index, p.name.c_str(), kindName( p.type ), p.value,
			             display && p.type != FF_TYPE_TEXT ? display : "", extra.c_str() );
		}
		return 0;
	}
	if( mode == "offline" )
	{
		runOffline( Perturb {} );
		std::printf( "\n  %s\n", g_failures == 0 ? "PASS" : "FAIL" );
		return g_failures == 0 ? 0 : 1;
	}

	//A reader that hangs up must end --pipe/--film with exit 1 and a message,
	//not SIGPIPE's silent 141: ignored here, the write fails with EPIPE.
	std::signal( SIGPIPE, SIG_IGN );

	CGLContextObj context = createContext();
	if( context == nullptr )
	{
		std::fprintf( stderr, "could not create an OpenGL 4.1 core context\n" );
		return 1;
	}

	int result = 0;
	const Perturb none;
	if( mode == "pipe" || mode == "film" )
		result = runPipe( over, width, height, bpm, scriptPath, mode == "film" ? filmFrames : 0, mode == "pipe", settings );
	else if( mode.empty() )
	{
		Floats clip;
		if( !clipPath.empty() && !readPng( clipPath, width, height, clip ) )
		{
			std::fprintf( stderr, "--clip: cannot read %s as an 8-bit RGB or RGBA PNG\n", clipPath.c_str() );
			return 2;
		}
		Rig rig( over );
		if( !rig.Init( width, height, clip.empty() ? nullptr : &clip ) )
			result = 1;
		else
		{
			rig.beat   = beat;
			rig.moving = moving;
			for( const std::string& setting : settings )
			{
				std::string error;
				if( !applySetting( rig.plugin, setting, error ) )
				{
					std::fprintf( stderr, "--set %s: %s\n", setting.c_str(), error.c_str() );
					return 2;
				}
			}
			if( !rig.Render( 1 ) || ( warm > 0.0 && !rig.Warm( warm ) ) || ( frames > 1 && !rig.Render( frames - 1 ) ) )
				result = 1;
			else if( !dumpPath.empty() )
			{
				const Floats state = rig.State();
				FILE* file         = std::fopen( dumpPath.c_str(), "wb" );
				const bool ok      = file && std::fwrite( state.data(), sizeof( float ), state.size(), file ) == state.size();
				if( file )
					std::fclose( file );
				result = ok ? 0 : 1;
			}
			else if( writePng( outPath, width, height, rig.Output() ) )
				std::printf( "wrote %s -- %s, %dx%d, %d frames\n", outPath.c_str(), over ? "Over" : "source", width, height, frames );
			else
				result = 1;
		}
	}
	else
	{
		static const std::map< std::string, int ( * )( const Perturb& ) > checks = {
			{ "div", runDiv }, { "liouville", runLiouville }, { "rk4", runRk4 }, { "walls", runWalls }, { "spectrum", runSpectrum },
			{ "fps", runFps }, { "count", runCount }, { "trail", runTrail }, { "gust", runGust }, { "state", runState },
			{ "mix0", runMix0 }, { "contour", runContour }, { "flux", runFlux }, { "paint", runPaint }, { "motion", runMotion },
		};
		if( checks.count( mode ) )
			checks.at( mode )( none );
		else if( mode == "negative" )
			runNegative();
		else if( mode == "bench" )
			runBench();
		if( mode != "bench" )
			std::printf( "\n  %s\n", g_failures == 0 ? "PASS" : "FAIL" );
		result = g_failures == 0 ? 0 : 1;
	}

	CGLSetCurrentContext( nullptr );
	CGLDestroyContext( context );
	return result;
}
