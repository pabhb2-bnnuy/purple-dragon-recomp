#include "presence/discord_link.h"

#include <cstring>
#include <utility>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace purple {

using Clock = std::chrono::steady_clock;

DiscordLink::DiscordLink(std::string application, std::string pipe, Pace pace)
    : application_(std::move(application)), pipe_(std::move(pipe)), pace_(pace), thread_([this] { work(); }) {}

DiscordLink::~DiscordLink() {
    {
        const std::scoped_lock lock(mutex_);
        ended_ = true;
    }
    changed_.notify_all();
#ifdef _WIN32
    // If Discord does not answer, it may be waiting for it.
    const HANDLE thread = thread_.native_handle();
    while (WaitForSingleObject(thread, 20) == WAIT_TIMEOUT) CancelSynchronousIo(thread);
#endif
    thread_.join();
}

void DiscordLink::show(const std::optional<Activity>& activity) {
    {
        const std::scoped_lock lock(mutex_);
        if (wanted_ == activity) return;
        wanted_ = activity;
    }
    changed_.notify_all();
}

DiscordLink::State DiscordLink::state() const {
    const std::scoped_lock lock(mutex_);
    return state_;
}

void DiscordLink::work() {
    constexpr std::chrono::milliseconds kListen{200};  // how often, while it is there
    std::optional<Activity> shown;
    Clock::time_point next_look{}, next_change{};
    std::uint32_t number = 0;
    std::unique_lock lock(mutex_);
    while (!ended_ && state_ != State::Refused) {
        if (!wanted_) {  // when we go, Discord forgets what we were doing
            disconnect();
            state_ = State::Apart;
            shown.reset();
            changed_.wait(lock, [this] { return ended_ || wanted_; });
            continue;
        }
        const Activity wanted = *wanted_;
        lock.unlock();
        if (!device_ && Clock::now() >= next_look) {
            next_look = Clock::now() + pace_.again;
            shown.reset();
            if (!connect()) disconnect();
        }
        if (device_ && !listen()) disconnect();
        if (is_ready_ && shown != wanted && Clock::now() >= next_change) {
#ifdef _WIN32
            const std::uint32_t process = GetCurrentProcessId();
#else
            const std::uint32_t process = 0;
#endif
            next_change = Clock::now() + pace_.between;
            if (send(show_activity(wanted, process, ++number))) shown = wanted;
            else disconnect();
        }
        lock.lock();
        if (state_ != State::Refused) state_ = is_ready_ ? State::Together : State::Apart;
        // What changes meanwhile can wait a moment too.
        changed_.wait_for(lock, kListen, [this] { return ended_; });
    }
    lock.unlock();
    disconnect();
}

#ifdef _WIN32
bool DiscordLink::connect() {
    for (char i = '0'; i <= '9'; ++i) {  // each Discord that is open has one
        const HANDLE device =
            CreateFileA((pipe_ + i).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (device == INVALID_HANDLE_VALUE) continue;
        device_ = device;
        return send(hello(application_));
    }
    return false;
}

void DiscordLink::disconnect() {
    if (device_) CloseHandle(device_);
    device_ = nullptr;
    is_ready_ = false;
}

bool DiscordLink::send(const std::string& message) {
    DWORD written = 0;
    return WriteFile(device_, message.data(), static_cast<DWORD>(message.size()), &written, nullptr) &&
           written == message.size();
}

bool DiscordLink::listen() {
    while (true) {
        MessageHead head;
        DWORD peeked = 0, waiting = 0, read = 0;
        if (!PeekNamedPipe(device_, &head, sizeof head, &peeked, &waiting, nullptr)) return false;
        if (peeked < sizeof head) return true;
        if (head.size > kLargestMessage) return false;
        if (waiting < sizeof head + head.size) return true;  // the rest is on its way
        std::string message(sizeof head + head.size, '\0');
        if (!ReadFile(device_, message.data(), static_cast<DWORD>(message.size()), &read, nullptr)) return false;
        if (read != message.size()) return false;
        const std::string_view json = std::string_view(message).substr(sizeof head);
        if (head.kind == MessageKind::Close) {
            if (is_ready_) return false;
            const std::scoped_lock lock(mutex_);
            state_ = State::Refused;
            return false;
        }
        if (head.kind == MessageKind::Ping && !send(make_message(MessageKind::Pong, json))) return false;
        if (head.kind == MessageKind::Normal) is_ready_ = true;  // its answer to our hello
    }
}
#else
bool DiscordLink::connect() { return false; }
void DiscordLink::disconnect() {}
bool DiscordLink::send(const std::string&) { return false; }
bool DiscordLink::listen() { return false; }
#endif

}  // namespace purple
