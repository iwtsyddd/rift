#include "launcher_tools.hpp"
#ifdef RIFT_ENABLE_CALCULATOR
#include <algorithm>
#include <charconv>
#include <cmath>
#endif
#ifdef RIFT_ENABLE_EMOJI
#include <glib.h>
#include <memory>
#endif

namespace rift::eidos {
#if defined(RIFT_ENABLE_CALCULATOR) || defined(RIFT_ENABLE_EMOJI)
namespace {
constexpr std::string_view whitespace = " \t\r\n";
std::string_view trim(std::string_view s) {
    auto begin=s.find_first_not_of(whitespace);
    return begin==s.npos ? std::string_view{} : s.substr(begin,s.find_last_not_of(whitespace)-begin+1);
}

#ifdef RIFT_ENABLE_CALCULATOR
// A bounded grammar: sum -> product -> signed number or parenthesized sum.
// from_chars/to_chars are locale-independent; no scripting runtime is involved.
class Calculator {
    std::string_view text;
    char peek() { text.remove_prefix(std::min(text.find_first_not_of(whitespace),text.size()));
        return text.empty() ? '\0' : text.front(); }
    void fail(std::string_view msg) { if (error.empty()) error=msg; }
    double atom(unsigned depth) {
        bool minus=false;
        while (peek()=='+' || peek()=='-') {
            if (text.front()=='-') minus=!minus;
            text.remove_prefix(1);
        }
        double value{};
        const auto c=peek();
        if (c=='(') {
            if (depth>=24) { fail("Too many nested parentheses"); return 0; }
            text.remove_prefix(1);
            value=sum(depth+1);
            if (peek()!=')') fail("Missing closing parenthesis");
            else text.remove_prefix(1);
        } else if (c=='.' || (c>='0' && c<='9')) {
            auto [end,ec]=std::from_chars(text.data(),text.data()+text.size(),value);
            if (ec==std::errc::result_out_of_range) fail("Number is out of range");
            else if (ec!=std::errc{}) fail("Expected a decimal number");
            text.remove_prefix(static_cast<std::size_t>(end-text.data()));
        } else fail("Expected a number or (expression)");
        return minus ? -value : value;
    }
    double product(unsigned depth) {
        double left=atom(depth);
        while (error.empty() && (peek()=='*' || peek()=='/')) {
            char op=text.front(); text.remove_prefix(1);
            double right=atom(depth);
            if (!error.empty()) break;
            if (op=='/' && right==0.) { fail("Cannot divide by zero"); break; }
            left=op=='*' ? left*right : left/right;
            if (!std::isfinite(left)) fail("Result is out of range");
        }
        return left;
    }
    double sum(unsigned depth) {
        auto left=product(depth);
        while (error.empty() && (peek()=='+' || peek()=='-')) {
            char op=text.front(); text.remove_prefix(1);
            auto right=product(depth);
            left=op=='+' ? left+right : left-right;
            if (!std::isfinite(left)) fail("Result is out of range");
        }
        return left;
    }
public:
    std::string_view error;
    explicit Calculator(std::string_view s): text(s) {}
    std::string result() {
        if (text.size()>256) { fail("Expression is too long"); return {}; }
        const double value=sum(0);
        if (peek()!='\0' || !text.empty()) fail("Use numbers and + - * / ( )");
        if (!error.empty()) return {};
        char buf[64];
        auto [end,ec]=std::to_chars(buf,buf+sizeof buf,value==0. ? 0. : value,std::chars_format::general,15);
        if (ec!=std::errc{}) { fail("Result is out of range"); return {}; }
        return {buf,end};
    }
};
#endif
#ifdef RIFT_ENABLE_EMOJI
struct Emoji { const char *glyph,*name,*keywords; };
// Deliberately small, built-in, searchable offline. Aliases need not be unique.
constexpr Emoji emojis[]{
    {"😀","Grin","smile happy joy улыбка радость"},{"😂","Laugh","tears funny lol смех слезы"},
    {"❤️","Heart","love red сердце любовь"},{"👍","Thumbs up","like yes ok лайк класс да"},
    {"👋","Wave","hello bye hand привет пока рука"},{"🔥","Fire","flame hot огонь жар"},
    {"🎉","Party","celebrate tada праздник ура"},{"😊","Blush","smile shy улыбка смущение"},
    {"🥰","Loved","hearts smile любовь"},{"😍","Heart eyes","love восторг"},
    {"😘","Kiss","love поцелуй"},{"😎","Cool","sunglasses круто очки"},
    {"🤔","Thinking","think question думаю вопрос"},{"🙃","Upside down","irony ирония"},
    {"🥲","Happy tear","smile слеза"},{"😭","Cry","sad tears плач слезы"},
    {"😅","Sweat smile","nervous неловко"},{"😴","Sleep","tired сон спать"},
    {"🤯","Mind blown","wow шок"},{"😡","Angry","mad злость"},
    {"💀","Skull","dead череп"},{"👀","Eyes","look глаза"},{"✨","Sparkles","stars искры"},
    {"⭐","Star","favorite звезда"},{"🌙","Moon","night луна ночь"},
    {"☀️","Sun","day солнце"},{"🌈","Rainbow","радуга"},{"⚡","Lightning","power молния"},
    {"🤝","Handshake","deal рукопожатие"},{"👏","Clap","applause хлопки"},
    {"🙏","Thanks","please спасибо прошу"},{"💪","Strong","muscle сила"},
    {"🫶","Heart hands","love руки сердце"},{"👎","Thumbs down","dislike no дизлайк нет"},
    {"👌","Okay","ok хорошо"},{"✌️","Peace","victory мир победа"},
    {"💯","Hundred","perfect сто"},{"✅","Check","yes done готово да галочка"},
    {"❌","Cross","no error нет ошибка"},{"⚠️","Warning","alert внимание"},
    {"🐈","Cat","kitty кот кошка"},{"🐶","Dog","puppy собака пёс"},
    {"🐧","Penguin","linux пингвин линукс"},{"🦊","Fox","лиса"},{"🐸","Frog","лягушка"},
    {"🌻","Sunflower","flower цветок подсолнух"},{"🌲","Tree","forest лес дерево"},
    {"☕","Coffee","drink кофе"},{"🍕","Pizza","food пицца еда"},{"🎂","Cake","birthday торт"},
    {"🎮","Gamepad","gaming игра геймпад"},{"🎵","Music","note музыка нота"},
    {"🎧","Headphones","music audio наушники"},{"🚀","Rocket","space ракета космос"},
    {"💻","Laptop","computer pc компьютер ноутбук"},{"🔧","Wrench","tools ключ инструменты"},
    {"💡","Bulb","idea light идея свет"},{"📌","Pin","mark метка"},
    {"🧡","Orange heart","love сердце"},{"💜","Purple heart","love сердце"},
    {"💙","Blue heart","love сердце"},{"🫡","Salute","respect честь"},
    {"🧑‍💻","Coder","developer code программист код"},{"🏳️‍🌈","Rainbow flag","pride флаг радуга"}
};
#endif
}
#endif
ToolResults search_tools([[maybe_unused]] std::string_view raw) {
#if defined(RIFT_ENABLE_CALCULATOR) || defined(RIFT_ENABLE_EMOJI)
    auto q=trim(raw);
#endif
#ifdef RIFT_ENABLE_EMOJI
    if (q.starts_with(':')) {
        q=trim(q.substr(1));
        ToolResults out{SearchMode::emoji,"No matching emoji",{}};
        if (q.size()>256) return out;
        std::unique_ptr<gchar,decltype(&g_free)> folded{
            g_utf8_casefold(q.empty() ? "" : q.data(),q.size()),g_free};
        std::string_view term(folded.get());
        for (auto [glyph,name,keywords]:emojis) {
            auto words=std::string(name)+" "+keywords;
            for (auto& c:words) if (c>='A' && c<='Z') c=static_cast<char>(c-'A'+'a');
            if (words.find(term)!=words.npos || q==glyph)
                out.rows.push_back({std::string(glyph)+"   "+name,glyph});
        }
        return out;
    }
#endif
#ifdef RIFT_ENABLE_CALCULATOR
    // A numeric app name (e.g. "2048") is still a regular app search.
    bool explicit_mode=q.starts_with('=');
    if (!explicit_mode && (q.find_first_of("+*/-()")==q.npos ||
        q.find_first_of("0123456789")==q.npos ||
        q.find_first_not_of("0123456789.eE+*/-() \t")!=q.npos)) return {};
    if (explicit_mode) q=trim(q.substr(1));
    ToolResults out{SearchMode::calculator,"Type a calculation like (2 + 3) * 4",{}};
    if (!q.empty()) {
        Calculator calc(q);
        auto result=calc.result();
        if (calc.error.empty()) out.rows.push_back({result,result});
        else out.notice=calc.error;
    }
    return out;
#else
    return {};
#endif
}
}
