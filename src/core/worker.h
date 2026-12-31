#pragma once
#include "platform/taskbar.h"
#include <trayloom/model.h>
#include <mutex>
#include <thread>

namespace trayloom {
constexpr UINT updated = WM_APP + 1;
struct Request {
    Prefs prefs;
    Module page = Closed;
    bool hidden = false, paused = false, alternate = false;
    int range = defaultRange;
    unsigned visit = 0;
    bool operator==(const Request&) const = default;
};
class Worker {
    HANDLE changed = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::thread thread;
    std::mutex guard;
    Request request;
    Snapshot latest;
    Taskbar bar;
    bool stopping = false;
    void run(HWND window);

  public:
    void start(HWND window, Request r) {
        request = r;
        thread = std::thread(&Worker::run, this, window);
    }
    void update(Request r) {
        std::lock_guard lock(guard);
        request = r;
        SetEvent(changed);
    }
    void read(Snapshot& s, Taskbar& t) {
        std::lock_guard lock(guard);
        s = latest;
        t = bar;
    }
    ~Worker() {
        {
            std::lock_guard lock(guard);
            stopping = true;
        }
        SetEvent(changed);
        if (thread.joinable())
            thread.join();
        CloseHandle(changed);
    }
};
} // namespace trayloom
