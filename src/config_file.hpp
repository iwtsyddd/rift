#pragma once
#include <optional>
#include <string>
#include <string_view>

namespace rift {
std::string config_path(std::string_view filename);
std::optional<std::string> read_config(const std::string& path, std::string& error, bool* missing = nullptr);
}
