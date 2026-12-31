#include "app/call_counter.h"

#include <algorithm>
#include <array>
#include <unordered_map>
#include <utility>
#include <vector>

namespace purple {
namespace {

constexpr std::size_t kLimit = 2048;

struct Counted {
    std::string name;
    Function function = nullptr, original = nullptr;
    std::unordered_map<std::uint32_t, std::uint32_t> calls;  // by where they came from
};
std::vector<Counted> g_counted;

// The game's code can only call plain functions, so each one counted needs its own.
template <std::size_t kIndex>
void count(Cpu* c) {
    Counted& counted = g_counted[kIndex];
    ++counted.calls[c->lr];
    counted.original(c);
}

template <std::size_t... kIndexes>
constexpr auto make_counters(std::index_sequence<kIndexes...>) {
    return std::array<Function, sizeof...(kIndexes)>{&count<kIndexes>...};
}
constexpr auto kCounters = make_counters(std::make_index_sequence<kLimit>{});

}  // namespace

CallCounter::CallCounter(Machine& machine, std::string_view texts) : machine_(machine) {
    g_counted.clear();
    for (const std::string& name : machine.function_names()) {
        bool wanted = false;
        for (std::string_view rest = texts; !rest.empty() && !wanted;) {
            const std::string_view text = rest.substr(0, rest.find('|'));
            rest.remove_prefix(std::min(rest.size(), text.size() + 1));
            wanted = !text.empty() && name.find(text) != name.npos;
        }
        if (!wanted || g_counted.size() == kLimit) continue;
        if (const Function original = machine.running(name)) {
            g_counted.push_back({name, kCounters[g_counted.size()], original});
        }
    }
    for (const Counted& counted : g_counted) machine_.replace(counted.name, counted.function);
}

CallCounter::~CallCounter() {
    for (const Counted& counted : g_counted) machine_.replace(counted.name, counted.original);
}

std::map<std::string, std::uint32_t> CallCounter::counts() const {
    std::map<std::string, std::uint32_t> counts;
    for (const Counted& counted : g_counted) {
        for (const auto& [from, calls] : counted.calls) {
            counts[counted.name + " < " + machine_.describe(from)] = calls;
        }
    }
    return counts;
}

}  // namespace purple
