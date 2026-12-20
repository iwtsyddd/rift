#pragma once
#include "eidos.hpp"
#include <string>
#include <string_view>

namespace rift::eidos {
// Both entry points assign 'out' only after complete validation.
bool parse_theme(std::string_view source, Style& out, std::string& error);
bool load_theme(const std::string& path, Style& out, std::string& error);
std::string theme_path();
}
