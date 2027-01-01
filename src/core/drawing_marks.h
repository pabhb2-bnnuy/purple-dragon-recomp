#pragma once

#include <cstdint>

namespace purple {

// The console's graphics chip has settings with numbers that nothing uses. With these, the game tells
// whoever draws something that cannot be known from the shapes.
constexpr std::uint8_t kSkyMark = 0x7A;       // not 0 while it draws the sky
constexpr std::uint8_t kLightsMark = 0x7B;    // one bit for each light that is near what it draws
constexpr std::uint8_t kCastMark = 0x7C;      // not 0 while it darkens what is in the shadow of something
constexpr std::uint8_t kGlowMark = 0x7D;      // not 0 while it works out the glow and adds it
constexpr std::uint8_t kSceneMark = 0x7E;     // it changes when only particles and the like are left to draw
constexpr std::uint8_t kParticleMark = 0x7F;  // not 0 while fire, smoke and the like are drawn

}  // namespace purple
