#include "runtime_config.hpp"
#include "child_environment.hpp"
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;
using namespace rift;

int main() {
    char temp[] = "/tmp/rift-runtime-config-XXXXXX";
    assert(mkdtemp(temp));
    fs::path home(temp);
    assert(setenv("XDG_CONFIG_HOME", home.c_str(), 1) == 0);
    const auto config_dir = home / "rift";
    const auto dict_dir = config_dir / "locales";
    const auto config_path = config_dir / "rift.conf";
    const auto dict_path = dict_dir / "custom-1.conf";
    fs::create_directories(dict_dir);
    auto write = [](const fs::path& file, std::string_view text) {
        std::ofstream out(file, std::ios::binary);
        out << text;
        assert(out.good());
    };

    std::string warning;
    auto read = [&] { return load_runtime_config(warning); };
    assert(!parse_renderer("Vulkan") && !parse_renderer("drm"));
    assert(parse_renderer("pixman") == Renderer::Pixman);
    assert(std::string_view(renderer_name(Renderer::Vulkan)) == "vulkan");
    auto config = read();
    assert(warning.empty() && config.renderer == Renderer::Pixman && config.ui.tag == "en");
    assert(config.ui.get(UiText::QuickTitle) == "Quick settings");
    assert(!config.qt_disable_window_decoration);
    // Prove the child-only override without mutating the local process env.
    constexpr auto qt_key = "QT_WAYLAND_DISABLE_WINDOWDECORATION";
    assert(setenv(qt_key, "0", 1) == 0);
    auto enabled_env = spawn_environment("rift-test", true, true);
    assert(std::string_view(g_environ_getenv(enabled_env.get(), qt_key)) == "1");
    assert(std::string_view(std::getenv(qt_key)) == "0");
    auto disabled_env = spawn_environment("rift-test", true, false);
    assert(std::string_view(g_environ_getenv(disabled_env.get(), qt_key)) == "0");
    assert(unsetenv(qt_key) == 0);
    auto default_env = spawn_environment("rift-test", true, false);
    assert(!g_environ_getenv(default_env.get(), qt_key));
    write(config_path, "qt_disable_window_decoration=true\n");
    assert(read().qt_disable_window_decoration && warning.empty());
    write(config_path, "qt_disable_window_decoration=false\n");
    assert(!read().qt_disable_window_decoration && warning.empty());

    write(config_path, "# local settings\r\n renderer = vulkan\r\nlocale=ru\r\n");
    config = read();
    assert(warning.empty() && config.renderer == Renderer::Vulkan && config.ui.tag == "ru");
    assert(config.ui.get(UiText::SearchApps) == "Поиск приложений");
    assert(config.ui.get(UiText::QuickTitle) == "Быстрые настройки");

    write(config_path, "renderer=vulkan\nlocale=custom-1\n");
    config = read();
    assert(!warning.empty() && config.renderer == Renderer::Vulkan && config.ui.tag == "en");
    write(dict_path, "launcher.search_apps = Buscar <apps> %s # texto\nlauncher.calculate== calcular\n");
    config = read();
    assert(warning.empty() && config.renderer == Renderer::Vulkan && config.ui.tag == "custom-1");
    assert(config.ui.get(UiText::SearchApps) == "Buscar <apps> %s # texto");
    assert(config.ui.get(UiText::Calculate) == "= calcular");
    assert(config.ui.get(UiText::QuickTitle) == "Quick settings");

    for (const auto& bad : {std::string("quick.title=a\nquick.typo=b"), std::string("quick.title=a\nquick.title=b"),
         std::string("quick.title=\xff"), std::string("quick.title=a\x01"), std::string("quick.title= "),
         std::string("quick.title=") + std::string(241, 'x'), std::string(16400, 'x')}) {
        write(dict_path, bad);
        config = read();
        assert(!warning.empty() && config.renderer == Renderer::Vulkan && config.ui.tag == "en");
        assert(config.ui.get(UiText::QuickTitle) == "Quick settings");
    }

    fs::remove(dict_path);
    fs::create_symlink(config_path, dict_path);
    config = read();
    assert(!warning.empty() && config.renderer == Renderer::Vulkan && config.ui.tag == "en");

    for (const auto bad : {"renderer=vermilion", "locale=../../hidden", "locale=_xx", "locale=RU",
         "locale=abcdefghijklmnopqrstuvwxyz", "renderer=pixman\nrenderer=vulkan", "qt_disable_window_decoration=1",
         "qt_disable_window_decoration=true\nqt_disable_window_decoration=false", "path=/tmp/a"}) {
        write(config_path, bad);
        config = read();
        assert(!warning.empty() && config.renderer == Renderer::Pixman && config.ui.tag == "en");
    }
    write(config_path, "xkb_layout=us,ru\nxkb_options=grp:alt_shift_toggle\n");
    config = read();
    assert(warning.empty() && config.xkb_layout == "us,ru" && config.xkb_options == "grp:alt_shift_toggle");
    write(config_path, "xkb_layout=../../bad\n");
    config = read();
    assert(!warning.empty() && config.xkb_layout.empty());
    fs::remove_all(home);
    std::cout << "runtime config, locale safety and fallback PASS\n";
}
