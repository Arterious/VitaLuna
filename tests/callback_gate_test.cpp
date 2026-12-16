#include "callback_gate.h"
#include <atomic>
#include <cassert>
#include <future>
#include <thread>
#include <chrono>
int main() {
    using namespace std::chrono_literals;
    for (int i=0; i<100; ++i) {
        vl::CallbackGate gate;
        std::promise<void> entered, release;
        auto released = release.get_future();
        auto worker = std::async(std::launch::async, [&] {
            vl::CallbackGate::Lease lease(gate);
            assert(lease);
            entered.set_value();
            released.wait();
        });
        entered.get_future().wait();
        auto shutdown = std::async(std::launch::async, [&] { gate.stopAndWait(); });
        assert(shutdown.wait_for(2ms) == std::future_status::timeout);
        release.set_value();
        worker.get();
        shutdown.get();
        vl::CallbackGate::Lease late(gate);
        assert(!late);
        gate.stopAndWait();
    }
}
