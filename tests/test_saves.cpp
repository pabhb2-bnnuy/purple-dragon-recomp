// The memory card that is a folder on the PC.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <vector>

#include "check.h"
#include "saves/memory_card.h"

using namespace purple;
namespace fs = std::filesystem;

namespace {

const std::vector<std::uint8_t> kGame{'G', '6', 'S', 'E', '7', 'D'};

struct Folder {
    fs::path path = fs::temp_directory_path() / u8"purple dragon test ñ";
    Folder() { fs::remove_all(path); }
    ~Folder() { fs::remove_all(path); }
};

void keeps_games() {
    const Folder folder;
    std::vector<std::uint8_t> data(MemoryCard::kBlockSize * 2);
    for (std::size_t i = 0; i < data.size(); ++i) data[i] = static_cast<std::uint8_t>(i * 7);
    {
        MemoryCard card(folder.path);
        CHECK(card.find("Slot 1") == MemoryCard::kNoFile);
        CHECK(!fs::exists(folder.path));  // nothing until there is something to keep
        const int file = card.create("Slot 1", MemoryCard::kBlockSize * 2, kGame, 1234);
        CHECK(file == 0 && card.find("Slot 1") == 0);
        CHECK(card.write(file, 0, data) == MemoryCard::kReady);
        MemoryCard::Entry entry = *card.entry(file);
        entry.set(MemoryCard::Entry::kComment, 4, 0x40);
        CHECK(card.set_entry(file, entry) == MemoryCard::kReady);
        CHECK(card.free_blocks() == MemoryCard::kBlocks - 2 && card.free_files() == 126);
    }
    // The format is the one of other programs: the entry and the blocks.
    CHECK(fs::file_size(folder.path / "G6SE-Slot 1.gci") == 64 + data.size());

    MemoryCard card(folder.path);
    std::vector<std::uint8_t> read(512);
    CHECK(card.read(0, 512, read) == MemoryCard::kReady);
    CHECK(std::ranges::equal(read, std::span(data).subspan(512, 512)));
    CHECK(card.entry(0)->get(MemoryCard::Entry::kTime, 4) == 1234);
    CHECK(card.entry(0)->get(MemoryCard::Entry::kComment, 4) == 0x40);

    CHECK(card.remove(0) == MemoryCard::kReady && card.find("Slot 1") == MemoryCard::kNoFile);
    CHECK(fs::exists(folder.path / "G6SE-Slot 1.bak"));
    CHECK(MemoryCard(folder.path).free_files() == 127);
}

void has_the_limits_of_a_card() {
    const Folder folder;
    MemoryCard card(folder.path);
    constexpr std::uint32_t kBlock = MemoryCard::kBlockSize;
    CHECK(card.create("a", 100, kGame, 0) == MemoryCard::kFatal);
    CHECK(card.create("a", kBlock * 252, kGame, 0) == MemoryCard::kNoSpace);
    CHECK(card.create("a", kBlock, kGame, 0) == 0);
    CHECK(card.create("a", kBlock, kGame, 0) == MemoryCard::kExists);
    std::vector<std::uint8_t> data(kBlock);
    CHECK(card.read(0, 512, data) == MemoryCard::kLimit);
    CHECK(card.write(0, 512, data) == MemoryCard::kLimit);
    CHECK(card.read(5, 0, data) == MemoryCard::kNoFile);
    // A name that Windows would not accept, or that would leave the folder.
    CHECK(card.create("../b:?", kBlock, kGame, 0) == 1);
    CHECK(fs::exists(folder.path / "G6SE-.._b__.gci"));
}

void ignores_damaged_files() {
    const Folder folder;
    fs::create_directories(folder.path);
    std::ofstream(folder.path / "broken.gci") << "not a saved game";
    const MemoryCard card(folder.path);
    CHECK(card.free_files() == 127);
    CHECK(fs::exists(folder.path / "broken.gci"));
}

}  // namespace

int main() {
    keeps_games();
    has_the_limits_of_a_card();
    ignores_damaged_files();
    return check::finish();
}
