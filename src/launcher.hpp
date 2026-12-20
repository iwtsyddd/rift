#pragma once
#include "eidos.hpp"
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace rift::eidos {
class Launcher {
    struct Catalog;
    std::unique_ptr<Catalog> catalog;
    std::vector<std::size_t> matches;
    void filter();
public:
    bool visible = false;
    std::string query;
    std::size_t selected = 0;
    Launcher();
    ~Launcher();
    void snapshot();
    void reset();
    void append(std::string_view text);
    void backspace();
    void step(int direction);
    bool launch(const std::string& display, std::string& error) const;
    [[nodiscard]] std::vector<std::string_view> names() const;
};
constexpr int launcher_width = 480, launcher_height = 234;
Panel render_launcher(int width, int height, const Style&, std::string_view query,
                      std::span<const std::string_view> names, std::size_t selected, bool failed);
}
