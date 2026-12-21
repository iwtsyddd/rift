#pragma once
#include "quick.hpp"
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
    unsigned view_revision_{};
    bool open_{}, busy_{};
    std::optional<Args> pending_;
    std::vector<Card> cards_;
    QuickStyle quick_style_;
    std::string feedback_;
    bool ready_{};
    int notify_{-1};
    Query query_;
    std::thread worker_;
    void run(std::string config, std::string sys, bool trusted);
public:
    explicit WidgetService(Query q=quick_command):query_(std::move(q)){}
    bool start(std::string config, std::string sys, bool trusted);
    void reload();
    void show(bool);
    bool activate(const Args&);
    void snapshot(std::vector<Card>&, bool& ready, std::string& feedback, QuickStyle* = nullptr);

    int fd() const { return notify_; }
    std::vector<Widget> consume();
    ~WidgetService();
};
}
