#include "formats/byte_source.h"

#include <algorithm>

namespace purple {

void ByteSource::read(std::uint64_t offset, std::span<std::uint8_t> out) const {
    if (offset > size() || out.size() > size() - offset) {
        throw FormatError("read past the end of the data (truncated or damaged file?)");
    }
    if (!out.empty()) {
        read_checked(offset, out);
    }
}

std::vector<std::uint8_t> ByteSource::read(std::uint64_t offset, std::size_t length) const {
    // Checked before allocating, so a damaged length cannot ask for gigabytes.
    if (offset > size() || length > size() - offset) {
        throw FormatError("read past the end of the data (truncated or damaged file?)");
    }
    std::vector<std::uint8_t> out(length);
    read(offset, std::span(out));
    return out;
}

FileSource::FileSource(const std::filesystem::path& path) : file_(path, std::ios::binary) {
    if (!file_) {
        throw std::runtime_error("cannot open the file");
    }
    size_ = std::filesystem::file_size(path);
}

void FileSource::read_checked(std::uint64_t offset, std::span<std::uint8_t> out) const {
    file_.clear();
    file_.seekg(static_cast<std::streamoff>(offset));
    file_.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
    if (!file_) {
        throw std::runtime_error("disk read failed");
    }
}

void MemorySource::read_checked(std::uint64_t offset, std::span<std::uint8_t> out) const {
    std::copy_n(data_.begin() + static_cast<std::ptrdiff_t>(offset), out.size(), out.begin());
}

SliceSource::SliceSource(SourcePtr parent, std::uint64_t offset, std::uint64_t size)
    : parent_(std::move(parent)), offset_(offset), size_(size) {
    if (offset > parent_->size() || size > parent_->size() - offset) {
        throw FormatError("a file inside the image extends past its end");
    }
}

void SliceSource::read_checked(std::uint64_t offset, std::span<std::uint8_t> out) const {
    parent_->read(offset_ + offset, out);
}

}  // namespace purple
