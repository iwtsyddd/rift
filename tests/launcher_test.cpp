#include "launcher.hpp"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>
using rift::eidos::Launcher;
namespace fs = std::filesystem;
#define CHECK(x) do { if (!(x)) {std::cerr<<"launcher check line "<<__LINE__<<": " #x "\n"; return 1;} } while(0)
int main(int argc,char** argv) {
    if (argc==2 && (std::string_view(argv[1])=="--installed" || std::string_view(argv[1])=="--installed-icons")) {
        Launcher l;
        const auto start=std::chrono::steady_clock::now();
        l.snapshot();
        auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        std::cout<<l.count()<<" desktop entries in "<<elapsed<<" ms\n";
        for (std::size_t row=0; row<l.count(); ++row) {
            if (std::string_view(argv[1])=="--installed-icons") std::cout<<(l.icon(row) ? "PNG  " : "none ");
            std::cout<<l.title(row)<<'\n';
        }
        return 0;
    }
    char dir[] = "/tmp/rift-test-apps.XXXXXX";
    if (!mkdtemp(dir)) return 1;
    struct Cleanup { fs::path path; ~Cleanup(){std::error_code e;fs::remove_all(path,e);} } guard{dir};
    fs::path home=guard.path/"home", data=home/"data", user=data/"applications", other=home/"extra/applications";
    setenv("HOME",home.c_str(),1);
    setenv("XDG_DATA_HOME",data.c_str(),1);
    unsetenv("FLATPAK_USER_DIR");
    setenv("FLATPAK_SYSTEM_DIR",(home/"empty-system-install").c_str(),1);
    setenv("XDG_DATA_DIRS",(home/"extra").c_str(),1);
    auto entry=[](fs::path file,const std::string& row){
        fs::create_directories(file.parent_path());
        std::ofstream(file)<<"[Desktop Entry]\nType=Application\nExec=/usr/bin/true\n"<<row;
    };
    entry(user/"alpha.desktop","Name=Alpha\nKeywords=фикстура;\n");
    entry(user/"beta.desktop","Name=Beta\nKeywords=фикстура;\n");
    entry(user/"aside.desktop","Name=Aside\nNoDisplay=true\n");
    entry(other/"aside.desktop","Name=Masked\n");
    entry(user/"hidden.desktop","Hidden=true\n");
    entry(other/"hidden.desktop","Name=Also masked\n");
    entry(user/"nested/a.desktop","Name=Nested\nGenericName=Practice tool\n");
    entry(other/"nested-a.desktop","Name=Masked ID\n");
    entry(user/"bad.desktop","Name=Not executable\nTryExec=missing-rift-unit-test-program\n");
    entry(user/"show.desktop","Name=Wrong desktop\nOnlyShowIn=GNOME;\n");
    entry(user/"hide.desktop","Name=Hidden here\nNotShowIn=Rift;\n");
    entry(user/"rift.desktop","Name=Rift only\nOnlyShowIn=Rift;\n");
    entry(other/"low.desktop","Name=Other data\n");
    entry(user/"unsafe.desktop","Name=Unsafe\n"); chmod((user/"unsafe.desktop").c_str(),0666);
    entry(home/"outside.desktop","Name=Outside\n");
    fs::create_symlink(home/"outside.desktop",user/"escape.desktop");
    // Match the layered symlinks used by real Flatpak deployments, without
    // modifying a system installation or depending on the flatpak binary.
    auto fp=data/"flatpak", exports=fp/"exports/share/applications";
    auto app=fp/"app/org.example.FP";
    auto target=app/"x86_64/stable/commit/export/share/applications/org.example.FP.desktop";
    entry(target,"Name=Flatpak export\n");
    fs::create_directories(exports);
    fs::create_directory_symlink("x86_64/stable",app/"current");
    fs::create_directory_symlink("commit",app/"x86_64/stable/active");
    fs::create_symlink("../../../app/org.example.FP/current/active/export/share/applications/org.example.FP.desktop",
                       exports/"org.example.FP.desktop");
    std::ofstream(user/"activation.desktop")<<"[Desktop Entry]\nType=Application\nName=DBus only\nDBusActivatable=true\n";
    entry(user/"fallback.desktop","Name=Exec fallback\nDBusActivatable=true\n");
    for (int i=0;i<12;++i) entry(user/("z"+std::to_string(i)+".desktop"),"Name=Number "+std::to_string(i)+"\n");
    Launcher l;l.snapshot();
    CHECK(l.count()==19); // 7 eligible named entries + 12 repeated matches
    l.append("number"); CHECK(l.count()==12);
    for (int i=0;i<11;++i) l.step(1);
    CHECK(l.selected==11 && l.title(l.selected)=="Number 9");l.step(1);CHECK(l.selected==0);
    l.reset();l.append("ФИ"); CHECK(l.count()==2 && l.title(0)=="Alpha" && l.title(1)=="Beta");
    l.backspace();CHECK(l.query=="Ф");l.step(-1);CHECK(l.selected==1);
    entry(user/"beta.desktop","Name=Replaced\n");
    std::string err; CHECK(!l.launch("nonexistent-rift",err) && !err.empty());
    l.reset();l.append("practice");CHECK(l.count()==1 && l.title(0)=="Nested");
    l.reset();l.append("org.example.FP");CHECK(l.count()==1 && l.title(0)=="Flatpak export");
    l.reset();l.append("exec fallback");CHECK(l.count()==1);
    l.reset();l.append("masked");CHECK(!l.count());
    l.reset();l.append("wrong");CHECK(!l.count());
    l.reset();l.append("outside");CHECK(!l.count());
    entry(user/"new.desktop","Name=Installed later\n");
    l.reset();l.append("later");CHECK(!l.count());
    l.snapshot();l.append("later");CHECK(l.count()==1);
    auto png=data/"icons/hicolor/32x32/apps/qa.png";
    fs::create_directories(png.parent_path());
    auto* sample=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,16,16);
    CHECK(cairo_surface_write_to_png(sample,png.c_str())==CAIRO_STATUS_SUCCESS); cairo_surface_destroy(sample);
    const auto test_icon=[&](const std::string& name){
        entry(user/"image.desktop","Name=Icon fixture\nIcon="+name+"\n");
        l.snapshot();l.append("icon fixture"); return l.count()==1 && l.icon(0);
    };
    CHECK(test_icon("qa"));CHECK(test_icon(png.string()));
    CHECK(!test_icon("bad/name")); CHECK(!test_icon("https://example.invalid/x.png"));
    auto outside=home/"outside.png";fs::copy_file(png,outside);
    CHECK(!test_icon(outside.string()));
    auto parent=png.parent_path();
    fs::create_symlink(outside,parent/"escape.png");CHECK(!test_icon("escape"));
    fs::copy_file(png,parent/"huge.png");fs::resize_file(parent/"huge.png",524289);CHECK(!test_icon("huge"));
    fs::copy_file(png,parent/"huge-dims.png");
    { std::fstream f(parent/"huge-dims.png",std::ios::in|std::ios::out|std::ios::binary);
      f.seekp(16);f.put(127); }
    CHECK(!test_icon("huge-dims"));
    mkfifo((parent/"pipe.png").c_str(),0600);CHECK(!test_icon("pipe"));
    chmod(png.c_str(),0666);CHECK(!test_icon("qa"));
}
