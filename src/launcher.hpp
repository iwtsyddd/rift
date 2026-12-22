#pragma once
#include "eidos.hpp"
#include "launcher_tools.hpp"
#include <memory>
#include <functional>
#include <cairo.h>
#include <string>
#include <string_view>

namespace rift { struct UiLocale; }
namespace rift::eidos {
class Launcher {
    struct Catalog;
    struct Worker;
    std::unique_ptr<Catalog> catalog;
    std::unique_ptr<Worker> worker;
    bool pending = false;
    enum class Nav { previous, next, page_up, page_down, first, last };
    std::vector<Nav> queued_nav;
    bool queue(Nav);
    static std::unique_ptr<Catalog> scan(const std::function<bool()>& cancelled);
    std::vector<std::size_t> matches;
    ToolResults tools;
    std::size_t first_row = 0, page_size = 1;
    void filter();
public:
    bool visible = false;
    std::string query;
    std::size_t selected = 0;
    Launcher();
    ~Launcher();
    void snapshot(); // synchronous standalone use/tests
    int completion_fd();
    bool begin_snapshot();
    bool consume_snapshot();
    void cancel_snapshot();
    [[nodiscard]] bool loading() const { return pending; }
    void reset();
    void append(std::string_view text);
    void backspace();
    void step(int direction);
    void page(int direction);
    void jump(bool last);
    // Reconcile keyboard scroll position with the actual number of painted rows.
    [[nodiscard]] std::size_t viewport(std::size_t rows);
    bool launch(const std::string& display, bool native, std::string& error, bool qt_disable_window_decoration = false) const;
    [[nodiscard]] std::size_t count() const { return tools.mode == SearchMode::apps ? matches.size() : tools.rows.size(); }
    [[nodiscard]] SearchMode mode() const { return tools.mode; }
    [[nodiscard]] std::string_view empty_hint() const;
    [[nodiscard]] std::string_view copy_value() const;
    [[nodiscard]] std::string_view title(std::size_t row) const;
    [[nodiscard]] cairo_surface_t* icon(std::size_t row) const;
};
// Output-relative paint box, inset from the work area (not an input target).
[[nodiscard]] std::optional<Rect> launcher_box(Size output, PanelReserve reserve, const Style&);
Panel render_launcher(int width, int height, const Style&, Launcher&, bool failed, const UiLocale&);
}
