#include "runtime_config.hpp"
#include "config_file.hpp"
#include <algorithm>
#include <glib.h>
#include <set>

namespace rift {
namespace {
struct Phrase { std::string_view key, en, ru; };
constexpr Phrase phrases[]{
    {"launcher.search_apps", "Search apps", "Поиск приложений"},
    {"launcher.search", "Search", "Поиск"},
    {"launcher.calculate", "= calculate", "= вычислить"},
    {"launcher.calc", "= calc", "= счёт"},
    {"launcher.emoji", ": emoji", ": эмодзи"},
    {"launcher.no_applications", "No matching applications", "Подходящих приложений нет"},
    {"launcher.no_apps", "No matching apps", "Приложения не найдены"},
    {"launcher.no_matches", "No matches", "Нет совпадений"},
    {"launcher.copy_failed", "Could not copy to Rift clipboard", "Не удалось скопировать в буфер Rift"},
    {"launcher.copy_failed_short", "Copy failed", "Ошибка копирования"},
    {"launcher.launch_failed", "Could not launch  ·  see Rift log", "Не удалось запустить  ·  см. журнал Rift"},
    {"launcher.launch_failed_short", "Launch failed", "Ошибка запуска"},
    {"launcher.close", "Esc  Close", "Esc  Закрыть"},
    {"launcher.copy_help", "Enter  Copy to Rift clipboard     Esc  Close", "Enter  В буфер Rift     Esc  Закрыть"},
    {"launcher.copy_help_small", "Enter Copy  ·  Esc Close", "Enter Копировать  ·  Esc Закрыть"},
    {"launcher.copy_help_tiny", "↵ Copy  ·  Esc", "↵ Копировать  ·  Esc"},
    {"launcher.copy_enter", "↵ Copy", "↵ Копировать"},
    {"launcher.open_help", "↑↓ Select    PgUp/PgDn Page    Enter Open    Esc Close",
                           "↑↓ Выбор    PgUp/PgDn Страница    Enter Открыть    Esc Закрыть"},
    {"launcher.open_help_small", "↑↓ Select    Enter Open    Esc Close", "↑↓ Выбор    Enter Открыть    Esc Закрыть"},
    {"launcher.open_help_tiny", "Enter Open  ·  Esc Close", "Enter Открыть  ·  Esc Закрыть"},
    {"launcher.open_help_minimal", "↵ Open  ·  Esc", "↵ Открыть  ·  Esc"},
    {"launcher.open_enter", "↵ Open", "↵ Открыть"},
    {"quick.title", "Quick settings", "Быстрые настройки"},
    {"quick.sound_output", "Sound output", "Вывод звука"},
    {"quick.no_outputs", "No outputs", "Нет устройств вывода"},
    {"quick.no_controls", "No controls available", "Нет доступных настроек"},
    {"quick.reading", "Reading local status…", "Получаем состояние…"},
    {"quick.back", "Back", "Назад"},
    {"quick.local_session", "Local session", "Локальный сеанс"},
    {"quick.updating", "Updating…", "Обновление…"},
};
static_assert(std::size(phrases) == static_cast<size_t>(UiText::Count));

std::string_view trim(std::string_view s) {
    constexpr std::string_view ws = " \t\r";
    const auto head = s.find_first_not_of(ws);
    return head == s.npos ? std::string_view{} : s.substr(head, s.find_last_not_of(ws) - head + 1);
}
template <typename Apply>
bool parse_lines(std::string_view input, std::string& error, Apply apply) {
    std::set<std::string_view> seen;
    size_t number{};
    while (!input.empty()) {
        ++number;
        const auto newline = input.find('\n');
        const auto line = trim(input.substr(0, newline));
        input.remove_prefix(newline == input.npos ? input.size() : newline + 1);
        if (line.empty() || line.front() == '#') continue;
        const auto equal = line.find('=');
        auto key = trim(line.substr(0, equal));
        if (equal != line.npos && !key.empty() && seen.insert(key).second &&
            apply(key, trim(line.substr(equal + 1)))) continue;
        error = "invalid or duplicate entry at line " + std::to_string(number);
        return false;
    }
    return true;
}
bool locale_tag(std::string_view tag) {
    auto alnum = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
    return !tag.empty() && tag.size() <= 24 && alnum(tag.front()) &&
        std::ranges::all_of(tag, [&](char c) { return alnum(c) || c == '-' || c == '_'; });
}
bool load_dictionary(UiLocale& out, std::string& error) {
    auto raw = read_config(config_path("locales/" + out.tag + ".conf"), error);
    return raw && parse_lines(*raw, error, [&](std::string_view key, std::string_view value) {
        const auto it = std::ranges::find(phrases, key, &Phrase::key);
        if (it == std::end(phrases) || value.empty() || value.size() > 240 ||
            !g_utf8_validate(value.data(), static_cast<gssize>(value.size()), nullptr)) return false;
        for (auto p = value.data(), end = p + value.size(); p < end; p = g_utf8_next_char(p))
            if (g_unichar_iscntrl(g_utf8_get_char(p))) return false;
        out.overrides[it - phrases] = value;
        return true;
    });
}
}

std::optional<Renderer> parse_renderer(std::string_view s) {
    if (s == "pixman") return Renderer::Pixman;
    if (s == "vulkan") return Renderer::Vulkan;
    return {};
}
const char* renderer_name(Renderer renderer) {
    return renderer == Renderer::Vulkan ? "vulkan" : "pixman";
}
std::string_view UiLocale::get(UiText id) const {
    const auto i = static_cast<size_t>(id);
    if (!overrides[i].empty()) return overrides[i];
    return tag == "ru" ? phrases[i].ru : phrases[i].en;
}
RuntimeConfig load_runtime_config(std::string& warning) {
    RuntimeConfig config;
    warning.clear();
    const auto path = config_path("rift.conf");
    if (path.empty()) return config;
    std::string error;
    bool missing{};
    auto raw = read_config(path, error, &missing);
    if (!raw) {
        if (!missing) warning = "rift.conf: " + error;
        return config;
    }
    if (!parse_lines(*raw, error, [&](std::string_view key, std::string_view value) {
        if (key == "renderer") {
            if (auto parsed = parse_renderer(value)) { config.renderer = *parsed; return true; }
        } else if (key == "qt_disable_window_decoration") {
            if (value != "true" && value != "false") return false;
            config.qt_disable_window_decoration = value == "true";
            return true;
        } else if (key == "xkb_layout" || key == "xkb_options") {
            if (value.empty() || value.size() > 256 || !std::ranges::all_of(value, [](unsigned char ch) {
                return g_ascii_isalnum(ch) || ch == ',' || ch == ':' || ch == '-' || ch == '_'; })) return false;
            (key == "xkb_layout" ? config.xkb_layout : config.xkb_options) = value;
            return true;
        } else if (key == "locale" && locale_tag(value)) {
            config.ui.tag = value;
            return true;
        }
        return false;
    })) {
        warning = "rift.conf: " + error;
        return {};
    }
    if (config.ui.tag != "en" && config.ui.tag != "ru" && !load_dictionary(config.ui, error)) {
        warning = "locale " + config.ui.tag + ": " + error;
        config.ui = {};
    }
    return config;
}
}
