#include "launcher.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <unistd.h>
using rift::eidos::Launcher;
namespace fs = std::filesystem;
int main() {
    char dir[] = "/tmp/rift-test-apps.XXXXXX";
    if (!mkdtemp(dir)) return 1;
    struct Cleanup {
        fs::path path;
        ~Cleanup() { std::error_code e; fs::remove_all(path,e); }
    } guard{dir};
    fs::create_directory(guard.path/"applications");
    setenv("XDG_DATA_HOME",dir,1);
    setenv("XDG_DATA_DIRS",(guard.path/"other").c_str(),1);
    auto entry = [&](const char* id,const char* row) {
        std::ofstream(guard.path/"applications"/id) << "[Desktop Entry]\nType=Application\nExec=/usr/bin/true\n" << row;
    };
    entry("alpha.desktop","Name=Alpha\nKeywords=фикстура;\n");
    entry("beta.desktop","Name=Beta\nKeywords=фикстура;\n");
    entry("aside.desktop","Name=Aside\nKeywords=no;\n");
    entry("hidden.desktop","Name=Hidden\nNoDisplay=true\n");
    Launcher l;
    l.snapshot();
    l.reset();
    if (l.names()!=std::vector<std::string_view>{"Alpha","Aside","Beta"}) return 1;
    l.append("ФИ");
    if (l.names()!=std::vector<std::string_view>{"Alpha","Beta"}) return 1;
    l.backspace();
    if (l.query!="Ф" || l.names().size()!=2) return 1;
    l.step(-1);
    if (l.selected!=1) return 1;
    std::string err;
    entry("beta.desktop","Name=Changed\n");
    if (l.launch("nonexistent-rift",err) || err.empty()) return 1;
    entry("new.desktop","Name=Newly installed\n");
    l.reset(); l.append("newly");
    if (!l.names().empty()) return 1;
}
