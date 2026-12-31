#include "core/record_file.h"

#include <cstring>
#include <fstream>
#include <iterator>
#include <system_error>

#include "core/hash_bytes.h"

namespace purple {
namespace {

// What goes before each one.
struct Header {
    std::uint32_t kind = 0, size = 0;
    std::uint64_t hash = 0;
};

template <typename T>
std::span<const std::uint8_t> bytes_of(const T& value) {
    return {reinterpret_cast<const std::uint8_t*>(&value), sizeof value};
}

void write(std::ofstream& file, std::span<const std::uint8_t> bytes) {
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

}  // namespace

RecordFile::RecordFile(std::filesystem::path path, std::uint64_t version) : path_(std::move(path)) {
    if (path_.empty()) return;
    std::vector<std::uint8_t> all;
    if (std::ifstream file(path_, std::ios::binary); file) all.assign(std::istreambuf_iterator<char>(file), {});

    std::size_t good = 0;  // bytes
    std::uint64_t found = 0;
    if (all.size() >= sizeof found) std::memcpy(&found, all.data(), sizeof found);
    if (all.size() >= sizeof found && found == version) {
        good = sizeof found;
        while (all.size() - good >= sizeof(Header)) {
            Header header;
            std::memcpy(&header, all.data() + good, sizeof header);
            const std::span<const std::uint8_t> rest = std::span(all).subspan(good + sizeof header);
            if (rest.size() < header.size) break;
            const std::span<const std::uint8_t> bytes = rest.first(header.size);
            if (hash_bytes(bytes) != header.hash) break;
            records_.push_back({header.kind, {bytes.begin(), bytes.end()}});
            good += sizeof header + header.size;
        }
    }
    std::error_code ignored;
    if (good == 0) {
        std::filesystem::create_directories(path_.parent_path(), ignored);
        std::ofstream file(path_, std::ios::binary | std::ios::trunc);
        write(file, bytes_of(version));
        if (!file) path_.clear();
    } else if (good < all.size()) {
        std::filesystem::resize_file(path_, good, ignored);
        if (ignored) path_.clear();
    }
}

void RecordFile::add(std::uint32_t kind, std::span<const std::uint8_t> bytes) {
    const std::scoped_lock lock(mutex_);
    if (path_.empty()) return;
    const Header header{kind, static_cast<std::uint32_t>(bytes.size()), hash_bytes(bytes)};
    std::ofstream file(path_, std::ios::binary | std::ios::app);
    write(file, bytes_of(header));
    write(file, bytes);
}

}  // namespace purple
