#pragma once

#include <chrono>
#include <string>

namespace purple {

// Notes something that may hold up a frame, from when it is made until it goes away:
//
//     const SlowNote note("reading the disc");
//
// `--times` prints what there was in each slow frame. It is for things that happen now and then,
// not many times in a frame.
class SlowNote {
public:
    explicit SlowNote(const char* what) : what_(what) {}
    ~SlowNote();
    SlowNote(const SlowNote&) = delete;
    SlowNote& operator=(const SlowNote&) = delete;

    // What there was since the last time, in any thread: "reading the disc 3.1 ms, ...".
    static std::string take();

private:
    const char* what_;
    std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
};

}  // namespace purple
