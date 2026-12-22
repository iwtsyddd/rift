#pragma once
#include "notice_icons.hpp"
#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct sd_bus;
struct sd_bus_slot;
struct sd_bus_message;
struct sd_bus_error;
struct wl_event_loop;
struct wl_event_source;

namespace rift::eidos {
struct Notice {
    std::uint32_t id{};
    std::string app, summary, body;
    std::vector<std::pair<std::string,std::string>> actions;
    AppIcon image;
    int urgency{1};
    // Internal source ownership and absolute monotonic deadline.
    std::string sender;
    std::chrono::steady_clock::time_point deadline{};
};

class Notices {
public:
    Notices() = default;
    ~Notices() { stop(); }
    Notices(const Notices&) = delete;
    Notices& operator=(const Notices&) = delete;
    bool start(sd_bus*, wl_event_loop*, std::function<void()> changed);
    void stop();
    void set_defaults(int low,int normal,int critical);
    const std::vector<Notice>& list() const { return notices_; }
    void click(std::uint32_t id, std::string_view action = {});
private:
    static int notify(sd_bus_message*, void*, sd_bus_error*);
    static int close(sd_bus_message*, void*, sd_bus_error*);
    static int capabilities(sd_bus_message*, void*, sd_bus_error*);
    static int information(sd_bus_message*, void*, sd_bus_error*);
    static int expire(void*);
    int receive(sd_bus_message*);
    bool remove(std::uint32_t id, std::uint32_t reason);
    void schedule();
    void changed();
    sd_bus* bus_{};
    sd_bus_slot* slot_{};
    wl_event_source* timer_{};
    bool owns_{};
    std::function<void()> changed_;
    std::vector<Notice> notices_;
    std::uint32_t next_{};
    std::array<int,3> defaults_{5000,5000,0};
    NoticeIcons icons_;
};
}
