#pragma once

#include <cstdint>
#include <vector>

#include "formats/byte_source.h"

namespace purple {

// A .thp video: its pictures, without the sound. See thp.h for how each one is.
class ThpFile {
public:
    // Throws FormatError if it is not one.
    explicit ThpFile(SourcePtr file);

    [[nodiscard]] std::uint32_t count() const { return static_cast<std::uint32_t>(pictures_.size()); }
    // Ready for decode_thp.
    [[nodiscard]] std::vector<std::uint8_t> read(std::uint32_t number) const;

private:
    struct Place {
        std::uint64_t offset;
        std::uint32_t size;
    };
    SourcePtr file_;
    std::vector<Place> pictures_;
};

}  // namespace purple
