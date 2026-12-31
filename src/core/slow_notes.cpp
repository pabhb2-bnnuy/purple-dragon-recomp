#include "core/slow_notes.h"

#include <array>
#include <cstdio>
#include <map>
#include <mutex>
#include <string_view>

namespace purple {
namespace {

struct Total {
    int times = 0;
    double ms = 0;
};

std::mutex g_mutex;
std::map<std::string_view, Total> g_totals;

}  // namespace

SlowNote::~SlowNote() {
    const std::chrono::duration<double, std::milli> ms = std::chrono::steady_clock::now() - start_;
    if (ms.count() < 0.2) return;
    const std::scoped_lock lock(g_mutex);
    Total& total = g_totals[what_];
    ++total.times;
    total.ms += ms.count();
}

std::string SlowNote::take() {
    const std::scoped_lock lock(g_mutex);
    std::string text;
    for (const auto& [what, total] : g_totals) {
        std::array<char, 100> part{};
        std::snprintf(part.data(), part.size(), "%s%.*s %.1f ms", text.empty() ? "" : ", ",
                      static_cast<int>(what.size()), what.data(), total.ms);
        text += part.data();
        if (total.times > 1) text += " (" + std::to_string(total.times) + " times)";
    }
    g_totals.clear();
    return text;
}

}  // namespace purple
