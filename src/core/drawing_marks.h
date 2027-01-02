#pragma once

#include <cstddef>
#include <cstdint>

namespace purple {

// The console's graphics chip has settings with numbers that nothing uses. With these, the game tells
// whoever draws something that cannot be known from the shapes.
// Two: in a cutscene, from how far to how far things are in focus. Otherwise, 0.
constexpr std::uint8_t kFocusMark = 0x70;
// It changes when only what goes over the picture is left to draw, like the energy and the texts.
constexpr std::uint8_t kOverMark = 0x72;
// Not 0 while it draws grass, and then another number each time.
constexpr std::uint8_t kGrassMark = 0x73;
// How much what it draws reflects, from 0 to 100, and 128 more if it has waves. Or how hot it is, and 256 more.
// 512 more if it is the skin of Spyro.
constexpr std::uint8_t kPolishMark = 0x74;
constexpr std::uint8_t kLevelMark = 0x75;     // it changes when the level is whole, with its particles
constexpr std::uint8_t kTimeMark = 0x76;      // hundredths of a second since the game started
// Three, for where the sun is: from the camera, to the right, up and ahead, from -32767 to 32767. Above
// those 16 bits, each has how much red, green or blue its light has. All are 0 if there is no sun.
constexpr std::uint8_t kSunMark = 0x77;
constexpr std::uint8_t kSkyMark = 0x7A;       // not 0 while it draws the sky
constexpr std::uint8_t kLightsMark = 0x7B;    // one bit for each light that is near what it draws
constexpr std::uint8_t kCastMark = 0x7C;      // not 0 while it darkens what is in the shadow of something
constexpr std::uint8_t kGlowMark = 0x7D;      // not 0 while it works out the glow and adds it
constexpr std::uint8_t kSceneMark = 0x7E;     // it changes when only particles and the like are left to draw
// With one of these, in a cutscene: when its characters are left too, and after them.
constexpr std::uint32_t kBeforeCharacters = 0x400000, kAfterCharacters = 0x800000;
constexpr std::uint8_t kParticleMark = 0x7F;  // not 0 while fire, smoke and the like are drawn

// The part of the chip that has the matrices also has places that nothing uses, for whole numbers with
// decimals. From this one on, five threes: what is right, up and ahead for the camera, where it is, and where
// the light that gives shade comes from. All of the world. The last three are 0 if there is none.
constexpr std::uint16_t kWorldMark = 0x700;
// How many lights there are near the camera, and seven numbers for each: where it is in the world, how far it
// reaches, and its colour.
constexpr std::uint16_t kNearLightsMark = 0x710;
constexpr std::size_t kMostNearLights = 16;
// The seconds since the last picture, how many things have touched the ground, and six numbers for each: where, its
// radius, how deep it goes in the snow, and how hard it pushes the water.
constexpr std::uint16_t kTouchesMark = 0x790;
constexpr std::size_t kMostTouches = 32;
// 64 rows of four numbers that say how grass bends: see gx.hlsl.
constexpr std::uint16_t kGrassRowsMark = 0xA00;

}  // namespace purple
