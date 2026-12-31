#pragma once

#include <map>
#include <string>
#include <string_view>

#include "runtime/machine.h"

namespace purple {

// Counts calls to the game's functions. What the game does more often with more frames, when it
// should not, shows up by comparing the counts at two frame rates.
class CallCounter {
public:
    // Counts the functions whose name has one of these texts in it, separated by "|". There is a
    // limit of 2048 functions; the rest are left out.
    CallCounter(Machine& machine, std::string_view texts);
    ~CallCounter();
    CallCounter(const CallCounter&) = delete;
    CallCounter& operator=(const CallCounter&) = delete;

    // By "function < where it was called from".
    [[nodiscard]] std::map<std::string, std::uint32_t> counts() const;

private:
    Machine& machine_;
};

}  // namespace purple
