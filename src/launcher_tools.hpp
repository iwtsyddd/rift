#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace rift::eidos {
enum class SearchMode { apps, calculator, emoji };
struct ToolRow { std::string label, value; };
struct ToolResults {
    SearchMode mode = SearchMode::apps;
    std::string notice;
    std::vector<ToolRow> rows;
};
// Ordinary app queries return mode=apps. The other modes produce copyable
// text only; no result is an executable or a shell expression.
ToolResults search_tools(std::string_view query);
}
