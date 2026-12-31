#pragma once

#include <string>
#include <string_view>

#include "formats/byte_source.h"

namespace purple {

struct DiscFile {
    std::string path;  // relative to the disc root, '/' separated
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
};

// The file system of a GameCube disc.
class GameCubeDisc {
public:
    explicit GameCubeDisc(SourcePtr image);

    [[nodiscard]] const std::string& game_id() const { return game_id_; }
    [[nodiscard]] int revision() const { return revision_; }
    [[nodiscard]] const std::string& title() const { return title_; }
    [[nodiscard]] const std::vector<DiscFile>& files() const { return files_; }

    // Case-insensitive, like the console. Returns nullptr if there is no such file.
    [[nodiscard]] const DiscFile* find(std::string_view path) const;
    [[nodiscard]] SourcePtr open(const DiscFile& file) const;

private:
    void read_file_table();

    SourcePtr image_;
    std::string game_id_;
    std::string title_;
    int revision_ = 0;
    std::vector<DiscFile> files_;
};

}  // namespace purple
