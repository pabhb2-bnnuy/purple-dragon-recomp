#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <tuple>
#include <vector>

namespace purple {

// A texture in BC7, with its smaller copies. See bc7.h.
struct LargeTexture {
    std::uint32_t width = 0, height = 0;
    std::vector<std::uint8_t> blocks;
};

// Which of the game's textures it is: by what its pixels are, as the console has them.
struct TextureName {
    std::uint64_t hash = 0;  // hash_bytes of the largest picture
    std::uint32_t width = 0, height = 0;
    auto operator<=>(const TextureName&) const = default;
};

// A file with large copies of the game's textures. It is made on the player's PC from their own disc, and grows while
// that goes on. It can be deleted: it is made again. From any thread.
class TexturePack {
public:
    // If the file cannot be read, or is of another version, it starts again.
    explicit TexturePack(const std::filesystem::path& path);

    [[nodiscard]] bool has_any() const;
    [[nodiscard]] bool has(const TextureName& name) const;
    [[nodiscard]] std::optional<LargeTexture> read(const TextureName& name) const;
    // False if it could not be written. Another copy of the game may be using the file.
    bool add(const TextureName& name, const LargeTexture& texture);
    [[nodiscard]] bool can_grow() const { return can_grow_; }

private:
    struct Place {
        std::uint64_t offset = 0;
        std::uint32_t width = 0, height = 0, size = 0;
    };
    mutable std::mutex mutex_;
    mutable std::fstream file_;
    std::map<TextureName, Place> places_;
    std::uint64_t end_ = 0;
    bool can_grow_ = false;
};

}  // namespace purple
