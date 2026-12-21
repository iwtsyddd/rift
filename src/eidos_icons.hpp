#pragma once
#include "eidos_draw.hpp"
#include <array>
#include <cmath>

namespace rift::eidos::draw {
enum class Icon { None, Wifi, Bluetooth, Network, Ethernet, Speaker, Mute, Bell, BellOff, Keyboard, Clock, Battery, Sun, Music, Moon, Cpu };
inline Icon icon_named(std::string_view name) {
    constexpr std::array names{
        std::pair{"wifi",Icon::Wifi}, std::pair{"bluetooth",Icon::Bluetooth}, std::pair{"network",Icon::Network},
        std::pair{"ethernet",Icon::Ethernet}, std::pair{"speaker",Icon::Speaker}, std::pair{"mute",Icon::Mute}, std::pair{"bell",Icon::Bell},
        std::pair{"bell-off",Icon::BellOff}, std::pair{"keyboard",Icon::Keyboard}, std::pair{"clock",Icon::Clock},
        std::pair{"battery",Icon::Battery}, std::pair{"sun",Icon::Sun}, std::pair{"music",Icon::Music},
        std::pair{"moon",Icon::Moon}, std::pair{"cpu",Icon::Cpu},
    };
    for (auto [label,id]:names) if (name==label) return id;
    return Icon::None;
}
inline std::uint32_t subdued(std::uint32_t ink, unsigned percent) {
    return (ink & 0xffffff00u) | ((ink & 255)*percent/100);
}
// Symbolic artwork on a shared 16 px grid, not a platform icon font. Paint
// into a tiny group so a cut-out slash never erases the panel underneath.
inline void icon(cairo_t* c, Icon id, int x, int y, int size, Signal state, std::uint32_t ink) {
    if (id == Icon::None) return;
    constexpr double pi = std::numbers::pi;
    cairo_save(c);
    cairo_translate(c,x,y);
    cairo_scale(c,size/16.,size/16.);
    const bool strike = state==Signal::Off || id==Icon::Mute || id==Icon::BellOff;
    if (strike) {
        cairo_rectangle(c,0,0,16,16);
        cairo_clip(c);
        cairo_push_group(c);
    }
    color(c,strike ? (ink | 255u) : ink);
    cairo_set_line_width(c,1.35);
    cairo_set_line_cap(c,CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(c,CAIRO_LINE_JOIN_ROUND);
    auto move = [&](double u,double v) { cairo_move_to(c,u,v); };
    auto line = [&](double u,double v) { cairo_line_to(c,u,v); };
    auto arc = [&](double u,double v,double r,double a,double b) {
        cairo_new_sub_path(c); cairo_arc(c,u,v,r,a*pi,b*pi);
    };
    auto dot = [&](double u,double v,double r) { arc(u,v,r,0,2); cairo_fill(c); };
    switch (id) {
    case Icon::Wifi:
        for (auto r:{9.,6.,3.}) arc(8,12,r,1.25,1.75);
        cairo_stroke(c); dot(8,12,1.05); break;
    case Icon::Bluetooth:
        move(4.5,4.7); line(11.6,11.3); line(8,14.4); line(8,1.6); line(11.6,4.7); line(4.5,11.3);
        break;
    case Icon::Network:
        move(8,5); line(8,8.5); move(4,11); line(4,8.5); line(12,8.5); line(12,11);
        cairo_rectangle(c,6.2,1.9,3.6,3.1);
        cairo_rectangle(c,2.2,11,3.6,3.1);
        cairo_rectangle(c,10.2,11,3.6,3.1);
        break;
    case Icon::Ethernet:
        // RJ45 jack with three contacts; recognizable at desk-strip size.
        move(2,3.5); line(14,3.5); line(14,10); line(11,10);
        line(11,12.7); line(5,12.7); line(5,10); line(2,10); cairo_close_path(c);
        for (auto x : {5.,8.,11.}) { move(x,5.7); line(x,7.4); }
        break;
    case Icon::Speaker:
    case Icon::Mute:
        move(2,6); line(4.5,6); line(8,3); line(8,13); line(4.5,10); line(2,10); cairo_close_path(c);
        if (id==Icon::Speaker) { arc(8.5,8,3.2,-.30,.30); arc(8.5,8,5.6,-.30,.30); }
        break;
    case Icon::Bell:
    case Icon::BellOff:
        move(2.5,11.6); line(4.2,9.5); line(4.2,6.2);
        cairo_curve_to(c,4.2,1.4,11.8,1.4,11.8,6.2);
        line(11.8,9.5); line(13.5,11.6); cairo_close_path(c);
        move(6.6,13.8); line(9.4,13.8); break;
    case Icon::Keyboard:
        cairo_rectangle(c,1.5,4,13,8); move(4.5,7); line(5,7); move(7.7,7); line(8.2,7);
        move(11,7); line(11.5,7); move(5,9.5); line(11,9.5); break;
    case Icon::Clock:
        arc(8,8,5.7,0,2); move(8,5); line(8,8); line(10.3,9.3); break;
    case Icon::Battery:
        cairo_rectangle(c,2,4.5,10.5,7); move(14.5,7); line(14.5,9); move(4.5,8); line(9.5,8); break;
    case Icon::Sun:
        arc(8,8,3,0,2);
        for (int i=0;i<8;i++) {
            const double a=i*pi/4;
            move(8+5.25*std::cos(a),8+5.25*std::sin(a)); line(8+6.6*std::cos(a),8+6.6*std::sin(a));
        }
        break;
    case Icon::Music:
        dot(6,11.6,1.9); move(7.9,11.6); line(7.9,2.7); line(12.5,4.2); break;
    case Icon::Moon:
        move(8.2,2);
        cairo_curve_to(c,5.5,6.1,9.8,11.2,14,9.1);
        cairo_curve_to(c,12.7,15.4,3.4,15.6,2.4,9.1);
        cairo_curve_to(c,1.9,5.5,4.6,2.5,8.2,2);
        cairo_close_path(c); break;
    case Icon::Cpu:
        cairo_rectangle(c,4,4,8,8);
        cairo_rectangle(c,7,7,2,2);
        for (auto pin : {5.8,10.2}) {
            move(pin,1.8); line(pin,3.8); move(pin,12.2); line(pin,14.2);
            move(1.8,pin); line(3.8,pin); move(12.2,pin); line(14.2,pin);
        }
        break;
    case Icon::None: break;
    }
    cairo_stroke(c);
    if (strike) {
        cairo_set_operator(c,CAIRO_OPERATOR_CLEAR);
        cairo_set_line_width(c,3.55);
        move(2.8,2.8); line(13.2,13.2); cairo_stroke(c);
        cairo_set_operator(c,CAIRO_OPERATOR_OVER);
        cairo_set_line_width(c,1.35);
        move(2.8,2.8); line(13.2,13.2); cairo_stroke(c);
        cairo_pop_group_to_source(c);
        cairo_paint_with_alpha(c,(ink&255)/255.);
    }
    if (state==Signal::Unknown) {
        color(c,ink);
        dot(13.4,13.3,1.15);
    }
    cairo_restore(c);
}
}
