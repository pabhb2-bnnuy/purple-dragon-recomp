#include "saves/memory_card.h"

#include <algorithm>
#include <fstream>
#include <system_error>

namespace purple {
namespace fs = std::filesystem;

std::uint32_t MemoryCard::Entry::get(std::size_t at, std::size_t size) const {
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < size; ++i) value = value << 8 | bytes[at + i];
    return value;
}

void MemoryCard::Entry::set(std::size_t at, std::size_t size, std::uint32_t value) {
    for (std::size_t i = size; i-- > 0; value >>= 8) {
        bytes[at + i] = static_cast<std::uint8_t>(value);
    }
}

std::string MemoryCard::Entry::name() const {
    std::string text(bytes.begin() + kName, bytes.begin() + kTime);
    text.resize(std::min(text.find('\0'), text.size()));
    return text;
}

MemoryCard::MemoryCard(fs::path folder) : folder_(std::move(folder)) {
    std::error_code error;
    std::vector<fs::path> paths;
    for (fs::directory_iterator it(folder_, error), end; !error && it != end; it.increment(error)) {
        if (it->path().extension() == ".gci") paths.push_back(it->path());
    }
    std::ranges::sort(paths);
    std::size_t next = 0;
    for (const fs::path& path : paths) {
        if (next == kMaxFiles) break;
        File file;
        std::ifstream in(path, std::ios::binary);
        in.read(reinterpret_cast<char*>(file.entry.bytes.data()), 64);
        const std::uint32_t blocks = file.entry.get(Entry::kLength, 2);
        if (!in || blocks == 0 || blocks > free_blocks()) continue;
        file.data.resize(std::size_t{blocks} * kBlockSize);
        in.read(reinterpret_cast<char*>(file.data.data()), static_cast<std::streamsize>(file.data.size()));
        // A file that is not whole is left alone, and out of the game's sight.
        if (!in || find(file.entry.name()) >= 0) continue;
        file.path = path;
        files_[next++] = std::move(file);
    }
}

const MemoryCard::File* MemoryCard::at(int file) const {
    if (file < 0 || static_cast<std::size_t>(file) >= kMaxFiles) return nullptr;
    const File& found = files_[static_cast<std::size_t>(file)];
    return found.data.empty() ? nullptr : &found;
}

const MemoryCard::Entry* MemoryCard::entry(int file) const {
    const File* found = at(file);
    return found ? &found->entry : nullptr;
}

int MemoryCard::find(std::string_view name) const {
    for (std::size_t i = 0; i < kMaxFiles; ++i) {
        if (!files_[i].data.empty() && files_[i].entry.name() == name) return static_cast<int>(i);
    }
    return kNoFile;
}

std::uint32_t MemoryCard::free_blocks() const {
    std::size_t used = 0;
    for (const File& file : files_) used += file.data.size() / kBlockSize;
    return kBlocks - static_cast<std::uint32_t>(std::min<std::size_t>(used, kBlocks));
}

std::uint32_t MemoryCard::free_files() const {
    return static_cast<std::uint32_t>(
        std::ranges::count_if(files_, [](const File& file) { return file.data.empty(); }));
}

int MemoryCard::create(std::string_view name, std::uint32_t size,
                       std::span<const std::uint8_t> game, std::uint32_t time) {
    if (size == 0 || size % kBlockSize != 0 || name.empty() || name.size() > 32) return kFatal;
    if (find(name) >= 0) return kExists;
    const auto free = std::ranges::find_if(files_, [](const File& f) { return f.data.empty(); });
    if (free == files_.end()) return kNoEntry;
    if (size / kBlockSize > free_blocks()) return kNoSpace;

    File file;
    std::ranges::copy(game.first(std::min<std::size_t>(game.size(), 6)), file.entry.bytes.begin());
    file.entry.bytes[6] = 0xFF;
    std::ranges::copy(name, file.entry.bytes.begin() + Entry::kName);
    file.entry.set(Entry::kTime, 4, time);
    file.entry.set(Entry::kIconAddress, 4, 0xFFFFFFFF);
    file.entry.set(Entry::kPermission, 1, 4);  // it can be copied and moved
    file.entry.set(Entry::kFirstBlock, 2, 5);
    file.entry.set(Entry::kLength, 2, size / kBlockSize);
    file.entry.set(58, 2, 0xFFFF);
    file.entry.set(Entry::kComment, 4, 0xFFFFFFFF);
    file.data.assign(size, 0xFF);

    std::string text(file.entry.bytes.begin(), file.entry.bytes.begin() + 4);
    text += "-" + std::string(name);
    for (char& letter : text) {
        const auto code = static_cast<unsigned char>(letter);
        const bool special = std::string_view("<>:\"/\\|?*").find(letter) != std::string_view::npos;
        if (code < 32 || code > 126 || special) letter = '_';
    }
    file.path = folder_ / (text + ".gci");
    if (const Result result = save(file); result != kReady) return result;
    *free = std::move(file);
    return static_cast<int>(free - files_.begin());
}

MemoryCard::Result MemoryCard::remove(int file) {
    const File* found = at(file);
    if (!found) return kNoFile;
    // To save again, the game deletes the old file first. If something goes wrong right after, the
    // player still has this copy.
    std::error_code error;
    fs::path backup = found->path;
    backup.replace_extension(".bak");
    fs::rename(found->path, backup, error);
    if (error && fs::exists(found->path)) return kIoError;
    files_[static_cast<std::size_t>(file)] = {};
    return kReady;
}

MemoryCard::Result MemoryCard::read(int file, std::uint32_t offset,
                                    std::span<std::uint8_t> out) const {
    const File* found = at(file);
    if (!found) return kNoFile;
    if (offset > found->data.size() || out.size() > found->data.size() - offset) return kLimit;
    std::ranges::copy(std::span(found->data).subspan(offset, out.size()), out.begin());
    return kReady;
}

MemoryCard::Result MemoryCard::write(int file, std::uint32_t offset,
                                     std::span<const std::uint8_t> in) {
    if (!at(file)) return kNoFile;
    File& found = files_[static_cast<std::size_t>(file)];
    if (offset > found.data.size() || in.size() > found.data.size() - offset) return kLimit;
    std::ranges::copy(in, found.data.begin() + offset);
    return save(found);
}

MemoryCard::Result MemoryCard::set_entry(int file, const Entry& entry) {
    if (!at(file)) return kNoFile;
    File& found = files_[static_cast<std::size_t>(file)];
    found.entry = entry;
    return save(found);
}

// Writes a new file and then puts it in place of the old one, so that there is always a whole one.
MemoryCard::Result MemoryCard::save(const File& file) const {
    std::error_code error;
    fs::create_directories(folder_, error);
    fs::path fresh = file.path;
    fresh.replace_extension(".new");
    {
        std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(file.entry.bytes.data()), 64);
        out.write(reinterpret_cast<const char*>(file.data.data()),
                  static_cast<std::streamsize>(file.data.size()));
        out.flush();
        if (!out) return kIoError;
    }
    fs::rename(fresh, file.path, error);
    return error ? kIoError : kReady;
}

}  // namespace purple
