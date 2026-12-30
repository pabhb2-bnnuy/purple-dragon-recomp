// All input here is made up in memory: the tests need no game files.
#include <string>
#include <utility>

#include "check.h"
#include "formats/ciso.h"
#include "formats/crc32.h"
#include "formats/gamecube_disc.h"
#include "formats/rkv.h"
#include "formats/safe_path.h"

using namespace ember;
using Bytes = std::vector<std::uint8_t>;

namespace {

Bytes bytes(const std::string& s) { return {s.begin(), s.end()}; }

void put_le(Bytes& b, std::size_t at, std::uint32_t v) {
    for (std::size_t i = 0; i < 4; ++i) b[at + i] = static_cast<std::uint8_t>(v >> (8 * i));
}

void put_be(Bytes& b, std::size_t at, std::uint32_t v) {
    for (std::size_t i = 0; i < 4; ++i) b[at + i] = static_cast<std::uint8_t>(v >> (24 - 8 * i));
}

void put(Bytes& b, std::size_t at, const std::string& s) {
    std::copy(s.begin(), s.end(), b.begin() + static_cast<std::ptrdiff_t>(at));
}

SourcePtr memory(Bytes b) { return std::make_shared<MemorySource>(std::move(b)); }

Bytes make_rkv() {
    Bytes b(0x120);
    put(b, 0, "RKV2");
    put_le(b, 0x04, 2);
    put_le(b, 0x08, 13);
    put_le(b, 0x14, 0x80);
    // name, unused, size, offset, crc
    put_le(b, 0x80, 1);
    put_le(b, 0x88, 5);
    put_le(b, 0x8C, 0x100);
    put_le(b, 0x90, crc32(bytes("hello")));
    put_le(b, 0x94, 7);
    put_le(b, 0x9C, 3);
    put_le(b, 0xA0, 0x110);
    put_le(b, 0xA4, crc32(bytes("abc")));
    put(b, 0xA8, std::string("\0A.tex\0b.mdl\0", 13));
    put(b, 0x100, "hello");
    put(b, 0x110, "abc");
    return b;
}

Bytes make_disc() {
    Bytes b(0x1000);
    put(b, 0, "TEST01");
    b[7] = 2;
    put_be(b, 0x1C, 0xC2339F3D);
    put(b, 0x20, "made up");
    put_be(b, 0x424, 0x500);
    put_be(b, 0x428, 0x60);
    const std::size_t t = 0x500;
    put_be(b, t, 0x01000000);  // root, 5 entries
    put_be(b, t + 8, 5);
    put_be(b, t + 12, 0x01000000);  // dir/, holds entry 2 only
    put_be(b, t + 20, 3);
    put_be(b, t + 24, 4);  // dir/in
    put_be(b, t + 28, 0x800);
    put_be(b, t + 32, 4);
    put_be(b, t + 36, 0x01000007);  // empty/
    put_be(b, t + 44, 4);
    put_be(b, t + 48, 13);  // out
    put_be(b, t + 52, 0x900);
    put_be(b, t + 56, 3);
    put(b, t + 60, std::string("dir\0in\0empty\0out\0", 17));
    put(b, 0x800, "deep");
    put(b, 0x900, "top");
    return b;
}

void test_crc32() {
    CHECK(crc32(bytes("123456789")) == 0xCBF43926u);
    CHECK(crc32(bytes("56789"), crc32(bytes("1234"))) == 0xCBF43926u);
    CHECK(crc32({}) == 0);
}

void test_bounds() {
    const auto source = memory(bytes("0123456789"));
    CHECK(source->read(8, 2) == bytes("89"));
    CHECK(source->read(10, 0).empty());
    CHECK_THROWS(source->read(9, 2), FormatError);
    CHECK_THROWS(source->read(~0ull, 1), FormatError);
    CHECK(SliceSource(source, 2, 3).read(1, 2) == bytes("34"));
    CHECK_THROWS(SliceSource(source, 2, 3).read(1, 3), FormatError);
    CHECK_THROWS(SliceSource(source, 5, 6), FormatError);
}

void test_ciso() {
    // Three blocks of 4 bytes; the middle one is not stored.
    Bytes b(0x8000 + 8);
    put(b, 0, "CISO");
    put_le(b, 4, 4);
    b[8] = 1;
    b[10] = 1;
    put(b, 0x8000, "abcdijkl");
    const CisoSource source(memory(b));
    CHECK(source.size() == 12);
    CHECK(source.read(0, 12) == bytes(std::string("abcd\0\0\0\0ijkl", 12)));
    CHECK(source.read(3, 6) == bytes(std::string("d\0\0\0\0i", 6)));
    CHECK_THROWS(source.read(11, 2), FormatError);

    put_le(b, 4, 0);
    CHECK_THROWS(CisoSource(memory(b)), FormatError);
    CHECK_THROWS(CisoSource(memory(bytes("CISO"))), FormatError);
}

void test_disc() {
    const GameCubeDisc disc(memory(make_disc()));
    CHECK(disc.game_id() == "TEST01");
    CHECK(disc.revision() == 2);
    CHECK(disc.title() == "made up");
    CHECK(disc.files().size() == 2);
    const DiscFile* in = disc.find("DIR/IN");
    const DiscFile* out = disc.find("out");
    CHECK(in != nullptr && out != nullptr);
    if (in && out) {
        CHECK(in->path == "dir/in");
        CHECK(disc.open(*in)->read(0, 4) == bytes("deep"));
        CHECK(disc.open(*out)->read(0, 3) == bytes("top"));
    }
    CHECK(disc.find("in") == nullptr);

    auto damaged = make_disc();
    put_be(damaged, 0x500 + 20, 99);  // directory runs past the table
    CHECK_THROWS(GameCubeDisc(memory(damaged)), FormatError);
    damaged = make_disc();
    put_be(damaged, 0x508, 0xFFFFFFFF);
    CHECK_THROWS(GameCubeDisc(memory(damaged)), FormatError);
    CHECK_THROWS(GameCubeDisc(memory(Bytes(0x1000))), FormatError);
}

void test_rkv() {
    const RkvArchive archive(memory(make_rkv()));
    CHECK(archive.entries().size() == 2);
    const RkvEntry* entry = archive.find("a.TEX");
    CHECK(entry != nullptr);
    if (entry) {
        CHECK(entry->name == "A.tex");
        CHECK(archive.read(*entry) == bytes("hello"));
        CHECK(crc32(archive.read(*entry)) == entry->crc32);
    }
    CHECK(archive.find("missing") == nullptr);

    auto damaged = make_rkv();
    put_le(damaged, 0x04, 0xFFFFFFFF);  // absurd count
    CHECK_THROWS(RkvArchive(memory(damaged)), FormatError);
    damaged = make_rkv();
    put_le(damaged, 0x80, 500);  // name outside the table
    CHECK_THROWS(RkvArchive(memory(damaged)), FormatError);
    damaged = make_rkv();
    put_le(damaged, 0x8C, 0xFFFFFFFF);  // contents outside the archive
    CHECK_THROWS(RkvArchive(memory(damaged)), FormatError);
}

void test_safe_join() {
    const std::filesystem::path root("root");
    CHECK(safe_join(root, "a/b.tex") == root / "a" / "b.tex");
    CHECK(safe_join(root, "[_lastupdate_].tmp") == root / "[_lastupdate_].tmp");
    for (const char* name : {"", "..", "../x", "a/../../x", "/x", "a//b", "C:x", "a\\b", "nul",
                             "Con.txt", "com1", "x.", "x ", "a\nb"}) {
        CHECK_THROWS(safe_join(root, name), FormatError);
    }
}

void test_patterns() {
    CHECK(matches_pattern("*", ""));
    CHECK(matches_pattern("*.TEX", "a.b.tex"));
    CHECK(matches_pattern("a*b*c", "aXbXbc"));
    CHECK(matches_pattern("a?c", "abc"));
    CHECK(!matches_pattern("*.tex", "a.texx"));
    CHECK(!matches_pattern("a?c", "ac"));
    CHECK(!matches_pattern("", "a"));
}

}  // namespace

int main() {
    test_crc32();
    test_bounds();
    test_ciso();
    test_disc();
    test_rkv();
    test_safe_join();
    test_patterns();
    return check::finish();
}
