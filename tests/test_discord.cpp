// What we say to Discord, to a pretended one that listens in this same program.
#include <chrono>
#include <optional>
#include <string>
#include <thread>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "check.h"
#include "presence/discord_link.h"

using namespace purple;
using namespace std::chrono_literals;

namespace {

const std::string kPipe = R"(\\.\pipe\purple-test-)" + std::to_string(GetCurrentProcessId()) + "-";
constexpr DiscordLink::Pace kFast{50ms, 50ms};

class Pretended {
public:
    Pretended()
        : device_(CreateNamedPipeA((kPipe + "3").c_str(), PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_WAIT, 1, 65536,
                                   65536, 0, nullptr)) {}
    ~Pretended() { CloseHandle(device_); }
    void wait() { CHECK(ConnectNamedPipe(device_, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED); }
    void say(MessageKind kind, const std::string& json) {
        const std::string message = make_message(kind, json);
        DWORD written = 0;
        CHECK(WriteFile(device_, message.data(), static_cast<DWORD>(message.size()), &written, nullptr));
    }
    std::pair<MessageKind, std::string> hear() {
        MessageHead head;
        DWORD read = 0;
        if (!ReadFile(device_, &head, sizeof head, &read, nullptr)) return {MessageKind::Close, "nobody"};
        std::string json(head.size, '\0');
        if (!ReadFile(device_, json.data(), head.size, &read, nullptr)) return {MessageKind::Close, "nobody"};
        return {head.kind, json};
    }

private:
    HANDLE device_;
};

bool has(const std::string& text, std::string_view part) { return text.find(part) != text.npos; }

bool becomes(const DiscordLink& link, DiscordLink::State state) {
    for (int i = 0; i < 300 && link.state() != state; ++i) std::this_thread::sleep_for(10ms);
    return link.state() == state;
}

void test_messages() {
    CHECK(quoted("Dante's \"Freezer\"\\\n") == R"("Dante's \"Freezer\"\\ ")");
    const std::string message = show_activity({"Swamp", "", 1234}, 77, 5);
    CHECK(message.substr(8) ==
          R"({"cmd":"SET_ACTIVITY","args":{"pid":77,"activity":{"details":"Swamp","timestamps":{"start":1234}}},"nonce":"5"})");
    CHECK(static_cast<unsigned char>(message[0]) == 1 && static_cast<unsigned char>(message[4]) == message.size() - 8);
    // 128 bytes at most, without half a letter at the end.
    std::string longest = "a";
    for (int i = 0; i < 100; ++i) longest += "\xC3\xB1";
    CHECK(has(show_activity({longest, "", 0}, 1, 1), "\"" + longest.substr(0, 127) + "\""));
}

void test_conversation() {
    Pretended discord;
    DiscordLink link("42", kPipe, kFast);
    link.show(Activity{"Swamp", "Exploring", 1});
    discord.wait();
    const auto [kind, first] = discord.hear();
    CHECK(kind == MessageKind::Hello && first == R"({"v":1,"client_id":"42"})");
    discord.say(MessageKind::Normal, R"({"cmd":"DISPATCH","evt":"READY"})");
    CHECK(has(discord.hear().second, "Swamp"));
    CHECK(becomes(link, DiscordLink::State::Together));
    discord.say(MessageKind::Ping, R"({"n":9})");
    const auto pong = discord.hear();
    CHECK(pong.first == MessageKind::Pong && pong.second == R"({"n":9})");
    link.show(Activity{"Tall Plains", "Exploring", 1});
    CHECK(has(discord.hear().second, "Tall Plains"));
    link.show(std::nullopt);
    CHECK(discord.hear().second == "nobody");
    CHECK(becomes(link, DiscordLink::State::Apart));
}

void test_it_comes_back() {
    DiscordLink link("42", kPipe, kFast);
    link.show(Activity{"Swamp", "", 1});
    for (int i = 0; i < 2; ++i) {  // opened after the game, closed, and opened again
        std::this_thread::sleep_for(100ms);
        Pretended discord;
        discord.wait();
        CHECK(discord.hear().first == MessageKind::Hello);
        discord.say(MessageKind::Normal, "{}");
        CHECK(has(discord.hear().second, "Swamp"));
    }
}

void test_refused() {
    Pretended discord;
    DiscordLink link("0", kPipe, kFast);
    link.show(Activity{"Swamp", "", 1});
    discord.wait();
    discord.hear();
    discord.say(MessageKind::Close, R"({"code":4000,"message":"Invalid Client ID"})");
    CHECK(becomes(link, DiscordLink::State::Refused));
}

// The game can be closed at any moment, whatever Discord does.
void test_silence() {
    Pretended discord;
    const auto before = std::chrono::steady_clock::now();
    {
        DiscordLink link("42", kPipe, kFast);
        link.show(Activity{"Swamp", "", 1});
        discord.wait();
    }
    CHECK(std::chrono::steady_clock::now() - before < 2s);
}

}  // namespace

int main() {
    test_messages();
    test_conversation();
    test_it_comes_back();
    test_refused();
    test_silence();
    return check::finish();
}
