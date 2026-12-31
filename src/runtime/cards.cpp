// The console's memory card library. The first slot has a card, which is a folder on the PC, and
// the second one is empty. Everything is done at once, and the game learns about it as usual: from
// a callback, or by asking for the last result.
#include <algorithm>

#include "runtime/console.h"

namespace purple {
namespace {

using Entry = MemoryCard::Entry;

// Fields of the console's CARDFileInfo and CARDStat.
enum : std::uint32_t { kInfoSlot = 0, kInfoFile = 4, kInfoOffset = 8, kInfoLength = 12, kInfoBlock = 16 };
enum : std::uint32_t {
    kStatName = 0,
    kStatLength = 0x20,
    kStatTime = 0x24,
    kStatGame = 0x28,
    kStatBannerFormat = 0x2E,
    kStatIconAddress = 0x30,
    kStatIconFormat = 0x34,
    kStatIconSpeed = 0x36,
    kStatComment = 0x38,
    kStatBanner = 0x3C,
    kStatBannerColours = 0x40,
    kStatIcons = 0x44,
    kStatIconColours = 0x64,
    kStatData = 0x68,
};

MemoryCard* card_in(std::uint32_t slot) { return slot == 0 ? Console::current().card.get() : nullptr; }

void finish(Cpu* c, std::uint32_t slot, std::int32_t result, std::uint32_t callback = 0) {
    const auto value = static_cast<std::uint32_t>(result);
    if (slot < 2) Console::current().card_results[slot] = value;
    Console::current().interrupt(callback, {slot, value});
    c->r[3] = value;
}

std::uint32_t seconds_now() {
    return static_cast<std::uint32_t>(Console::current().ticks() / Console::kTicksPerSecond);
}

void describe_open(Cpu* c, std::uint32_t info, std::uint32_t slot, int file) {
    store32(c, info + kInfoSlot, slot);
    store32(c, info + kInfoFile, static_cast<std::uint32_t>(file));
    store32(c, info + kInfoOffset, 0);
    store32(c, info + kInfoLength, 0);
    store16(c, info + kInfoBlock, 5);
}

// Where the pictures of a saved game are: a banner and up to eight icons, one after another.
void describe_pictures(Cpu* c, const Entry& entry, std::uint32_t stat) {
    constexpr std::uint32_t kNone = 0xFFFFFFFF, kColours = 512;
    enum { kWithPalette = 1, kDirect = 2 };
    std::uint32_t at = entry.get(Entry::kIconAddress, 4);
    const bool any = at != kNone;
    if (!any) {
        at = 0;
        store8(c, stat + kStatBannerFormat, 0);
        store16(c, stat + kStatIconFormat, 0);
        store16(c, stat + kStatIconSpeed, 0);
    }
    const auto place = [&](std::uint32_t field, std::uint32_t format, std::uint32_t pixels) {
        const bool used = format == kWithPalette || format == kDirect;
        store32(c, stat + field, used ? at : kNone);
        if (used) at += format == kDirect ? pixels * 2 : pixels;
    };
    const std::uint32_t banner = any ? entry.get(Entry::kBannerFormat, 1) & 3 : 0;
    const std::uint32_t icons = any ? entry.get(Entry::kIconFormat, 2) : 0;
    place(kStatBanner, banner, 96 * 32);
    store32(c, stat + kStatBannerColours, banner == kWithPalette ? at : kNone);
    if (banner == kWithPalette) at += kColours;
    bool palette = false;
    for (std::uint32_t i = 0; i < 8; ++i) {
        const std::uint32_t format = icons >> i * 2 & 3;
        place(kStatIcons + i * 4, format, 32 * 32);
        palette |= format == kWithPalette;
    }
    store32(c, stat + kStatIconColours, palette ? at : kNone);
    if (palette) at += kColours;
    store32(c, stat + kStatData, at);
}

void get_status(Cpu* c) {
    const std::uint32_t slot = c->r[3], stat = c->r[5];
    MemoryCard* card = card_in(slot);
    if (!card) return finish(c, slot, MemoryCard::kNoCard);
    const Entry* entry = card->entry(static_cast<int>(c->r[4]));
    if (!entry) return finish(c, slot, MemoryCard::kNoFile);
    for (std::uint32_t i = 0; i < 32; ++i) store8(c, stat + kStatName + i, entry->bytes[Entry::kName + i]);
    for (std::uint32_t i = 0; i < 6; ++i) store8(c, stat + kStatGame + i, entry->bytes[i]);
    store32(c, stat + kStatLength, entry->get(Entry::kLength, 2) * MemoryCard::kBlockSize);
    store32(c, stat + kStatTime, entry->get(Entry::kTime, 4));
    store8(c, stat + kStatBannerFormat, entry->get(Entry::kBannerFormat, 1));
    store32(c, stat + kStatIconAddress, entry->get(Entry::kIconAddress, 4));
    store16(c, stat + kStatIconFormat, entry->get(Entry::kIconFormat, 2));
    store16(c, stat + kStatIconSpeed, entry->get(Entry::kIconSpeed, 2));
    store32(c, stat + kStatComment, entry->get(Entry::kComment, 4));
    describe_pictures(c, *entry, stat);
    finish(c, slot, MemoryCard::kReady);
}

void set_status(Cpu* c) {
    const std::uint32_t slot = c->r[3], stat = c->r[5], callback = c->r[6];
    const int file = static_cast<int>(c->r[4]);
    MemoryCard* card = card_in(slot);
    if (!card) return finish(c, slot, MemoryCard::kNoCard);
    if (!card->entry(file)) return finish(c, slot, MemoryCard::kNoFile);
    Entry entry = *card->entry(file);
    entry.set(Entry::kBannerFormat, 1, load8(c, stat + kStatBannerFormat));
    entry.set(Entry::kIconAddress, 4, load32(c, stat + kStatIconAddress));
    entry.set(Entry::kIconFormat, 2, load16(c, stat + kStatIconFormat));
    entry.set(Entry::kIconSpeed, 2, load16(c, stat + kStatIconSpeed));
    entry.set(Entry::kComment, 4, load32(c, stat + kStatComment));
    entry.set(Entry::kTime, 4, seconds_now());
    describe_pictures(c, entry, stat);
    finish(c, slot, card->set_entry(file, entry), callback);
}

void open(Cpu* c) {
    const std::uint32_t slot = c->r[3], info = c->r[5];
    MemoryCard* card = card_in(slot);
    if (!card) return finish(c, slot, MemoryCard::kNoCard);
    const int file = card->find(read_text(c->r[4]));
    if (file >= 0) describe_open(c, info, slot, file);
    finish(c, slot, std::min(file, 0));
}

void create(Cpu* c) {
    const std::uint32_t slot = c->r[3], info = c->r[6], callback = c->r[7];
    MemoryCard* card = card_in(slot);
    if (!card) return finish(c, slot, MemoryCard::kNoCard);
    const int file = card->create(read_text(c->r[4]), c->r[5], Machine::current().bytes(0x80000000, 6),
                                  seconds_now());
    if (file >= 0) describe_open(c, info, slot, file);
    finish(c, slot, std::min(file, 0), callback);
}

void remove(Cpu* c) {
    const std::uint32_t slot = c->r[3], callback = c->r[5];
    MemoryCard* card = card_in(slot);
    if (!card) return finish(c, slot, MemoryCard::kNoCard);
    finish(c, slot, card->remove(card->find(read_text(c->r[4]))), callback);
}

template <bool kWrite>
void transfer(Cpu* c) {
    const std::uint32_t info = c->r[3], offset = c->r[6], callback = c->r[7];
    const std::uint32_t slot = load32(c, info + kInfoSlot);
    const auto bytes = Machine::current().bytes(c->r[4], c->r[5]);
    if (bytes.size() != c->r[5]) bad_address(c, c->r[4]);
    MemoryCard* card = card_in(slot);
    if (!card) return finish(c, slot, MemoryCard::kNoCard);
    const int file = static_cast<int>(load32(c, info + kInfoFile));
    finish(c, slot, kWrite ? card->write(file, offset, bytes) : card->read(file, offset, bytes),
           callback);
}

// For what always goes well if there is a card.
template <int kCallback>
void succeed(Cpu* c) {
    const std::uint32_t slot = c->r[3], callback = kCallback ? c->r[kCallback] : 0;
    finish(c, slot, card_in(slot) ? MemoryCard::kReady : MemoryCard::kNoCard, callback);
}

}  // namespace

void install_cards(Console& console) {
    Machine& m = console.machine();
    m.replace("CARDInit", nothing);
    m.replace("CARDGetResultCode", [](Cpu* c) {
        c->r[3] = c->r[3] < 2 ? Console::current().card_results[c->r[3]]
                              : static_cast<std::uint32_t>(MemoryCard::kFatal);
    });
    m.replace("CARDProbeEx", [](Cpu* c) {
        const std::uint32_t slot = c->r[3], size = c->r[4], block = c->r[5];
        if (!card_in(slot)) return finish(c, slot, MemoryCard::kNoCard);
        if (size) store32(c, size, 16);  // megabits
        if (block) store32(c, block, MemoryCard::kBlockSize);
        finish(c, slot, MemoryCard::kReady);
    });
    m.replace("CARDMountAsync", succeed<6>);
    m.replace("CARDUnmount", succeed<0>);
    m.replace("CARDCheckAsync", succeed<4>);
    // Our card is never damaged, so formatting it would only lose the player's saved games.
    m.replace("CARDFormatAsync", succeed<4>);
    m.replace("CARDFreeBlocks", [](Cpu* c) {
        const std::uint32_t slot = c->r[3], bytes = c->r[4], files = c->r[5];
        const MemoryCard* card = card_in(slot);
        if (!card) return finish(c, slot, MemoryCard::kNoCard);
        if (bytes) store32(c, bytes, card->free_blocks() * MemoryCard::kBlockSize);
        if (files) store32(c, files, card->free_files());
        finish(c, slot, MemoryCard::kReady);
    });
    m.replace("CARDOpen", open);
    m.replace("CARDClose", [](Cpu* c) {
        store32(c, c->r[3] + kInfoSlot, 0xFFFFFFFF);
        c->r[3] = 0;
    });
    m.replace("CARDCreateAsync", create);
    m.replace("CARDDeleteAsync", remove);
    m.replace("CARDReadAsync", transfer<false>);
    m.replace("CARDWriteAsync", transfer<true>);
    m.replace("CARDGetStatus", get_status);
    m.replace("CARDSetStatusAsync", set_status);
}

}  // namespace purple
