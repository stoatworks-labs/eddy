#include "Eddy.h"

/**
    The source: ink carried by a curl-noise flow.

    Listed directly in the EddySource target, not in eddy_core: both plugins
    share the class and not the `CFFGLPluginInfo` below, and putting either
    registration in the shared library would register both plugins into both
    bundles. The core is an OBJECT library because this registers itself from
    a file-scope constructor nothing references (CMakeLists.txt).

    `SW Eddy` is seven characters; the FFGL name field is char[ 16 ] and not
    null-terminated. `oxbow probe` reads it back the way a host does.
*/
namespace
{
class EddySource : public eddy::EddyPlugin
{
public:
	EddySource() :
		EddyPlugin( false )
	{
	}
};
} // namespace

static CFFGLPluginInfo PluginInfo(
	PluginFactory< EddySource >,// Create method
	"EY01",                     // Plugin unique ID of maximum length 4
	"SW Eddy",                  // Plugin name
	2,                          // API major version number
	1,                          // API minor version number
	0,                          // Plugin major version number
	1,                          // Plugin minor version number
	FF_SOURCE,                  // Plugin type
	"Up to four million grains of ink (1M by default) carried by an incompressible flow: the curl of an evolving noise, "
	"so the ink is stretched into filaments and spirals but never gathers or thins.\n\n"
	"Speed is the flow's RMS in frame heights a second (0.06 by default); Scale the largest eddy; Turbulence adds "
	"smaller ones, moving the spectrum from k^-3 to k^-5/3. Walls keep every grain in the frame. "
	"Seed (Drops by default) is laid again at Reset.",
	"Eddy FFGL source"          // About
);

extern "C" const char* EddySourceBuildStamp()
{
	return "eddy " EDDY_VERSION " source, built " __DATE__ " " __TIME__;
}
