#include "launcher_tools.hpp"
#include <iostream>
using namespace rift::eidos;
#define CHECK(test) do { if (!(test)) { std::cerr << __LINE__ << ": " #test "\n"; return 1; } } while (0)
int main() {
#ifdef RIFT_ENABLE_CALCULATOR
    struct Example { const char *input,*value; };
    for (auto [input,value]:{Example{"2+3*4","14"},{"=(2+3)*4","20"},{"=20/5/2","2"},
         {"=2--3","5"},{"=  1 + -(2 * -3.5) ","8"},{"=0/5","0"},{"=-0","0"},
         {"=.1+.2","0.3"},{"=1e2/4","25"},{"=8/(-2)","-4"},{"= 5 - 2 - 1","2"}}) {
        auto r=search_tools(input);
        CHECK(r.mode==SearchMode::calculator && r.rows.size()==1);
        CHECK(r.rows[0].value==value && r.rows[0].label==value);
    }
    for (auto input:{"=1/0","=0/0","=9/(-0)","=1+","=(2","=3 4","=1**4","=5%2",
        "=pow(2,3)","=nan","=1e308*1e308","=1e9999","=;ls","=(2+3))","=.","="}) {
        auto r=search_tools(input);
        CHECK(r.mode==SearchMode::calculator && r.rows.empty() && !r.notice.empty());
    }
    CHECK(search_tools("=1/0").notice=="Cannot divide by zero");
    CHECK(search_tools("="+std::string(25,'(')+"2"+std::string(25,')')).rows.empty());
    CHECK(search_tools("="+std::string(257,'1')).rows.empty());
#else
    for (auto term:{"=1+2","2+3*4","="}) {
        auto r=search_tools(term);
        CHECK(r.mode==SearchMode::apps && r.rows.empty() && r.notice.empty());
    }
#endif
    for (auto term:{"","  ","2","2048","foo-2","firefox","3d-printer","c++"})
        CHECK(search_tools(term).mode==SearchMode::apps);
#ifdef RIFT_ENABLE_EMOJI
    auto all=search_tools(":");
    CHECK(all.mode==SearchMode::emoji && all.rows.size()>=48);
    for (auto term:{":wave",": WAVE",":ПрИвЕт",":👋"}) {
        auto r=search_tools(term);
        CHECK(r.rows.size()==1 && r.rows[0].value=="👋" && r.rows[0].label.find("Wave")!=std::string::npos);
    }
    CHECK(search_tools(":heart").rows.size()>1);
    CHECK(search_tools(":coder").rows.front().value=="🧑‍💻");
    CHECK(search_tools(":not-an-emoji").rows.empty());
#else
    for (auto term:{":",":wave",":👋"}) {
        auto r=search_tools(term);
        CHECK(r.mode==SearchMode::apps && r.rows.empty() && r.notice.empty());
    }
#endif
}
