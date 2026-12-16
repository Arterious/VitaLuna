#pragma once
#include <condition_variable>
#include <mutex>

namespace vl {
// A callback must acquire a lease before touching the owning Stream. Shutdown
// prevents new leases and waits for current callbacks on the application thread.
class CallbackGate {
public:
    class Lease {
    public:
        explicit Lease(CallbackGate &gate) : mGate(gate.enter() ? &gate : nullptr) {}
        ~Lease() { if (mGate) mGate->leave(); }
        Lease(const Lease &) = delete;
        Lease &operator=(const Lease &) = delete;
        explicit operator bool() const { return mGate != nullptr; }
    private:
        CallbackGate *mGate;
    };
    void stopAndWait() {
        std::unique_lock<std::mutex> lock(mMutex);
        mStopping = true;
        mCv.wait(lock, [this] { return mActive == 0; });
    }
private:
    bool enter() {
        std::lock_guard<std::mutex> lock(mMutex);
        if (mStopping) return false;
        ++mActive;
        return true;
    }
    void leave() {
        std::lock_guard<std::mutex> lock(mMutex);
        if (--mActive == 0) mCv.notify_all();
    }
    std::mutex mMutex;
    std::condition_variable mCv;
    bool mStopping = false;
    unsigned mActive = 0;
};
}
