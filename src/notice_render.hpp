#pragma once
#include "eidos.hpp"
#include "eidos_notices.hpp"

namespace rift::eidos {
struct NoticeHit {
    Rect area;
    std::uint32_t id{};
    std::string action;
};
struct NoticeStack {
    Panel pixels;
    Rect box;
    // Absolute output-local coordinates. Explicit action/close hits precede
    // the containing card default. Inter-card gaps are never hit targets.
    std::vector<NoticeHit> hits;
    std::vector<Rect> cards;
    std::vector<std::uint32_t> ids; // parallel to cards
    std::vector<int> radii; // exact outer clipped corner radius per card
};
std::optional<NoticeStack> render_notices(int screen_w,int screen_h,int panel_height,
                                         const Style&,const std::vector<Notice>&);
}
