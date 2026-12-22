#pragma once
#include "launcher_icons.hpp"
#include <chrono>
#include <deque>
#include <string>
struct sd_bus_message;

namespace rift::eidos {
// Decode one image-data variant. The message's cursor must be inside the variant.
int notice_image_data(sd_bus_message*,AppIcon&);
class NoticeIcons {
    struct Entry { std::string key; AppIcon icon; std::chrono::steady_clock::time_point expiry; };
    std::vector<files::Root> roots_;
    std::deque<Entry> cache_;
    std::chrono::steady_clock::time_point window_{};
    unsigned lookups_{};
public:
    AppIcon resolve(std::string_view icon,std::string_view desktop,std::string_view app);
    void clear(){roots_.clear();cache_.clear();lookups_=0;}
};
}
