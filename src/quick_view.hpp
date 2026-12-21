#pragma once
#include "eidos.hpp"
#include "quick.hpp"
#include "runtime_config.hpp"
namespace rift::eidos {
enum class Nav { Run, Outputs, Back, Prev, Next, Close };
struct Hit {
    Rect area;
    Nav nav;
    Args command;
};
struct QuickView {
    Panel pixels;
    Rect box;
    std::vector<Hit> hits;
    int page;
};
std::optional<QuickView> quick_view(Size, PanelReserve, const Style &, const std::vector<Card> &, bool ready,
                                    std::string_view feedback, bool outputs, int page, int focus,
                                    const QuickStyle & = {}, const UiLocale & = {});
} // namespace rift::eidos
