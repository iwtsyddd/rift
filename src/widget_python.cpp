#include "widgets.hpp"
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

namespace rift::eidos {
namespace {
struct Fd {
    int value;
    ~Fd() { if (value >= 0) close(value); }
    Fd(const Fd&) = delete;
    explicit Fd(int v) : value(v) {}
};
bool feed(int fd, std::string_view input) {
    while (!input.empty()) {
        auto n = write(fd,input.data(),input.size());
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        input.remove_prefix(n);
    }
    return lseek(fd,0,SEEK_SET) == 0;
}
pid_t spawn(int source, int out) {
    // Verified code travels over an anonymous fd, never in argv or a reopened pathname.
    char bin[] = "/usr/bin/python3", isolated[] = "-ISB", script[] = "-";
    char path[] = "PATH=/usr/bin", lang[] = "LANG=C.UTF-8";
    char* argv[]{bin,isolated,script,nullptr};
    std::string bus;
    if (const char* address = std::getenv("DBUS_SESSION_BUS_ADDRESS"); address && *address)
        bus = std::string("DBUS_SESSION_BUS_ADDRESS=") + address;
    char* env[]{path,lang,bus.empty() ? nullptr : bus.data(),nullptr};
    posix_spawnattr_t attr;
    if (posix_spawnattr_init(&attr)) return -1;
    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions)) { posix_spawnattr_destroy(&attr); return -1; }
    sigset_t empty; sigemptyset(&empty);
    pid_t pid{};
    const bool fail = posix_spawnattr_setsigmask(&attr,&empty) ||
        posix_spawnattr_setpgroup(&attr,0) ||
        posix_spawnattr_setflags(&attr,POSIX_SPAWN_SETSIGMASK|POSIX_SPAWN_SETPGROUP) ||
        posix_spawn_file_actions_adddup2(&actions,source,0) ||
        posix_spawn_file_actions_adddup2(&actions,out,1) ||
        posix_spawn_file_actions_addopen(&actions,2,"/dev/null",O_WRONLY,0) ||
        posix_spawn_file_actions_addchdir_np(&actions,"/") ||
        posix_spawn_file_actions_addclosefrom_np(&actions,3) ||
        posix_spawn(&pid,bin,&actions,&attr,argv,env);
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attr);
    return fail ? -1 : pid;
}
}
std::optional<std::string> python_sample(const std::string& source) {
    using namespace std::chrono;
    if (source.empty() || source.size() > 16384 || source.find('\0') != source.npos) return {};
    Fd code(memfd_create("rift-widget",MFD_CLOEXEC));
    if (code.value <= 2 || !feed(code.value,source)) return {};
    int fd[2];
    if (pipe2(fd,O_CLOEXEC) != 0) return {};
    Fd input(fd[0]);
    pid_t pid;
    {
        Fd output(fd[1]);
        if (fd[0] <= 2 || fd[1] <= 2 || fcntl(fd[0],F_SETFL,O_NONBLOCK) < 0) return {};
        pid = spawn(code.value,output.value);
    }
    if (pid < 0) return {};
    std::string out;
    const auto until = steady_clock::now() + milliseconds(500);
    bool eof = false, good = false;
    // Keep the child waitable until the group has been cleaned up, avoiding pid reuse.
    while (steady_clock::now() < until) {
        siginfo_t info{};
        if (waitid(P_PID,pid,&info,WEXITED|WNOHANG|WNOWAIT) < 0 && errno != EINTR) {
            if (errno == ECHILD) return {};
            break;
        }
        if (eof && info.si_pid == pid) { good = true; break; }
        pollfd watch{input.value,POLLIN,0};
        int rc = poll(eof ? nullptr : &watch,eof ? 0 : 1,10);
        if (rc < 0 && errno != EINTR) break;
        if (rc <= 0) continue;
        char buf[128];
        auto n = read(input.value,buf,sizeof buf);
        if (n < 0 && errno != EINTR && errno != EAGAIN) break;
        if (n > 0) {
            if (out.size()+static_cast<size_t>(n) > 97) break;
            out.append(buf,n);
        }
        if (!n) eof = true;
    }
    kill(-pid,SIGKILL);
    int status{};
    while (waitpid(pid,&status,0)<0) if (errno!=EINTR) return {};
    if (!out.empty() && out.back() == '\n') out.pop_back();
    if (good && WIFEXITED(status) && WEXITSTATUS(status)==0 && !out.empty() && widget_text(out,96))
        return out;
    return {};
}
}
