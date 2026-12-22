#include "launcher.hpp"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sys/stat.h>
#include <poll.h>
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
            if (std::string_view(argv[1])=="--installed-icons") std::cout<<(l.icon(row) ? "icon " : "none ");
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
    CHECK(l.viewport(4)==0);
    l.page(1); CHECK(l.selected==4 && l.viewport(4)==4);
    l.page(1); CHECK(l.selected==8 && l.viewport(4)==8);
    l.step(1); l.step(-1); CHECK(l.selected==8 && l.viewport(4)==8);
    l.step(-1); CHECK(l.selected==7 && l.viewport(4)==7);
    l.page(1); CHECK(l.selected==11 && l.viewport(4)==8);
    l.page(-1); CHECK(l.selected==7 && l.viewport(4)==4);
    l.jump(true); CHECK(l.selected==11 && l.viewport(6)==6);
    l.step(1); CHECK(l.selected==0 && l.viewport(6)==0);
    l.step(-1); CHECK(l.selected==11 && l.viewport(3)==9);
    l.jump(false); CHECK(l.viewport(3)==0 && l.selected==0);
    l.jump(true); l.append("x"); l.page(1); l.jump(true);
    CHECK(l.count()==0 && l.selected==0 && l.viewport(1)==0);
    l.backspace(); CHECK(l.count()==12 && l.selected==0 && l.viewport(4)==0);
    l.reset(); l.append(":");
#ifdef RIFT_ENABLE_EMOJI
    CHECK(l.mode()==rift::eidos::SearchMode::emoji && l.viewport(5)==0);
    l.jump(true); CHECK(l.selected>5 && l.viewport(5)==l.selected-4);
#else
    CHECK(l.mode()==rift::eidos::SearchMode::apps && l.query==":" && l.copy_value().empty());
#endif
    l.backspace(); CHECK(l.mode()==rift::eidos::SearchMode::apps && l.selected==0 && l.viewport(5)==0);
    l.append("=2+2"); l.page(1);
#ifdef RIFT_ENABLE_CALCULATOR
    CHECK(l.copy_value()=="4" && l.viewport(1)==0);
#else
    CHECK(l.mode()==rift::eidos::SearchMode::apps && l.query=="=2+2" && l.copy_value().empty());
#endif
    l.reset();l.append("ФИ"); CHECK(l.count()==2 && l.title(0)=="Alpha" && l.title(1)=="Beta");
    l.backspace();CHECK(l.query=="Ф");l.step(-1);CHECK(l.selected==1);
    entry(user/"beta.desktop","Name=Replaced\n");
    std::string err; CHECK(!l.launch("nonexistent-rift",false,err) && !err.empty());
    l.reset();l.append("practice");CHECK(l.count()==1 && l.title(0)=="Nested");
    l.reset();l.append("org.example.FP");CHECK(l.count()==1 && l.title(0)=="Flatpak export");
    l.reset();l.append("exec fallback");CHECK(l.count()==1);
    l.reset();l.append("masked");CHECK(!l.count());
    l.reset();l.append("wrong");CHECK(!l.count());
    l.reset();l.append("outside");CHECK(!l.count());
    entry(user/"new.desktop","Name=Installed later\n");
    l.reset();l.append("later");CHECK(!l.count());
    l.snapshot();l.append("later");CHECK(l.count()==1);
    // A real worker publishes through eventfd; rapid cancel/reopen must
    // neither republish a closed snapshot nor erase text typed while scanning.
    CHECK(l.begin_snapshot()); CHECK(l.loading() && !l.count());
    l.append("later"); l.cancel_snapshot();
    CHECK(!l.loading() && !l.count() && !l.consume_snapshot());
    entry(user/"new.desktop","Name=Installed again\n");
    CHECK(l.begin_snapshot()); l.append("number"); l.step(1); l.step(1);
    auto until=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while (l.loading() && std::chrono::steady_clock::now()<until) {
        pollfd event{l.completion_fd(),POLLIN,0};
        if (poll(&event,1,25)>0) l.consume_snapshot();
    }
    CHECK(!l.loading() && l.count()==12 && l.selected==2 && l.title(2)=="Number 10" && l.query=="number");
    l.reset(); l.append("again");
    CHECK(l.count()==1 && l.title(0)=="Installed again");
    entry(user/"new.desktop","Name=Changed while visible\n");
    err.clear(); CHECK(!l.launch("nonexistent-rift",false,err) && !err.empty());
    l.cancel_snapshot(); CHECK(!l.count() && !l.loading());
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
    auto hidpi=data/"icons/hicolor/16x16@2/apps/qa.hidpi.png";
    auto breeze=data/"icons/breeze/apps/48/qa.theme.png";
    for (const auto& dest:{hidpi,breeze}) {
        fs::create_directories(dest.parent_path());
        fs::copy_file(png,dest);
    }
    CHECK(test_icon("qa.hidpi"));CHECK(test_icon("qa.theme.png"));
    auto large=data/"pixmaps/large.png";
    fs::create_directories(large.parent_path());
    sample=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,1024,1024);
    CHECK(cairo_surface_write_to_png(sample,large.c_str())==CAIRO_STATUS_SUCCESS); cairo_surface_destroy(sample);
    CHECK(test_icon("large"));
    chmod(png.c_str(),0666);CHECK(!test_icon("qa"));

    auto scalable=data/"icons/hicolor/scalable/apps";
    fs::create_directories(scalable);
    auto svg=scalable/"qa.vector.svg";
    const std::string begin="<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 32 16\">";
    const std::string good=begin+"<style>.ColorScheme-Text {fill:#ff0000}</style>"
        "<rect class=\"ColorScheme-Text\" width=\"32\" height=\"16\"/></svg>";
    std::ofstream(svg)<<good;
