#include "key_repeat.hpp"
#include <cassert>
using namespace std::chrono_literals;
int main() {
    rift::KeyRepeat r;
    const rift::KeyRepeat::Time t{};
    assert(!r.key() && !r.timeout_ms(t) && !r.tick(t));
    r.start(57, {25,400}, t);
    assert(*r.key()==57 && r.timeout_ms(t)==400 && !r.tick(t+399ms));
    assert(!r.released(14) && r.released(57));
    assert(r.tick(t+400ms) && r.timeout_ms(t+400ms)==40);
    assert(!r.tick(t+400ms) && r.tick(t+440ms));
    assert(r.tick(t+2s) && !r.tick(t+2s) && r.timeout_ms(t+2s)==40);
    r.start(108, {30,0}, t+3s); // new key wins; instantaneous delay is not disarm
    assert(!r.released(57) && r.released(108) && r.timeout_ms(t+3s)==1);
    assert(r.tick(t+3s) && r.timeout_ms(t+3s)==34 && !r.tick(t+3033ms));
    assert(r.tick(t+3034ms) && r.timeout_ms(t+3034ms)==33);
    r.stop();
    assert(!r.key() && !r.tick(t+5s) && !r.timeout_ms(t+5s));
    r.start(14,{0,10},t);
    assert(!r.key() && !r.tick(t+10s));
}
