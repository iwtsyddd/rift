#pragma once
#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace rift {
enum class Renderer { Pixman, Vulkan };
std::optional<Renderer> parse_renderer(std::string_view);
const char* renderer_name(Renderer);

enum class UiText {
    SearchApps, Search, Calculate, Calc, Emoji, NoApplications, NoApps, NoMatches,
    CopyFailed, CopyFailedShort, LaunchFailed, LaunchFailedShort, Close,
    CopyHelp, CopyHelpSmall, CopyHelpTiny, CopyEnter, OpenHelp, OpenHelpSmall,
    OpenHelpTiny, OpenHelpMinimal, OpenEnter,
    QuickTitle, SoundOutput, NoOutputs, NoControls, Reading, Back, LocalSession, Updating,
    Count
};
struct UiLocale {
    std::string tag = "en";
    std::array<std::string, static_cast<size_t>(UiText::Count)> overrides{};
    std::string_view get(UiText id) const;
};
struct RuntimeConfig {
    Renderer renderer = Renderer::Pixman;
    UiLocale ui;
    bool qt_disable_window_decoration = false;
    std::string xkb_layout, xkb_options; // native only; empty uses XKB defaults
};
RuntimeConfig load_runtime_config(std::string& warning);
}
