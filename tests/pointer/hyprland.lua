hl.monitor({ output = "", mode = "preferred", position = "0x0", scale = 1 })
hl.config({
  general = { gaps_out = 20 },
  animations = { enabled = false },
  ecosystem = { no_update_news = true, no_donation_nag = true },
  input = { kb_layout = "us" },
  misc = {
    disable_hyprland_logo = true,
    disable_splash_rendering = true,
    disable_watchdog_warning = true,
    disable_autoreload = true,
  },
  xwayland = { enabled = false },
})
