#pragma once
#include <wayland-server-core.h>
#include <cstddef>
#include <type_traits>

namespace rift {
struct Hook {
    wl_listener listener{};
    void* owner{};
    Hook() { wl_list_init(&listener.link); }
    Hook(const Hook&) = delete;
    Hook& operator=(const Hook&) = delete;
    void reset() { wl_list_remove(&listener.link); wl_list_init(&listener.link); }
    ~Hook() { reset(); }
    template<auto Method, class T> void connect(wl_signal* signal, T* object) {
        reset();
        owner = object;
        listener.notify = [](wl_listener* node, void* data) {
            auto* hook = reinterpret_cast<Hook*>(node);
            (static_cast<T*>(hook->owner)->*Method)(data);
        };
        wl_signal_add(signal, &listener);
    }
};
static_assert(std::is_standard_layout_v<Hook> && offsetof(Hook, listener) == 0);

}
