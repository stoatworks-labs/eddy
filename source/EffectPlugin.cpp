#include "Eddy.h"

/**
    The Over: the same ink over a clip, painted by the clip at the pixel each
    grain lands on, the clip's luma and its motion part of the stream
    function. See SourcePlugin.cpp for why this registration lives in its own
    target.

    `SW Eddy Over` is twelve characters, inside FFGL's sixteen.
*/
namespace
{
class EddyOver : public eddy::EddyPlugin
{
public:
	EddyOver() :
		EddyPlugin( true )
	{
	}
};
} // namespace

static CFFGLPluginInfo PluginInfo(
	PluginFactory< EddyOver >,// Create method
	"EY02",                   // Plugin unique ID of maximum length 4
	"SW Eddy Over",           // Plugin name
	2,                        // API major version number
	1,                        // API minor version number
	0,                        // Plugin major version number
	1,                        // Plugin minor version number
	FF_EFFECT,                // Plugin type
	"Ink carried by an incompressible flow and painted by the clip: each of up to four million grains (1M by default) "
	"takes the clip's colour where it lands.\n\n"
	"The clip's luma is part of the stream function (Clip Flow), so ink circles its bright and dark shapes along their "
	"contours, and its motion a second pushes the ink (Motion Push). Composite (Ink Only by default) lays the ink over "
	"the clip, reveals the clip through it, or shows it alone. Mix 0 is the clip.",
	"Eddy Over FFGL effect"   // About
);

extern "C" const char* EddyOverBuildStamp()
{
	return "eddy " EDDY_VERSION " Over, built " __DATE__ " " __TIME__;
}
