#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>

namespace rift {
struct KeyRepeatSettings {
    int rate = 25;       // repeats per second; zero disables repetition
    int delay_ms = 400;
    bool operator==(const KeyRepeatSettings&) const = default;
};

// Single owner for keyboard input handled by the compositor itself. Wayland
// clients run their own repeat clocks from wl_keyboard.repeat_info instead.
class KeyRepeat {
public:
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;
    std::optional<uint32_t> key() const { return key_; }
    void stop() { key_.reset(); }
    void start(uint32_t code, KeyRepeatSettings settings, Time now) {
        stop();
        if (settings.rate <= 0) return;
        key_ = code;
        period_ = std::chrono::nanoseconds(1'000'000'000 / settings.rate);
        due_ = now + std::chrono::milliseconds(settings.delay_ms);
    }
    bool released(uint32_t code) const { return key_ && *key_ == code; }
    int timeout_ms(Time now) const {
        if (!key_) return 0; // Wayland timer: zero disarms, not "fire now".
        return static_cast<int>(std::max<int64_t>(1,
            std::chrono::ceil<std::chrono::milliseconds>(due_ - now).count()));
    }
    bool tick(Time now) {
        if (!key_ || now < due_) return false;
        // Anchor to the cadence but skip missed beats rather than issuing
        // a burst of old actions after suspension or a long repaint.
        due_ += period_ * ((now - due_) / period_ + 1);
        return true;
    }
private:
    std::optional<uint32_t> key_;
    Time due_{};
    std::chrono::nanoseconds period_{};
};
}
