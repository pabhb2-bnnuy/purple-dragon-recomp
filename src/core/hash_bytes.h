#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <span>

#include <immintrin.h>

namespace purple {

// Not for secrets: only to notice whether something changed. Megabytes go through this in every
// frame, so it uses a step of AES, which processors do in hardware: eight blocks of 16 bytes at a
// time, each on its own. Two that differ in a single block never give the same.
inline std::uint64_t hash_bytes(std::span<const std::uint8_t> data) {
    constexpr std::size_t kBlock = 16, kLanes = 8;
    const auto load = [](const std::uint8_t* from) { return _mm_loadu_si128(reinterpret_cast<const __m128i*>(from)); };
    std::array<__m128i, kLanes> lanes;
    for (std::size_t i = 0; i < kLanes; ++i) lanes[i] = _mm_set_epi64x(static_cast<long long>(i + 1), 0x9E3779B185EBCA87);

    const std::uint8_t* at = data.data();
    std::size_t left = data.size();
    for (; left >= kBlock * kLanes; left -= kBlock * kLanes, at += kBlock * kLanes) {
        for (std::size_t i = 0; i < kLanes; ++i) lanes[i] = _mm_aesenc_si128(lanes[i], load(at + i * kBlock));
    }
    std::size_t lane = 0;
    for (; left >= kBlock; left -= kBlock, at += kBlock, ++lane) lanes[lane] = _mm_aesenc_si128(lanes[lane], load(at));
    if (left > 0) {
        std::array<std::uint8_t, kBlock> rest{};
        std::memcpy(rest.data(), at, left);
        lanes[lane] = _mm_aesenc_si128(lanes[lane], load(rest.data()));
    }

    __m128i all = _mm_set_epi64x(static_cast<long long>(data.size()), 0x27D4EB2F165667C5);
    for (const __m128i& one : lanes) all = _mm_aesenc_si128(all, one);
    for (int i = 0; i < 3; ++i) all = _mm_aesenc_si128(all, lanes[0]);
    return static_cast<std::uint64_t>(_mm_cvtsi128_si64(all));
}

}  // namespace purple
