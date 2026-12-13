#pragma once

#include <initializer_list>
#include <string>

/**
    The passes, as GLSL source.

    The state is a pair of RGBA32F textures, ping-ponged: one texel a tracer,
    xy its position (u, v: fractions of the frame), zw where it was seeded
    (the seed coordinate, for Colour By Origin). The last step of a frame is
    always a pass of its own, so the other texture of the pair holds the
    state one step earlier, and the point pass can draw between the two.

        seed      every tracer laid by the Seed: Wash and Bands stratified
                  over the frame, Drops and Centre uniform in their discs
        step      Steps steps of RK4 a tracer, in a loop, through the field
        point     the vertex shader of the splat: a tracer's drawn position
                  (between its last two steps), its colour, its centre
        splat     the soft round splat, additive, gain-normalised to Count;
                  on Paper it carries the ink's absorbance, not its colour
        decay     nothing: the accumulation times a blend factor (Trail)
        tone      the accumulation tone-mapped into a layer, for the glow
        blur      a separable Gaussian, at half resolution (Glow)
        composite the ink on its ground: black, paper or a gradient (the
                  source), or the clip (the Over)
        probe     the harness only: the field at given points
        luma      the Over: the clip's luma, exact box means on a grid
        lblur     the Over: that grid blurred (Clip Scale), texel for texel
        motion    the Over: the luma's change a second, smoothed (Motion
                  Lag), and the clip's psi = Flow L + Push M

    The Over compiles step, point, composite and probe with `EDDY_OVER`
    defined. Every literal is under 15,000 bytes (MSVC C2026).
*/
namespace eddy::shaders
{
extern const char* const kVersion;
extern const char* const kOverDefine;
extern const char* const kQuadVertex;
extern const char* const kHash;
extern const char* const kNoise;
extern const char* const kField;
extern const char* const kSeeds;
extern const char* const kSeedFragment;
extern const char* const kStepFragment;
extern const char* const kPointVertex;
extern const char* const kSplatFragment;
extern const char* const kDecayFragment;
extern const char* const kToneFragment;
extern const char* const kBlurFragment;
extern const char* const kCompositeFragment;
extern const char* const kProbeFragment;
extern const char* const kLumaFragment;
extern const char* const kLumaBlurFragment;
extern const char* const kMotionFragment;

/// kVersion, the Over's define when asked, then the pieces.
std::string Assemble( bool over, std::initializer_list< const char* > pieces );

} // namespace eddy::shaders
