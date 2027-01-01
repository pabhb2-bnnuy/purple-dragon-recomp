#include "textures/texture_pack.h"

#include <system_error>

#ifdef _MSC_VER
#include <share.h>
#endif

#include "core/hash_bytes.h"

namespace purple {
namespace {

// Change it when hash_bytes, or how the textures are made, changes.
constexpr std::uint64_t kVersion = 0x3130'5854'4450'5550;

// What goes before each one.
struct Header {
    std::uint64_t name = 0, check = 0;
    std::uint32_t small_width = 0, small_height = 0, width = 0, height = 0, size = 0, unused = 0;
};

template <typename T>
bool read_value(std::fstream& file, T& value) {
    return static_cast<bool>(file.read(reinterpret_cast<char*>(&value), sizeof value));
}
template <typename T>
void write_value(std::fstream& file, const T& value) {
    file.write(reinterpret_cast<const char*>(&value), sizeof value);
}

// The first one to open it is the only one that can write.
std::fstream open(const std::filesystem::path& path, std::ios::openmode mode) {
#ifdef _MSC_VER
    return std::fstream(path, mode | std::ios::binary, (mode & std::ios::out) ? _SH_DENYWR : _SH_DENYNO);
#else
    return std::fstream(path, mode | std::ios::binary);
#endif
}

}  // namespace

TexturePack::TexturePack(const std::filesystem::path& path) {
    std::error_code ignored;
    std::filesystem::create_directories(path.parent_path(), ignored);
    file_ = open(path, std::ios::in | std::ios::out);
    can_grow_ = file_.is_open();
    if (!can_grow_) file_ = open(path, std::ios::in);
    std::uint64_t version = 0;
    if (file_.is_open() && read_value(file_, version) && version == kVersion) {
        end_ = sizeof version;
        const std::uint64_t size = std::filesystem::file_size(path, ignored);
        Header header;
        while (!ignored && file_.seekg(static_cast<std::streamoff>(end_)) && read_value(file_, header)) {
            const std::uint64_t offset = end_ + sizeof header;
            if (offset + header.size > size) break;  // it was closed while it was writing
            places_[{header.name, header.small_width, header.small_height}] = {offset, header.width, header.height,
                                                                                header.size};
            end_ = offset + header.size;
        }
        file_.clear();
        return;
    }
    if (file_.is_open() && !can_grow_) return;  // someone is starting it
    file_.close();  // before, or it would not let us
    file_ = open(path, std::ios::in | std::ios::out | std::ios::trunc);
    can_grow_ = file_.is_open();
    if (!can_grow_) return;
    write_value(file_, kVersion);
    file_.flush();
    end_ = sizeof kVersion;
}

bool TexturePack::has_any() const {
    const std::scoped_lock lock(mutex_);
    return !places_.empty();
}

bool TexturePack::has(const TextureName& name) const {
    const std::scoped_lock lock(mutex_);
    return places_.contains(name);
}

std::optional<LargeTexture> TexturePack::read(const TextureName& name) const {
    const std::scoped_lock lock(mutex_);
    const auto found = places_.find(name);
    if (found == places_.end()) return std::nullopt;
    const Place& place = found->second;
    LargeTexture texture{place.width, place.height, std::vector<std::uint8_t>(place.size)};
    Header header;
    file_.clear();
    file_.seekg(static_cast<std::streamoff>(place.offset - sizeof header));
    if (!read_value(file_, header)) return std::nullopt;
    file_.read(reinterpret_cast<char*>(texture.blocks.data()), static_cast<std::streamsize>(place.size));
    if (!file_ || hash_bytes(texture.blocks) != header.check) return std::nullopt;
    return texture;
}

bool TexturePack::add(const TextureName& name, const LargeTexture& texture) {
    const std::scoped_lock lock(mutex_);
    if (!can_grow_) return false;
    const auto size = static_cast<std::uint32_t>(texture.blocks.size());
    file_.clear();
    file_.seekp(static_cast<std::streamoff>(end_));
    write_value(file_, Header{name.hash, hash_bytes(texture.blocks), name.width, name.height, texture.width,
                              texture.height, size, 0});
    file_.write(reinterpret_cast<const char*>(texture.blocks.data()), static_cast<std::streamsize>(size));
    file_.flush();
    if (!file_) return false;
    const std::uint64_t offset = end_ + sizeof(Header);
    places_[name] = {offset, texture.width, texture.height, size};
    end_ = offset + size;
    return true;
}

}  // namespace purple
