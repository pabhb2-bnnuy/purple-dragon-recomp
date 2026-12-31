#pragma once

#include <filesystem>
#include <functional>
#include <string>

#include "core/settings.h"

namespace purple {

// The player's settings, and the file where they stay for the next time.
class SettingsFile {
public:
    // Reads it, if there is one.
    explicit SettingsFile(std::filesystem::path path);

    // Those of this run.
    [[nodiscard]] const Settings& now() const { return now_; }
    void change(const std::function<void(Settings&)>& how);
    // Only until the program ends.
    void change_for_now(const std::function<void(Settings&)>& how) { how(now_); }

    // Writes the file, if something has changed. If it cannot, it says so and the game goes on.
    void save();

private:
    std::filesystem::path path_;
    Settings now_, kept_, written_;
    bool has_file_ = false;
};

}  // namespace purple
