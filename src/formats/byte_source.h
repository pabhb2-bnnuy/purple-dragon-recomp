#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <span>
#include <stdexcept>
#include <vector>

namespace purple {

// Thrown when input data is damaged, truncated or not the expected format.
class FormatError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Random access to a block of bytes: a file, a disc image, or a part of one.
// Sources stack: an RKV archive is a slice of a disc, which is a CISO in a file.
// Not thread safe.
class ByteSource {
public:
    virtual ~ByteSource() = default;

    [[nodiscard]] virtual std::uint64_t size() const = 0;

    // Fills `out` completely, or throws FormatError if the range is out of bounds.
    void read(std::uint64_t offset, std::span<std::uint8_t> out) const;
    [[nodiscard]] std::vector<std::uint8_t> read(std::uint64_t offset, std::size_t length) const;

protected:
    // Called only with ranges that lie inside size().
    virtual void read_checked(std::uint64_t offset, std::span<std::uint8_t> out) const = 0;
};

using SourcePtr = std::shared_ptr<const ByteSource>;

class FileSource final : public ByteSource {
public:
    explicit FileSource(const std::filesystem::path& path);
    [[nodiscard]] std::uint64_t size() const override { return size_; }

protected:
    void read_checked(std::uint64_t offset, std::span<std::uint8_t> out) const override;

private:
    mutable std::ifstream file_;
    std::uint64_t size_ = 0;
};

class MemorySource final : public ByteSource {
public:
    explicit MemorySource(std::vector<std::uint8_t> data) : data_(std::move(data)) {}
    [[nodiscard]] std::uint64_t size() const override { return data_.size(); }

protected:
    void read_checked(std::uint64_t offset, std::span<std::uint8_t> out) const override;

private:
    std::vector<std::uint8_t> data_;
};

// A window onto part of another source.
class SliceSource final : public ByteSource {
public:
    SliceSource(SourcePtr parent, std::uint64_t offset, std::uint64_t size);
    [[nodiscard]] std::uint64_t size() const override { return size_; }

protected:
    void read_checked(std::uint64_t offset, std::span<std::uint8_t> out) const override;

private:
    SourcePtr parent_;
    std::uint64_t offset_;
    std::uint64_t size_;
};

}  // namespace purple
