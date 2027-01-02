#include "presence/discord_message.h"

#include <cstring>

namespace purple {
namespace {

// Discord refuses a line that is too short or too long. Never cuts a letter in two.
std::string line(std::string_view name, std::string_view text) {
    constexpr std::size_t kShortest = 2, kLongest = 128;
    if (text.size() < kShortest) return {};
    std::size_t size = text.size();
    if (size > kLongest) {
        size = kLongest;
        while ((static_cast<unsigned char>(text[size]) & 0xC0) == 0x80) --size;
    }
    return quoted(name) + ":" + quoted(text.substr(0, size)) + ",";
}

}  // namespace

std::string make_message(MessageKind kind, std::string_view json) {
    const MessageHead head{kind, static_cast<std::uint32_t>(json.size())};
    std::string out(sizeof head, '\0');
    std::memcpy(out.data(), &head, sizeof head);
    return out.append(json);
}

std::string hello(std::string_view application) {
    return make_message(MessageKind::Hello, R"({"v":1,"client_id":)" + quoted(application) + "}");
}

std::string show_activity(const Activity& activity, std::uint32_t process, std::uint32_t number) {
    return make_message(MessageKind::Normal,
                        R"({"cmd":"SET_ACTIVITY","args":{"pid":)" + std::to_string(process) + R"(,"activity":{)" +
                            line("details", activity.what) + line("state", activity.more) +
                            R"("timestamps":{"start":)" + std::to_string(activity.since) + R"(}}},"nonce":")" +
                            std::to_string(number) + R"("})");
}

std::string quoted(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') out += '\\';
        out += static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
    }
    return out + '"';
}

}  // namespace purple
