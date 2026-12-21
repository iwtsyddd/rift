#include "workspaces.hpp"
#include <iostream>

#define CHECK(condition) do { if (!(condition)) { std::cerr << __LINE__ << ": " #condition << '\n'; return 1; } } while (false)

struct Window { std::size_t workspace{}; };
int main() {
    rift::Workspaces<Window> desks;
    Window a, b, c{2};
    CHECK(desks.current()==0 && !desks.here().active);
    CHECK(!desks.switch_to(0) && !desks.switch_to(9) && !desks.send_to(1,nullptr));
    desks.here()={&a,{.maximized=true,.fullscreen=true}};
    desks.at(2)={&c,{.fullscreen=true}};
    CHECK(desks.switch_to(8) && !desks.here().active && !desks.here().mode.exclusive());
    CHECK(desks.switch_to(0) && desks.here().active==&a && desks.here().mode.maximized && desks.here().mode.fullscreen);
    CHECK(!desks.send_to(0,&b) && !desks.send_to(9,&b));
    CHECK(desks.send_to(2,&b) && a.workspace==2 && desks.current()==0 && desks.here().active==&b && !desks.here().mode.exclusive());
    CHECK(desks.at(2).active==&c && desks.at(2).mode.fullscreen);
    // A hidden remembered client can unmap/die; replace it in that slot only.
    desks.forget(c,&a);
    CHECK(desks.here().active==&b && desks.at(2).active==&a && !desks.at(2).mode.exclusive());
    desks.forget(c,nullptr);
    CHECK(desks.at(2).active==&a);
    // Sending the only window into an empty slot must not leave a stale owner.
    CHECK(desks.send_to(1,&b) && b.workspace==1 && !desks.here().active);
    CHECK(desks.switch_to(1) && desks.here().active==&b);
    desks.forget(b,nullptr);
    CHECK(!desks.here().active && desks.at(2).active==&a);
}
