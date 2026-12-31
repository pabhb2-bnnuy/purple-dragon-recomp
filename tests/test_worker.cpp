#include <atomic>
#include <chrono>
#include <stdexcept>
#include <thread>
#include <vector>

#include "check.h"
#include "core/worker.h"

using namespace purple;

namespace {

void test_order() {
    Worker worker;
    std::vector<int> done;
    for (int i = 0; i < 100; ++i) worker.add([&done, i] { done.push_back(i); });
    worker.finish();
    CHECK(done.size() == 100);
    for (int i = 0; i < 100; ++i) CHECK(done[static_cast<std::size_t>(i)] == i);
    worker.finish();  // with nothing to do
}

void test_errors() {
    Worker worker;
    worker.add([] { throw std::runtime_error("first"); });
    CHECK_THROWS(worker.finish(), std::runtime_error);
}

void test_stop_forgets_the_rest() {
    Worker worker;
    std::atomic<bool> started = false;
    std::atomic<int> done = 0;
    worker.add([&] {
        started = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        ++done;
    });
    for (int i = 0; i < 10; ++i) worker.add([&] { ++done; });
    while (!started) std::this_thread::yield();
    worker.stop();
    CHECK(done == 1);
}

}  // namespace

int main() {
    test_order();
    test_errors();
    test_stop_forgets_the_rest();
    return check::finish();
}
