#include "nested_session.hpp"
#include "wallpaper.hpp"

#include <cerrno>
#include <filesystem>

namespace rift::nested {

void Session::cancel_theme_reload() {
#ifdef RIFT_HAS_EFFECTS
    if (theme_timer) {
        wl_event_source_remove(theme_timer);
        theme_timer = nullptr;
    }
    pending_theme.reset();
    retiring_shader.reset();
#endif
}

void Session::apply_theme(const rift::eidos::Style& next, StagedWallpaper staged,
                          const char* source, const uint32_t* pixels) {
    if (!graphics.output) return;
    const bool reuse = source ? graphics.effect_source &&
        std::strcmp(source, graphics.effect_source) == 0 : !graphics.effect;
    rift_prepared_effect prepared{};
    if (!reuse && !rift_output_prepare_effect(&graphics, source, pixels, &prepared)) {
        std::fputs("rift: Eidos theme unchanged: cannot upload GLSL effect texture\n", stderr);
        return;
    }
    // Panel upload is the last fallible step. The event loop cannot
    // present until the panel, wallpaper and shader are all installed.
    if (!update_panel(next)) {
        rift_output_discard_effect(&prepared);
        std::fputs("rift: Eidos theme upload failed\n", stderr);
        return;
    }
    notices.set_defaults(style.notifications.low_ms,style.notifications.normal_ms,style.notifications.critical_ms);
    if (graphics.native) {
        if (native_keys.set_repeat(style.keyboard)) cancel_key_repeat();
    } else apply_key_repeat(host_device.get());
    if (!reuse) rift_output_install_effect(&graphics, &prepared);
    if (!staged.reuse) {
        wallpaper_identity = std::move(staged.identity);
        rift_output_wallpaper(&graphics, staged.texture.release(), next.wallpaper.color);
    }
    arrange();
    if (quick && !paint_quick()) close_quick();
    if (launcher.visible) {
        if (!paint_launcher()) close_launcher();
        else { launcher_opened.reset(); rift_overlay_opacity(&graphics, 1.f); }
    }
    focus();
    pointer.refresh();
}

#ifdef RIFT_HAS_EFFECTS
void Session::supersede_pending_theme() {
    if (pending_theme && pending_theme->job) {
        rift_effect_job_cancel(pending_theme->job.get());
        // At most one child exists: no new job starts while a cancelled child
        // is being reaped. Further edits replace only the queued candidate.
        retiring_shader = std::move(pending_theme->job);
    }
    pending_theme.reset();
}

bool Session::arm_theme_timer() {
    if (!theme_timer)
        theme_timer = wl_event_loop_add_timer(wl_display_get_event_loop(display), poll_theme, this);
    return theme_timer && wl_event_source_timer_update(theme_timer, 10) == 0;
}

int Session::poll_theme(void* data) {
    auto& self = *static_cast<Session*>(data);
    std::array<uint32_t, RIFT_EFFECT_SIZE * RIFT_EFFECT_SIZE> pixels;
    char error[RIFT_EFFECT_ERROR]{};

    if (self.retiring_shader) {
        if (rift_effect_job_poll(self.retiring_shader.get(), pixels.data(), error) == 0) {
            if (!self.arm_theme_timer())
                std::fputs("rift: cannot rearm GLSL compilation timer\n", stderr);
            return 0;
        }
        self.retiring_shader.reset();
    }
    if (!self.pending_theme) return 0;
    auto& pending = *self.pending_theme;
    if (!pending.job) {
        pending.job.reset(rift_effect_job_start(pending.source.c_str(), error));
        if (!pending.job) {
            std::fprintf(stderr, "rift: Eidos theme unchanged: GLSL: %s\n", error);
            self.pending_theme.reset();
            return 0;
        }
    }

    const int result = rift_effect_job_poll(pending.job.get(), pixels.data(), error);
    if (!result) {
        if (!self.arm_theme_timer()) {
            self.supersede_pending_theme();
            std::fputs("rift: Eidos theme unchanged: cannot rearm GLSL compilation timer\n", stderr);
        }
        return 0;
    }
    if (result > 0) self.apply_theme(pending.style, std::move(pending.wallpaper),
                                     pending.source.c_str(), pixels.data());
    else std::fprintf(stderr, "rift: Eidos theme unchanged: GLSL: %s\n", error);
    self.pending_theme.reset();
    return 0;
}
#endif

void Session::reload_theme(bool startup) {
    // Even an invalid newer edit supersedes an uncommitted compilation.
#ifdef RIFT_HAS_EFFECTS
    supersede_pending_theme();
#endif
    const auto path = rift::eidos::theme_path();
    rift::eidos::Style next;
    std::string error;
    if (!rift::eidos::load_theme(path, next, error)) {
        if (!startup || std::getenv("RIFT_STYLE") || std::getenv("RIFT_THEME") ||
            error != std::strerror(ENOENT))
            std::fprintf(stderr, "rift: Eidos theme unchanged: %s\n", error.c_str());
        return;
    }
    // Stage the image for this reload. Invalid or superseded shader jobs must
    // not publish new pixels, a new file identity or a different ambient color.
    StagedWallpaper staged;
    if (!next.wallpaper.path.empty()) {
        try {
            auto file = (std::filesystem::path(path).parent_path() / next.wallpaper.path).string();
            const auto color = next.wallpaper.color;
            if (wallpaper_identity && wallpaper_identity->path == file && wallpaper_identity->color == color &&
                    wallpaper_identity->quality == next.wallpaper.quality &&
                    rift::eidos::wallpaper_unchanged(file, wallpaper_identity->file)) {
                // Both policies keep the prepared texture independent of output size.
                staged.reuse = true;
            } else {
                auto source = rift::eidos::read_wallpaper(file, error);
                auto image = source ? rift::eidos::decode_wallpaper(source->png, color, error, next.wallpaper.quality) : rift::eidos::Image{};
                if (!image) {
                    std::fprintf(stderr, "rift: Eidos theme unchanged: wallpaper: %s\n", error.c_str());
                    return;
                }
                staged.texture.reset(rift_wallpaper_upload(&graphics, image.get()));
                if (!staged.texture) {
                    std::fputs("rift: Eidos theme unchanged: cannot upload wallpaper texture\n", stderr);
                    return;
                }
                staged.identity.emplace(WallpaperIdentity{std::move(file), source->identity, color, next.wallpaper.quality});
            }
        } catch (const std::exception& e) {
            std::fprintf(stderr, "rift: Eidos theme unchanged: wallpaper: %s\n", e.what());
            return;
        }
    }
#ifndef RIFT_HAS_EFFECTS
    if (!next.effect.empty())
        std::fputs("rift: GLSL effect skipped: this build lacks optional EGL/GLES2 support\n", stderr);
    apply_theme(next, std::move(staged), nullptr, nullptr);
#else
    if (next.effect.empty()) {
        apply_theme(next, std::move(staged), nullptr, nullptr);
        return;
    }
    const auto file = std::filesystem::path(path).parent_path() / next.effect;
    auto source = rift::read_config(file.string(), error);
    if (!source || source->empty() || source->find('\0') != source->npos) {
        std::fprintf(stderr, "rift: Eidos theme unchanged: GLSL file: %s\n",
                     source ? "empty or NUL-containing file" : error.c_str());
        return;
    }
    if (graphics.effect_source && *source == graphics.effect_source) {
        apply_theme(next, std::move(staged), source->c_str(), nullptr);
        return;
    }
    char detail[RIFT_EFFECT_ERROR]{};
    if (startup) {
        // Preserve the initial theme before entering the event loop. Hot reloads
        // below never wait for the EGL compiler on the display thread.
        std::array<uint32_t, RIFT_EFFECT_SIZE * RIFT_EFFECT_SIZE> pixels;
        if (rift_effect_bake_isolated(source->c_str(), pixels.data(), detail))
            apply_theme(next, std::move(staged), source->c_str(), pixels.data());
        else std::fprintf(stderr, "rift: Eidos theme unchanged: GLSL: %s\n", detail);
        return;
    }
    if (!arm_theme_timer()) {
        std::fputs("rift: Eidos theme unchanged: cannot schedule GLSL compilation timer\n", stderr);
        return;
    }
    pending_theme.emplace(PendingTheme{std::move(next), std::move(*source), std::move(staged)});
#endif
}

} // namespace rift::nested
