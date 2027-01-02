#pragma once

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "presence/discord_message.h"

namespace purple {

// Tells the Discord of this PC what the player is doing, if it is open, in a thread of its own: the game never waits for
// it. It may also be opened or closed later.
class DiscordLink {
public:
    struct Pace {
        std::chrono::milliseconds between{4000};  // two changes: Discord takes five in 20 seconds
        std::chrono::milliseconds again{15000};   // before looking for it again
    };
    enum class State {
        Apart,
        Together,
        Refused,  // Discord does not know the application. It is not asked again
    };

    explicit DiscordLink(std::string application) : DiscordLink(std::move(application), kPipe, Pace{}) {}
    // For tests, with another place where somebody listens.
    DiscordLink(std::string application, std::string pipe, Pace pace);
    ~DiscordLink();
    DiscordLink(const DiscordLink&) = delete;
    DiscordLink& operator=(const DiscordLink&) = delete;

    // Nothing if it has to show nothing. It can be called as often as one likes.
    void show(const std::optional<Activity>& activity);
    [[nodiscard]] State state() const;

private:
    static constexpr const char* kPipe = R"(\\.\pipe\discord-ipc-)";

    void work();
    bool connect();
    void disconnect();
    bool send(const std::string& message);
    bool listen();  // to all that it has said. False if it is over

    const std::string application_, pipe_;
    const Pace pace_;
    void* device_ = nullptr;  // only for the thread
    bool is_ready_ = false;
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::optional<Activity> wanted_;
    State state_ = State::Apart;
    bool ended_ = false;
    std::thread thread_;  // the last one, so that it starts when the rest is ready
};

}  // namespace purple
