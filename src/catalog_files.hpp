#pragma once
#include <filesystem>
#include <optional>
#include <sys/stat.h>
#include <vector>

namespace rift::eidos::files {
namespace fs = std::filesystem;
struct Root { fs::path data, installation; uid_t owner; };
std::vector<Root> data_roots();
struct File { fs::path path; struct stat stamp; };
// Only trusted regular files inside the requested subtree (or its Flatpak deployment).
std::optional<File> inspect(const Root&, const fs::path& subtree, const fs::path&, std::size_t limit);
bool unchanged(const File&, const File&);
}
