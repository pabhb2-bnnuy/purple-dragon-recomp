#include "formats/safe_path.h"

#include <array>
#include <string>

#include "formats/byte_source.h"
#include "formats/text.h"

namespace purple {
namespace {

bool is_safe_component(std::string_view part) {
    if (part.empty() || part.back() == '.' || part.back() == ' ') {
        return false;  // also covers "." and ".."
    }
    for (const char c : part) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x20 || u > 0x7E || std::string_view("<>:\"\\|?*").find(c) != std::string_view::npos) {
            return false;
        }
    }
    // Device names are special on Windows whatever the extension.
    const auto stem = part.substr(0, part.find('.'));
    for (const std::string_view device : std::array<std::string_view, 4>{"con", "prn", "aux", "nul"}) {
        if (equals_ignore_case(stem, device)) {
            return false;
        }
    }
    return !(stem.size() == 4 && stem[3] >= '0' && stem[3] <= '9' &&
             (equals_ignore_case(stem.substr(0, 3), "com") ||
              equals_ignore_case(stem.substr(0, 3), "lpt")));
}

}  // namespace

std::filesystem::path safe_join(const std::filesystem::path& folder, std::string_view name) {
    std::filesystem::path result = folder;
    std::string_view rest = name;
    while (true) {
        const auto slash = rest.find('/');
        const auto part = rest.substr(0, slash);
        if (!is_safe_component(part)) {
            throw FormatError("unsafe file name inside the image: '" + std::string(name) + "'");
        }
        result /= std::string(part);
        if (slash == std::string_view::npos) {
            return result;
        }
        rest.remove_prefix(slash + 1);
    }
}

bool matches_pattern(std::string_view pattern, std::string_view name) {
    std::size_t p = 0, n = 0;
    std::size_t star = std::string_view::npos, retry = 0;
    while (n < name.size()) {
        if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            retry = n;
        } else if (p < pattern.size() &&
                   (pattern[p] == '?' || ascii_lower(pattern[p]) == ascii_lower(name[n]))) {
            ++p;
            ++n;
        } else if (star != std::string_view::npos) {
            p = star + 1;
            n = ++retry;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') {
        ++p;
    }
    return p == pattern.size();
}

}  // namespace purple
