#include "seat_clipboard.hpp"
extern "C" {
#include <wlr/types/wlr_data_device.h>
}
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <new>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace rift {
namespace {
struct TextSource {
    wlr_data_source base{};
    char text[128];
    std::size_t length;
};
// Selection receivers normally supply an empty pipe. Don't let a stalled/
// closed receiver block the event loop or terminate Rift via SIGPIPE. Payloads
// are smaller than PIPE_BUF so a nonblocking pipe write is atomic.
void provide(wlr_data_source* raw,const char* mime,int32_t fd) {
    struct Close { int fd; ~Close(){close(fd);} } close_fd{fd};
    if (std::strcmp(mime,"text/plain;charset=utf-8") && std::strcmp(mime,"text/plain")) return;
    auto& src=*reinterpret_cast<TextSource*>(raw);
    struct stat st{};
    if (fstat(fd,&st)) return;
    if (S_ISSOCK(st.st_mode)) { send(fd,src.text,src.length,MSG_NOSIGNAL|MSG_DONTWAIT); return; }
    if (!S_ISFIFO(st.st_mode)) return;
    int flags=fcntl(fd,F_GETFL);
    if (flags<0 || fcntl(fd,F_SETFL,flags|O_NONBLOCK)<0) return;
    sigset_t set,old,pending;
    sigemptyset(&set); sigaddset(&set,SIGPIPE);
    if (!pthread_sigmask(SIG_BLOCK,&set,&old)) {
        if (!sigpending(&pending)) {
            ssize_t n;
            do n=write(fd,src.text,src.length); while (n<0 && errno==EINTR);
            if (n<0 && errno==EPIPE && !sigismember(&pending,SIGPIPE)) {
                timespec now{};
                while (sigtimedwait(&set,nullptr,&now)<0 && errno==EINTR) {}
            }
        }
        pthread_sigmask(SIG_SETMASK,&old,nullptr);
    }
    if (!(flags&O_NONBLOCK)) fcntl(fd,F_SETFL,flags);
}
void destroy(wlr_data_source* raw) { delete reinterpret_cast<TextSource*>(raw); }
constexpr wlr_data_source_impl impl{provide,nullptr,destroy,nullptr,nullptr,nullptr};
}
bool copy_text(wl_display* display,wlr_seat* seat,std::string_view value) {
    if (value.empty() || value.size()>sizeof(TextSource::text)) return false;
    auto* src=new(std::nothrow) TextSource{};
    if (!src) return false;
    wlr_data_source_init(&src->base,&impl);
    for (auto mime:{"text/plain;charset=utf-8","text/plain"}) {
        auto slot=static_cast<char**>(wl_array_add(&src->base.mime_types,sizeof(char*)));
        if (!slot || !(*slot=strdup(mime))) { wlr_data_source_destroy(&src->base); return false; }
    }
    std::memcpy(src->text,value.data(),value.size()); src->length=value.size();
    wlr_seat_set_selection(seat,&src->base,wl_display_next_serial(display));
    return true;
}
}
