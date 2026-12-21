#pragma once
#include "widgets.hpp"
#include <condition_variable>
#include <mutex>
#include <thread>

namespace rift::eidos {
// Worker owns all I/O and interpreter state. Main loop consumes complete immutable snapshots.
class WidgetService {
    std::mutex mutex_;
    std::condition_variable changed_;
    unsigned revision_{1};
    bool stop_{};
    std::vector<Widget> latest_;
    int notify_{-1};
    std::thread worker_;
    void run(std::string config, std::string sys, bool trusted);
public:
    bool start(std::string config, std::string sys, bool trusted);
    void reload();
    int fd() const { return notify_; }
    std::vector<Widget> consume();
    ~WidgetService();
};
}
