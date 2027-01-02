#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace purple {

// What Discord shows that somebody is doing, in UTF-8.
struct Activity {
    std::string what, more;  // two lines. An empty one is not shown
    std::int64_t since = 0;  // seconds since 1970: it shows how long ago that was

    bool operator==(const Activity&) const = default;
};

// Discord listens to the programs of the same PC. Each message has a kind, a size and a text in JSON.
enum class MessageKind : std::uint32_t { Hello, Normal, Close, Ping, Pong };
struct MessageHead {
    MessageKind kind{};
    std::uint32_t size = 0;
};
constexpr std::uint32_t kLargestMessage = 64 * 1024;

std::string make_message(MessageKind kind, std::string_view json);
// The first thing to say, with the number that Discord gave to this application.
std::string hello(std::string_view application);
std::string show_activity(const Activity& activity, std::uint32_t process, std::uint32_t number);

// A text between quotes, as JSON wants it.
std::string quoted(std::string_view text);

}  // namespace purple
