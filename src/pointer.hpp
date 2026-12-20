#pragma once
#include <memory>

struct wl_display;
struct wlr_seat;
struct rift_output;
namespace rift {
class Pointer {
    struct State;
    std::unique_ptr<State> state;
public:
    Pointer();
    ~Pointer();
    bool start(wl_display*, wlr_seat*, rift_output*);
    void stop();
    void refresh();
};
}
