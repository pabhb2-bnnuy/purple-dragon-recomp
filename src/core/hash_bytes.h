#pragma once

#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <span>

namespace purple {

// Not for secrets: only to notice whether something changed. Megabytes go through this in every
// frame, so it mixes four words at a time, each on its own.
inline std::uint64_t hash_bytes(std::span<const std::uint8_t> data) {
    const auto mix = [](std::uint64_t hash, std::uint64_t word) {
        return std::rotl(hash ^ word * 0xC2B2AE3D27D4EB4Full, 31) * 0x9E3779B185EBCA87ull;
    };
    std::array<std::uint64_t, 4> hashes{1, 2, 3, 4};
    for (; data.size() >= 32; data = data.subspan(32)) {
        std::array<std::uint64_t, 4> words;
        std::memcpy(words.data(), data.data(), 32);
        for (std::size_t i = 0; i < 4; ++i) hashes[i] = mix(hashes[i], words[i]);
    }
    std::uint64_t hash = data.size();
    for (const std::uint64_t one : hashes) hash = mix(hash, one);
    for (; !data.empty(); data = data.subspan(std::min<std::size_t>(data.size(), 8))) {
        std::uint64_t word = 0;
        std::memcpy(&word, data.data(), std::min<std::size_t>(data.size(), 8));
        hash = mix(hash, word);
    }
    return hash;
}

}  // namespace purple
