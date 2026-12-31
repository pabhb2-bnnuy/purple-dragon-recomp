#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace purple {

// A memory card kept as a folder on the PC. Each saved game is a .gci file, the format that other
// GameCube programs use: the card's own entry for it, 64 bytes, and then its blocks.
class MemoryCard {
public:
    static constexpr std::uint32_t kBlockSize = 0x2000;
    static constexpr std::uint32_t kBlocks = 251;  // the ones free in an empty 16-megabit card
    static constexpr std::size_t kMaxFiles = 127;

    // The console's own numbers for how things went.
    enum Result : std::int32_t {
        kReady = 0,
        kNoCard = -3,
        kNoFile = -4,
        kIoError = -5,
        kExists = -7,
        kNoEntry = -8,
        kNoSpace = -9,
        kLimit = -11,
        kFatal = -128,
    };

    // The entry of a file, as the console stores it. The numbers are where each part starts.
    struct Entry {
        enum : std::size_t {
            kGame = 0,  // four letters of the game and two of the company
            kBannerFormat = 7,
            kName = 8,  // 32 letters
            kTime = 40,  // seconds since 2000
            kIconAddress = 44,
            kIconFormat = 48,
            kIconSpeed = 50,
            kPermission = 52,
            kFirstBlock = 54,
            kLength = 56,  // in blocks
            kComment = 60,
        };
        std::array<std::uint8_t, 64> bytes{};

        [[nodiscard]] std::uint32_t get(std::size_t at, std::size_t size) const;
        void set(std::size_t at, std::size_t size, std::uint32_t value);
        [[nodiscard]] std::string name() const;
    };

    // Reads what the folder has. It is created with the first saved game.
    explicit MemoryCard(std::filesystem::path folder);

    // These return a file's number, or a negative `Result`.
    [[nodiscard]] int find(std::string_view name) const;
    int create(std::string_view name, std::uint32_t size, std::span<const std::uint8_t> game,
               std::uint32_t time);

    Result remove(int file);
    Result read(int file, std::uint32_t offset, std::span<std::uint8_t> out) const;
    Result write(int file, std::uint32_t offset, std::span<const std::uint8_t> in);
    Result set_entry(int file, const Entry& entry);
    [[nodiscard]] const Entry* entry(int file) const;

    [[nodiscard]] std::uint32_t free_blocks() const;
    [[nodiscard]] std::uint32_t free_files() const;

private:
    struct File {
        Entry entry;
        std::vector<std::uint8_t> data;
        std::filesystem::path path;
    };
    [[nodiscard]] const File* at(int file) const;
    Result save(const File& file) const;

    std::filesystem::path folder_;
    std::array<File, kMaxFiles> files_;  // the ones without data are free
};

}  // namespace purple
