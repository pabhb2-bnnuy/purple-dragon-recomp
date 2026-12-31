#include "app/settings_file.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

namespace purple {

SettingsFile::SettingsFile(std::filesystem::path path) : path_(std::move(path)) {
    std::ifstream file(path_, std::ios::binary);
    has_file_ = file.is_open();
    const std::string text{std::istreambuf_iterator<char>(file), {}};
    now_ = kept_ = written_ = read_settings(text);
}

void SettingsFile::change(const std::function<void(Settings&)>& how) {
    how(now_);
    how(kept_);
}

void SettingsFile::save() {
    if (has_file_ && kept_ == written_) return;
    // If it does not work, it will not next time either.
    has_file_ = true;
    written_ = kept_;
    std::error_code ignored;
    std::filesystem::create_directories(path_.parent_path(), ignored);
    std::ofstream file(path_, std::ios::binary | std::ios::trunc);
    file << write_settings(kept_);
    file.close();
    if (!file) std::fprintf(stderr, "cannot write the settings in %s\n", path_.string().c_str());
}

}  // namespace purple