#ifdef RIFT_ENABLE_SVG
    CHECK(test_icon("qa.vector")); CHECK(test_icon(svg.string())); CHECK(test_icon("qa.vector.svg"));
    auto* rendered=l.icon(0);
    CHECK(cairo_image_surface_get_width(rendered)==32 && cairo_image_surface_get_height(rendered)==32);
    cairo_surface_flush(rendered);
    auto* pixels=reinterpret_cast<std::uint32_t*>(cairo_image_surface_get_data(rendered));
    CHECK(pixels[16]==0 && pixels[16*cairo_image_surface_get_stride(rendered)/4+16]==0xffff0000u);
    auto fpr=fp/"exports/share/icons/hicolor/scalable/apps";
    auto fpi=app/"x86_64/stable/commit/files/share/icons/hicolor/scalable/apps/org.example.FP.svg";
    fs::create_directories(fpi.parent_path());fs::create_directories(fpr);
    std::ofstream(fpi)<<good;
    fs::create_symlink(fpi,fpr/"org.example.FP.svg");
    CHECK(test_icon("org.example.FP"));
    std::ofstream(home/"outside.svg")<<good;
    fs::create_symlink(home/"outside.svg",scalable/"outside.svg");
    CHECK(!test_icon("outside")); CHECK(!test_icon((home/"outside.svg").string()));
    const auto rejected=[&](std::string value) {
        std::ofstream(scalable/"rejected.svg")<<value;
        return !test_icon("rejected");
    };
    CHECK(rejected("<!DOCTYPE svg [<!ENTITY x SYSTEM 'file:///etc/hostname'>]>"+begin+"&x;</svg>"));
    CHECK(rejected(begin+"<image href='file:///etc/hostname'/></svg>"));
    CHECK(rejected(begin+"<style>@import 'https://example.invalid/x';</style></svg>"));
    CHECK(rejected(begin+"<rect style='fill:url(https://example.invalid/x)'/></svg>"));
    CHECK(rejected(begin+"<defs><linearGradient href='file:///etc/hostname'/></defs></svg>"));
    CHECK(rejected(begin+"<use href='#loop' id='loop'/></svg>"));
    CHECK(rejected(begin+std::string(98304,' ')+"</svg>"));
    CHECK(rejected("<svg viewBox='0 0 1000000000 1'><path d='M0 0h1v1z'/></svg>"));
#else
    CHECK(!test_icon("qa.vector")); CHECK(!test_icon(svg.string()));
#endif
}
