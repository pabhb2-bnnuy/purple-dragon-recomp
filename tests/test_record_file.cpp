#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "check.h"
#include "core/record_file.h"

using namespace purple;

namespace {

const std::filesystem::path kPath = std::filesystem::temp_directory_path() / "purple_test_record_file.bin";
const std::vector<std::uint8_t> kFirst{1, 2, 3}, kSecond(5000, 7);

void write_two() {
    std::filesystem::remove(kPath);
    RecordFile file(kPath, 1);
    CHECK(file.take().empty());
    file.add(4, kFirst);
    file.add(5, kSecond);
}

void test_keeps_what_is_added() {
    write_two();
    {
        RecordFile file(kPath, 1);
        const auto records = file.take();
        CHECK(records.size() == 2);
        CHECK(records[0].kind == 4 && records[0].bytes == kFirst);
        CHECK(records[1].kind == 5 && records[1].bytes == kSecond);
        file.add(6, {});
    }
    CHECK(RecordFile(kPath, 1).take().size() == 3);
}

void test_another_version_starts_again() {
    write_two();
    CHECK(RecordFile(kPath, 2).take().empty());
    CHECK(RecordFile(kPath, 1).take().empty());
}

void test_damage_loses_only_what_comes_after() {
    write_two();
    std::filesystem::resize_file(kPath, std::filesystem::file_size(kPath) - 1);  // the PC was turned off
    {
        RecordFile file(kPath, 1);
        CHECK(file.take().size() == 1);
        file.add(5, kSecond);
    }
    CHECK(RecordFile(kPath, 1).take().size() == 2);
    {
        std::fstream file(kPath, std::ios::binary | std::ios::in | std::ios::out);
        file.seekp(8 + 16);  // in the first one
        file.put(99);
    }
    CHECK(RecordFile(kPath, 1).take().empty());
    std::ofstream(kPath, std::ios::binary | std::ios::trunc) << "abc";
    CHECK(RecordFile(kPath, 1).take().empty());
}

void test_works_without_a_file() {
    RecordFile file({}, 1);
    file.add(1, kFirst);
    CHECK(file.take().empty());
}

}  // namespace

int main() {
    test_keeps_what_is_added();
    test_another_version_starts_again();
    test_damage_loses_only_what_comes_after();
    test_works_without_a_file();
    std::filesystem::remove(kPath);
    return check::finish();
}
