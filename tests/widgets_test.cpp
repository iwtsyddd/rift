#include "widgets.hpp"
#include "widget_service.hpp"
#include "eidos.hpp"
#include <chrono>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <poll.h>
#include <cairo.h>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>
using namespace rift::eidos;
using namespace std::chrono;
namespace fs = std::filesystem;
#define CHECK(v) do { if (!(v)) throw std::runtime_error("failed line "+std::to_string(__LINE__)+": " #v); } while (0)
namespace {
void put(const fs::path& path, const std::string& value) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path); out << value; out.close();
    CHECK(bool(out));
}
std::vector<Widget> receive(WidgetService& s) {
    pollfd p{s.fd(),POLLIN,0}; CHECK(poll(&p,1,2000)==1); return s.consume();
}
void specs() {
    Sample sample{Signal::On,Signal::Off,10,5};
    std::vector<WidgetSpec> s;
    std::string error;
    CHECK(widget_config(default_widgets,sample,s,error) && s.size()==2);
    CHECK(s[0].item.state==Signal::On && s[1].item.state==Signal::Off);
    CHECK(widget_config("return {{text='T'..status.minute,icon='★',state=status.wifi},"
                        "{python='meter.py',every=5}}",sample,s,error));
    CHECK(s[0].item.text=="T5" && s[0].item.icon=="★" && s[1].python=="meter.py");
    for (auto bad : {"return os.execute('x')","return {load('')}","while true do end",
                     "local a='xxx'; while true do a=a..a end","return {1}","return {[19]='wifi'}",
                     "return {nil,'wifi'}","return {x='wifi'}","return {{state='error'}}",
                     "return {{text='abc\\0d'}}","return {{text='hello\\nthere'}}","return {{oops=true}}",
                     "return {{image='../bad'}}","return {{python='/tmp/code.py'}}","return {{python='../code.py'}}",
                     "return {{python='a.py',every=0}}","return {{python='a.py'},{python='b.py'},{python='c.py'}}"})
        CHECK(!widget_config(bad,sample,s,error) && s.size()==2 && s[0].item.text=="T5");
    CHECK(widget_config("return {}",sample,s,error) && s.empty());
}
void system_test(const fs::path& root) {
    auto read = [&]{ return read_status(root.string()); };
    CHECK(read().wifi==Signal::Unknown && read().bluetooth==Signal::Unknown);
    put(root/"net/eth/operstate","up\n");
    fs::create_directories(root/"net/radio/wireless");
    put(root/"net/radio/operstate","down\n");
    put(root/"rfkill/bt/type","bluetooth\n"); put(root/"rfkill/bt/soft","1\n"); put(root/"rfkill/bt/hard","0\n");
    CHECK(read().wifi==Signal::Off && read().bluetooth==Signal::Off);
    fs::create_directories(root/"net/another/phy80211");
    put(root/"net/another/operstate","unknown\n"); put(root/"net/another/carrier","1\n");
    put(root/"rfkill/bt/soft","0\n"); CHECK(read().bluetooth==Signal::On && read().wifi==Signal::On);
    put(root/"rfkill/bt/hard","1\n"); CHECK(read().bluetooth==Signal::Off);
}
void icon_test(const fs::path& dir) {
    auto root = dir/"data";
    CHECK(setenv("XDG_DATA_HOME",root.c_str(),1)==0);
    auto path = root/"icons"/"hicolor"/"24x24"/"status"/"test-battery.png";
    fs::create_directories(path.parent_path());
    auto* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32,16,16);
    auto* cr = cairo_create(surface); cairo_set_source_rgb(cr,1,0,0); cairo_paint(cr); cairo_destroy(cr);
    CHECK(cairo_surface_write_to_png(surface,path.c_str())==CAIRO_STATUS_SUCCESS); cairo_surface_destroy(surface);
    auto config = dir/"icons.lua"; put(config,"return {{image='test-battery',icon='*'}}");
    WidgetService svc; CHECK(svc.start(config,dir/"sys",false));
    auto snapshot=receive(svc); CHECK(snapshot.size()==1 && snapshot[0].image);
    auto panel = render(160,28,Style{},{},snapshot); CHECK(panel.argb[14*160+140]==0xffff0000);
    CHECK(chmod(path.c_str(),0666)==0); svc.reload(); snapshot=receive(svc);
    CHECK(!snapshot[0].image && snapshot[0].icon=="*");
}
void quick_worker(const fs::path& dir) {
    auto config=dir/"quick-test.lua";
    put(config,"return {'wifi',quick={{kind='music',on='note.svg',off='paused.svg'}}}");
    auto icons=dir/"data"/"pixmaps";
    for(auto name:{"note.svg","paused.svg"})put(icons/name,"<svg xmlns='http://www.w3.org/2000/svg' width='24' height='24'><rect width='24' height='24' fill='red'/></svg>");
    std::atomic_int queries{},writes{};bool playing=true;
    WidgetService svc([&](const Args& a)->Reply{
        ++queries;
        if(a==Args{"playerctl","--list-all"})return "test";
        if(a.back()=="status")return playing?"Playing":"Paused";
        if(a.back()=="xesam:title")return "Sample";
        if(a==Args{"playerctl","--player","test","play-pause"}){++writes;playing=!playing;return "";}
        return {};
    });
    CHECK(svc.start(config,dir/"quick-sys",false));
    receive(svc);CHECK(queries==0 && !svc.activate({"untrusted"}));
    svc.show(true);receive(svc);
    std::vector<Card> c;std::string note;bool ready;svc.snapshot(c,ready,note);
    CHECK(ready && c.size()==1 && c[0].value=="Sample" && c[0].state==Signal::On && queries==3);
#ifdef RIFT_ENABLE_SVG
    CHECK(c[0].image);
    auto previous=c[0].image;
#endif
    CHECK(!svc.activate({"not","in","snapshot"}));
    CHECK(svc.activate(c[0].buttons[1].command));receive(svc);svc.snapshot(c,ready,note);
    CHECK(ready && writes==1 && c[0].state==Signal::Off);
#ifdef RIFT_ENABLE_SVG
    CHECK(c[0].image && c[0].image!=previous);
#endif
    auto action=c[0].buttons[1].command;
    put(config,"return {'wifi',quick={width=250,cards={{kind='music',title='MPRIS',controls={'next'}}}}}");
    svc.reload(); receive(svc);
    QuickStyle presentation;
    svc.snapshot(c,ready,note,&presentation);
    CHECK(ready && presentation.width==250 && c.size()==1 && c[0].title=="MPRIS");
    CHECK(c[0].buttons.size()==1 && c[0].buttons[0].id==ControlId::Next && !svc.activate(action));
    put(config,"return {'bluetooth',quick={width=0}}");svc.reload();
    auto old_strip=receive(svc);svc.snapshot(c,ready,note,&presentation);
    CHECK(ready && presentation==QuickStyle{} && c.size()==4 && c[0].kind==Kind::Audio);
    CHECK(old_strip.size()==1 && old_strip[0].icon=="wifi" && writes==1);

    const auto radio=dir/"quick-sys/net/radio/operstate";
    fs::create_directories(radio.parent_path()/"wireless");
    put(radio,"down");
    put(config,"if status.wifi=='on' then return {quick={'bad'}} end "
               "return {{text='last good strip'},quick={'music'}}");
    svc.reload(); CHECK(receive(svc)[0].text=="last good strip");
    put(radio,"up"); svc.show(true);
    CHECK(receive(svc)[0].text=="last good strip");
    svc.snapshot(c,ready,note,&presentation);
    CHECK(ready && presentation==QuickStyle{} && c.size()==4);
    put(radio,"down"); svc.show(true); receive(svc);
    svc.snapshot(c,ready,note,&presentation);
    CHECK(ready && c.size()==1 && c[0].kind==Kind::Music);

    fs::remove(config); svc.reload();
    CHECK(receive(svc).size()==2);
    svc.show(false);CHECK(!svc.activate(action));
    auto before=queries.load();svc.reload();std::this_thread::sleep_for(milliseconds(80));
    CHECK(before==queries && writes==1);
}
void adapters(const fs::path& dir) {
#ifdef RIFT_ENABLE_PYTHON_WIDGETS
    auto t = steady_clock::now();
    CHECK(!python_sample("import time; time.sleep(8)") && steady_clock::now()-t < seconds(2));
    CHECK(!python_sample("print('x'*30000)"));
    CHECK(!python_sample("print('multiple\\nlines')"));
    CHECK(!python_sample("import sys; sys.exit(2)"));
    CHECK(python_sample("import os;print('OK' if len(os.environ)<=3 else 'leak')")=="OK");
#endif
    auto config = dir/"widgets.lua", adapter = dir/"widgets"/"meter.py", sentinel = dir/"ran";
    put(adapter,"from pathlib import Path\nPath('"+sentinel.string()+"').touch()\nprint('test')\n");
    put(config,"return {{python='meter.py',text='disabled'}}");
    { WidgetService s; CHECK(s.start(config,dir/"sys",false));
      auto next=receive(s); CHECK(next.size()==1 && next[0].text=="disabled" && next[0].state==Signal::Unknown);
      CHECK(!fs::exists(sentinel)); }
#ifdef RIFT_ENABLE_PYTHON_WIDGETS
    { WidgetService s; CHECK(s.start(config,dir/"sys",true)); auto next=receive(s);
      CHECK(next.size()==1 && next[0].text=="test" && fs::exists(sentinel));
      CHECK(chmod(adapter.c_str(),0666)==0); s.reload();
      CHECK(receive(s)[0].text=="disabled");
      fs::remove(adapter); fs::create_symlink(sentinel,adapter); s.reload();
      pollfd p{s.fd(),POLLIN,0}; CHECK(poll(&p,1,150)==0);
      put(config,"return {{text='saved'}}"); s.reload(); CHECK(receive(s)[0].text=="saved");
      put(config,"while true do end"); s.reload(); CHECK(poll(&p,1,150)==0 && s.consume()[0].text=="saved");
      fs::remove(config); s.reload(); CHECK(receive(s).size()==2);
    }
#else
    // A portable config still works; runtime opt-in cannot enable a compiled-out adapter.
    { WidgetService s; CHECK(s.start(config,dir/"sys",true));
      auto next=receive(s); CHECK(next.size()==1 && next[0].text=="disabled" && next[0].state==Signal::Unknown);
      CHECK(!fs::exists(sentinel));
      put(config,"return {'wifi', {python='meter.py'}}"); s.reload();
      next=receive(s); CHECK(next.size()==2 && next[0].icon=="wifi" && next[1].text=="?");
      CHECK(!fs::exists(sentinel));
    }
#endif
}
}
int main(int argc,char** argv) {
    try {
        if (argc==4) {
            auto pixels = render(std::stoi(argv[2]),28,Style{},{},{{"wifi","",Signal::Off},
                {"bluetooth","",Signal::On},{"","LUA70",Signal::On},{"",argv[3],Signal::On}});
            std::ofstream out(argv[1],std::ios::binary);
            out << "P6\n" << pixels.width << ' ' << pixels.height << "\n255\n";
            for (auto v:pixels.argb) for (auto i:{16,8,0}) out.put(static_cast<char>(v>>i));
            out.close(); return !out;
        }
        CHECK(argc==1);
        char tmp[]="/tmp/rift-widget-test-XXXXXX";
        CHECK(mkdtemp(tmp)); fs::path dir(tmp);
        struct Cleanup { fs::path dir; ~Cleanup(){ fs::remove_all(dir); } } cleanup{dir};
        specs(); system_test(dir/"sys"); icon_test(dir); quick_worker(dir); adapters(dir);
        auto a=render(180,28,Style{},{},{{"wifi","",Signal::Off}});
        auto b=render(180,28,Style{},{},{{"wifi","",Signal::On}});
        CHECK(a.argb!=b.argb && b.argb!=render(180,28,Style{},{}).argb);
        CHECK(render(1,1,Style{},{},{{"","long"}}).argb.size()==1);
        std::puts("widget status, Lua bounds, Python adapter policy, atomic reload and rendering PASS");
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
