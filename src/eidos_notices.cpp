#include "eidos_notices.hpp"
#include <systemd/sd-bus.h>
#include <wayland-server-core.h>
#include <glib.h>
#include <algorithm>
#include <cerrno>
#include <limits>
#include <new>

namespace rift::eidos {
namespace {
constexpr char name[] = "org.freedesktop.Notifications";
constexpr char path[] = "/org/freedesktop/Notifications";
constexpr std::size_t queue_limit = 16, action_limit = 4;
constexpr int max_timeout = 3600000;
using Clock = std::chrono::steady_clock;

// D-Bus messages contain UTF-8 but are not trusted markup. Bound shaping
// cost and remove control / bidi override characters; the UI draws plain text.
std::string plain(const char* raw, std::size_t limit) {
    std::string_view in(raw ? raw : "");
    in = in.substr(0,limit);
    std::string text;
    while (!in.empty()) {
        auto c = g_utf8_get_char_validated(in.data(), static_cast<gssize>(in.size()));
        if (c == static_cast<gunichar>(-2)) break;
        if (c == static_cast<gunichar>(-1)) { in.remove_prefix(1); continue; }
        auto bytes = static_cast<std::size_t>(g_utf8_next_char(in.data())-in.data());
        if (bytes > in.size()) break;
        if (g_unichar_isspace(c)) {
            if (!text.empty() && text.back() != ' ') text += ' ';
        } else if (!g_unichar_iscntrl(c) && c != 0x061c && c != 0x200e && c != 0x200f &&
                   !(c >= 0x202a && c <= 0x202e) && !(c >= 0x2066 && c <= 0x2069))
            text.append(in.substr(0,bytes));
        in.remove_prefix(bytes);
    }
    return text;
}
}
bool Notices::start(sd_bus* bus, wl_event_loop* loop, std::function<void()> changed) {
    if (bus_) return owns_;
    static const sd_bus_vtable vtable[] = {
        SD_BUS_VTABLE_START(0),
        SD_BUS_METHOD("GetCapabilities", "", "as", capabilities, SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("Notify", "susssasa{sv}i", "u", notify, SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("CloseNotification", "u", "", close, SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("GetServerInformation", "", "ssss", information, SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_SIGNAL("NotificationClosed", "uu", 0),
        SD_BUS_SIGNAL("ActionInvoked", "us", 0),
        SD_BUS_VTABLE_END
    };
    if (!bus || !loop) return false;
    bus_ = bus;
    timer_ = wl_event_loop_add_timer(loop, expire, this);
    // No queueing or replacement of an existing daemon. In a nested session
    // this ordinarily leaves the host notification daemon alone.
    if (!timer_ || sd_bus_add_object_vtable(bus_, &slot_, path, name, vtable, this) < 0 ||
        sd_bus_request_name(bus_, name, 0) <= 0) {
        stop();
        return false;
    }
    owns_ = true;
    changed_ = std::move(changed);
    return true;
}
void Notices::stop() {
    changed_ = {};
    if (timer_) wl_event_source_remove(timer_);
    timer_ = nullptr;
    slot_ = sd_bus_slot_unref(slot_);
    if (owns_ && bus_) sd_bus_release_name(bus_, name);
    owns_ = false;
    bus_ = nullptr;
    notices_.clear();
    icons_.clear();
}
void Notices::set_defaults(int low,int normal,int critical) {
    defaults_={std::clamp(low,0,max_timeout),std::clamp(normal,0,max_timeout),std::clamp(critical,0,max_timeout)};
}
void Notices::changed() {
    schedule();
    if (changed_) changed_();
}
void Notices::schedule() {
    if (!timer_) return;
    auto first = Clock::time_point::max();
    for (const auto& item : notices_)
        if (item.deadline != Clock::time_point{}) first = std::min(first,item.deadline);
    if (first == Clock::time_point::max()) {
        wl_event_source_timer_update(timer_, 0);
        return;
    }
    auto delay = std::chrono::ceil<std::chrono::milliseconds>(first-Clock::now()).count();
    wl_event_source_timer_update(timer_,static_cast<int>(std::clamp<decltype(delay)>(delay,1,std::numeric_limits<int>::max())));
}
int Notices::expire(void* data) {
    auto& self = *static_cast<Notices*>(data);
    auto now = Clock::now();
    bool removed = false;
    for (std::size_t i = 0; i < self.notices_.size();) {
        const auto& item = self.notices_[i];
        if (item.deadline != Clock::time_point{} && item.deadline <= now) {
            self.remove(item.id,1);
            removed = true;
        } else ++i;
    }
    if (removed) self.changed();
    else self.schedule();
    return 0;
}
bool Notices::remove(std::uint32_t id, std::uint32_t reason) {
    auto it = std::ranges::find(notices_,id,&Notice::id);
    if (it == notices_.end()) return false;
    notices_.erase(it);
    if (bus_ && owns_) sd_bus_emit_signal(bus_,path,name,"NotificationClosed","uu",id,reason);
    return true;
}
void Notices::click(std::uint32_t id, std::string_view key) {
    auto it = std::ranges::find(notices_,id,&Notice::id);
    if (it == notices_.end()) return;
    if (!key.empty()) {
        auto action = std::find_if(it->actions.begin(),it->actions.end(),
            [key](const auto& a){return a.first == key;});
        if (action == it->actions.end()) return;
        sd_bus_emit_signal(bus_,path,name,"ActionInvoked","us",id,action->first.c_str());
    }
    remove(id,2);
    changed();
}
int Notices::capabilities(sd_bus_message* m, void*, sd_bus_error*) {
    return sd_bus_reply_method_return(m,"as",3,"body","actions","icon-static");
}
int Notices::information(sd_bus_message* m, void*, sd_bus_error*) {
    return sd_bus_reply_method_return(m,"ssss","Eidos","Rift","1.0","1.2");
}
int Notices::close(sd_bus_message* m, void* data, sd_bus_error*) {
    auto& self = *static_cast<Notices*>(data);
    std::uint32_t id{};
    if (int r = sd_bus_message_read(m,"u",&id); r <= 0) return r < 0 ? r : -EINVAL;
    auto it = std::ranges::find(self.notices_,id,&Notice::id);
    if (it == self.notices_.end()) return -ENOENT;
    const char* sender = sd_bus_message_get_sender(m);
    if (!sender || it->sender != sender) return -EPERM;
    auto r = sd_bus_reply_method_return(m,"");
    if (r >= 0) {
        self.remove(id,3);
        self.changed();
    }
    return r;
}
int Notices::notify(sd_bus_message* m, void* data, sd_bus_error*) {
    try { return static_cast<Notices*>(data)->receive(m); }
    catch (const std::bad_alloc&) { return -ENOMEM; }
    catch (...) { return -EIO; }
}
int Notices::receive(sd_bus_message* m) {
    const char *app{}, *icon{}, *summary{}, *body{};
    std::uint32_t replaces{};
    int r = sd_bus_message_read(m,"susss",&app,&replaces,&icon,&summary,&body);
    if (r <= 0) return r < 0 ? r : -EINVAL;
    Notice item;
    item.app = plain(app,128); item.summary = plain(summary,256); item.body = plain(body,1024);
    if (const char* sender = sd_bus_message_get_sender(m)) item.sender = sender;
    else return -EINVAL;
    if ((r=sd_bus_message_enter_container(m,'a',"s")) <= 0) return r < 0 ? r : -EINVAL;
    for (;;) {
        const char *key{}, *label{};
        r = sd_bus_message_read(m,"s",&key);
        if (!r) break;
        if (r < 0) return r;
        if ((r=sd_bus_message_read(m,"s",&label)) <= 0) return r < 0 ? r : -EINVAL;
        if (item.actions.size() == action_limit || !*key || std::string_view(key).size() > 128 ||
            std::ranges::any_of(item.actions,[key](const auto& a){ return a.first == key; })) continue;
        auto visible = plain(label,128);
        if (visible.empty() && std::string_view(key) == "default") visible = "Open";
        if (!visible.empty()) item.actions.emplace_back(key,std::move(visible));
    }
    if ((r=sd_bus_message_exit_container(m)) < 0) return r;
    std::string desktop;
    if ((r=sd_bus_message_enter_container(m,'a',"{sv}")) <= 0) return r < 0 ? r : -EINVAL;
    while ((r=sd_bus_message_enter_container(m,'e',"sv")) > 0) {
        const char* key{};
        if ((r=sd_bus_message_read(m,"s",&key)) <= 0) return r < 0 ? r : -EINVAL;
        char type{};
        const char* sig{};
        if ((r=sd_bus_message_peek_type(m,&type,&sig)) <= 0) return r < 0 ? r : -EINVAL;
        if (std::string_view(key) == "urgency" && type == 'v' && std::string_view(sig) == "y") {
            std::uint8_t urgency{};
            if ((r=sd_bus_message_enter_container(m,'v',"y")) <= 0) return r < 0 ? r : -EINVAL;
            if ((r=sd_bus_message_read(m,"y",&urgency)) <= 0) return r < 0 ? r : -EINVAL;
            item.urgency = std::min(int(urgency),2);
            if ((r=sd_bus_message_exit_container(m)) < 0) return r;
        } else if (std::string_view(key)=="desktop-entry" && type=='v' && std::string_view(sig)=="s") {
            const char* value{};
            if ((r=sd_bus_message_enter_container(m,'v',"s"))<=0) return r<0?r:-EINVAL;
            if ((r=sd_bus_message_read(m,"s",&value))<=0) return r<0?r:-EINVAL;
            if(value && std::string_view(value).size()<=128)desktop=value;
            if ((r=sd_bus_message_exit_container(m))<0)return r;
        } else if ((std::string_view(key)=="image-data" || std::string_view(key)=="image_data") &&
                   type=='v' && std::string_view(sig)=="(iiibiiay)") {
            if ((r=sd_bus_message_enter_container(m,'v',"(iiibiiay)"))<=0)return r<0?r:-EINVAL;
            if ((r=notice_image_data(m,item.image))<0)return r;
            if ((r=sd_bus_message_exit_container(m))<0)return r;
        } else if ((r=sd_bus_message_skip(m,"v")) <= 0) return r < 0 ? r : -EINVAL;
        if ((r=sd_bus_message_exit_container(m)) < 0) return r;
    }
    if (r < 0) return r;
    if ((r=sd_bus_message_exit_container(m)) < 0) return r;
    std::int32_t timeout{};
    if ((r=sd_bus_message_read(m,"i",&timeout)) <= 0) return r < 0 ? r : -EINVAL;
    if(!item.image)item.image=icons_.resolve(icon,desktop,item.app);
    timeout = timeout < 0 ? defaults_[item.urgency] : std::min(timeout,max_timeout);
    if (timeout) item.deadline = Clock::now()+std::chrono::milliseconds(timeout);
    auto previous = std::ranges::find(notices_,replaces,&Notice::id);
    if (previous != notices_.end() && previous->sender == item.sender) item.id = replaces;
    else {
        do { if (++next_ == 0) ++next_; }
        while (std::ranges::find(notices_,next_,&Notice::id) != notices_.end());
        item.id = next_;
        previous = notices_.end();
    }
    auto id = item.id;
    if (previous != notices_.end()) *previous = std::move(item);
    else {
        if (notices_.size() == queue_limit) remove(notices_.front().id,4);
        notices_.push_back(std::move(item));
    }
    r = sd_bus_reply_method_return(m,"u",id);
    changed();
    return r;
}
}
