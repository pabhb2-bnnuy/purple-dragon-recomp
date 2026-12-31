#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <span>
#include <utility>
#include <vector>

namespace purple {

// A file that keeps things that take a while to make, so that they are ready the next time. It can
// be deleted without losing anything else, so whatever goes wrong with it is not an error.
class RecordFile {
public:
    struct Record {
        std::uint32_t kind = 0;
        std::vector<std::uint8_t> bytes;
    };

    // Reads what there is. If it is of another version, it starts again; if it is damaged, only
    // what comes before that is good. Without a path, nothing is kept.
    RecordFile(std::filesystem::path path, std::uint64_t version);

    // What there was in the file when it was opened. Only once.
    [[nodiscard]] std::vector<Record> take() { return std::exchange(records_, {}); }
    // From any thread.
    void add(std::uint32_t kind, std::span<const std::uint8_t> bytes);

private:
    std::filesystem::path path_;
    std::vector<Record> records_;
    std::mutex mutex_;
};

}  // namespace purple
