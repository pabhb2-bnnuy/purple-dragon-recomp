#pragma once

#include <string>
#include <string_view>

#include "formats/byte_source.h"

namespace purple {

struct RkvEntry {
    std::string name;
    std::uint32_t offset = 0;
    std::uint32_t size = 0;
    std::uint32_t crc32 = 0;  // of the contents
};

// Krome's RKV2 archive. The layout is described in docs/formats/rkv.md.
class RkvArchive {
public:
    explicit RkvArchive(SourcePtr source);

    [[nodiscard]] const std::vector<RkvEntry>& entries() const { return entries_; }

    // Case-insensitive. Returns nullptr if there is no such file.
    [[nodiscard]] const RkvEntry* find(std::string_view name) const;
    [[nodiscard]] std::vector<std::uint8_t> read(const RkvEntry& entry) const;

private:
    SourcePtr source_;
    std::vector<RkvEntry> entries_;
};

}  // namespace purple
