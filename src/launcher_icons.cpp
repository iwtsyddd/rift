#include "launcher_icons.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <span>
#include <unistd.h>
#ifdef RIFT_ENABLE_SVG
#include <librsvg/rsvg.h>
#include <libxml/parser.h>
#endif

namespace rift::eidos {
namespace {
constexpr int thumb=32;
constexpr std::size_t encoded_limit=512*1024;
using Bytes = std::vector<unsigned char>;
Bytes read_icon(const files::Root& root, const std::filesystem::path& subtree,
                const std::filesystem::path& path, std::size_t limit) {
    // Nonblocking open prevents FIFOs from hanging the compositor, even on replacement.
    const auto rel=path.lexically_relative(root.data/subtree);
    if (rel.empty() || *rel.begin()==".." || access(path.c_str(),F_OK)) return {};
    auto file=files::inspect(root,subtree,path,limit);
    if (!file) return {};
    const int fd=open(file->path.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if (fd<0) return {};
    struct Close { int fd; ~Close(){close(fd);} } guard{fd};
    struct stat st{};
    if (fstat(fd,&st) || !files::unchanged(*file,{file->path,st})) return {};
    std::vector<unsigned char> data(st.st_size);
    std::size_t pos=0;
    while (pos<data.size()) {
        auto n=read(fd,data.data()+pos,data.size()-pos);
        if (n<=0) return {};
        pos+=n;
    }
    if (fstat(fd,&st) || !files::unchanged(*file,{file->path,st})) return {};
    return data;
}
AppIcon png(const Bytes& data) {
    const unsigned char header[]={137,80,78,71,13,10,26,10,0,0,0,13,'I','H','D','R'};
    if (data.size()<33 || std::memcmp(data.data(),header,sizeof(header))) return {};
    auto u32=[&](std::size_t i){ return std::uint32_t(data[i])<<24 | std::uint32_t(data[i+1])<<16 |
        std::uint32_t(data[i+2])<<8 | data[i+3]; };
    auto w=u32(16), h=u32(20);
    if (!w || !h || w>1024 || h>1024) return {};
    // PNG metadata is not needed. Drop ancillary chunks (notably compressed
    // text and ICC profiles) before libpng sees them; keep transparency.
    std::vector<unsigned char> pixels(data.begin(),data.begin()+8);
    bool end=false;
    for (std::size_t pos=8; pos+12<=data.size();) {
        auto len=u32(pos);
        if (len>data.size()-pos-12) return {};
        std::string_view type(reinterpret_cast<const char*>(data.data()+pos+4),4);
        if (pos!=8 && type=="IHDR") return {};
        if (type=="IHDR" || type=="PLTE" || type=="IDAT" || type=="tRNS" || type=="IEND")
            pixels.insert(pixels.end(),data.begin()+pos,data.begin()+pos+12+len);
        else if (!(data[pos+4]&32)) return {};
        pos+=12+len;
        if (type=="IEND") {end=true;break;}
    }
    if (!end) return {};
    std::span<const unsigned char> input(pixels);
    AppIcon image(cairo_image_surface_create_from_png_stream([](void* context,unsigned char* out,unsigned n){
        auto& bytes=*static_cast<std::span<const unsigned char>*>(context);
        if (n>bytes.size()) return CAIRO_STATUS_READ_ERROR;
        std::memcpy(out,bytes.data(),n); bytes=bytes.subspan(n); return CAIRO_STATUS_SUCCESS;
    },&input),cairo_surface_destroy);
    if (cairo_surface_status(image.get())!=CAIRO_STATUS_SUCCESS) return {};
    AppIcon result(cairo_image_surface_create(CAIRO_FORMAT_ARGB32,thumb,thumb),cairo_surface_destroy);
    if (cairo_surface_status(result.get())!=CAIRO_STATUS_SUCCESS) return {};
    auto cr=cairo_create(result.get());
    const double scale=double(thumb)/std::max(w,h);
    cairo_translate(cr,(thumb-w*scale)/2,(thumb-h*scale)/2);
    cairo_scale(cr,scale,scale);
    cairo_set_source_surface(cr,image.get(),0,0); cairo_paint(cr); cairo_destroy(cr);
    return result;
}
#ifdef RIFT_ENABLE_SVG
// Keep SVG on the same trusted-local path as PNG, with a much smaller input
// budget. Restrict it to passive artwork before librsvg sees the document.
constexpr std::size_t svg_limit=96*1024;
constexpr std::string_view svg_ns="http://www.w3.org/2000/svg";
std::string_view xml_text(const xmlChar* s) {
    return s ? reinterpret_cast<const char*>(s) : "";
}
bool ident(char c) {
    return (c>='0' && c<='9') || (c>='a' && c<='z') || (c>='A' && c<='Z') ||
        c=='_' || c=='-' || c=='.';
}
bool fragment(std::string_view value) {
    return value.size()>1 && value.front()=='#' && std::ranges::all_of(value.substr(1),ident);
}
bool passive_css(std::string_view value) {
    // Reject escapes, imports/at-rules, comments, and exotic encodings.
    // The only allowed resource form is a same-document bare fragment.
    if (!std::ranges::all_of(value,[](unsigned char c) {
            return c<127 && (c>=32 || c=='\t' || c=='\n' || c=='\r') &&
                c!='\\' && c!='@';
        }) || value.find("/*")!=value.npos) return false;
    std::string lower(value);
    std::ranges::transform(lower,lower.begin(),[](unsigned char c){ return char(std::tolower(c)); });
    for (std::size_t i=lower.find("url"); i!=lower.npos; i=lower.find("url",i+3)) {
        const auto open=lower.find_first_not_of(" \t\n\r",i+3);
        if (open==lower.npos || lower[open]!='(') continue;
        const auto close=lower.find(')',open+1);
        if (close==lower.npos || !fragment(value.substr(open+1,close-open-1))) return false;
    }
    return true;
}
bool ignored_svg_node(std::string_view name, std::string_view ns) {
    // Drop editor metadata and optional stroke decorations; marker content
    // can otherwise be instantiated for every vertex of a complex path.
    return name=="metadata" || name=="marker" || (!ns.empty() && ns!=svg_ns);
}
bool passive_svg(xmlNode* node, unsigned depth, unsigned& count) {
    constexpr std::array<std::string_view,17> elements{
        "svg","g","defs","path","rect","circle","ellipse","line","polyline","polygon",
        "linearGradient","radialGradient","stop","style","title","desc","clipPath"};
    for (auto* n=node; n; n=n->next) {
        if (n->type==XML_TEXT_NODE || n->type==XML_COMMENT_NODE || n->type==XML_CDATA_SECTION_NODE) continue;
        if (n->type!=XML_ELEMENT_NODE || ++count>512 || depth>24) return false;
        const auto name=xml_text(n->name);
        const auto ns=n->ns ? xml_text(n->ns->href) : std::string_view{};
        // Inkscape and friends embed editor-only data. Remove it (and its
        // children) before giving the document to the renderer.
        if (ignored_svg_node(name,ns)) continue; // stripped after validation
        if (std::ranges::find(elements,name)==elements.end()) return false;
        unsigned attrs=0;
        for (auto* a=n->properties; a; a=a->next) {
            if (++attrs>64) return false;
            const auto key=xml_text(a->name);
            const auto ans=a->ns ? xml_text(a->ns->href) : std::string_view{};
            const bool href=key=="href" && (ans.empty() || ans=="http://www.w3.org/1999/xlink");
            if (!ans.empty() && !href) continue; // stripped after validation (including xml:base)
            if (key.starts_with("on")) return false;
            auto* raw=xmlNodeListGetString(n->doc,a->children,1);
            const auto value=xml_text(raw);
            const bool safe=value.size()<=16*1024 &&
                (href ? (name=="linearGradient" || name=="radialGradient") && fragment(value)
                      : passive_css(value));
            xmlFree(raw);
            if (!safe) return false;
        }
        if (name=="style") {
            auto* raw=xmlNodeGetContent(n);
            const auto value=xml_text(raw);
            const bool safe=value.size()<=4096 && passive_css(value);
            xmlFree(raw);
            if (!safe) return false;
        }
        if (!passive_svg(n->children,depth+1,count)) return false;
    }
    return true;
}
void strip_svg_data(xmlNode* first) {
    for (auto* n=first; n;) {
        auto* next=n->next;
        if (n->type==XML_ELEMENT_NODE) {
            const auto ns=n->ns ? xml_text(n->ns->href) : std::string_view{};
            if (ignored_svg_node(xml_text(n->name),ns)) {
                xmlUnlinkNode(n); xmlFreeNode(n); n=next; continue;
            }
            for (auto* a=n->properties; a;) {
                auto* after=a->next;
                if (a->ns && !(xml_text(a->name)=="href" &&
                               xml_text(a->ns->href)=="http://www.w3.org/1999/xlink"))
                    xmlRemoveProp(a);
                a=after;
            }
            strip_svg_data(n->children);
        }
        n=next;
    }
}
AppIcon svg(const Bytes& data) {
    if (data.empty()) return {};
    const std::string_view bytes(reinterpret_cast<const char*>(data.data()),data.size());
    // Parse UTF-8 only; disable network access, external entities and DTDs.
    if (bytes.find('\0')!=bytes.npos || bytes.find("<!DOCTYPE")!=bytes.npos ||
        !g_utf8_validate(bytes.data(),bytes.size(),nullptr)) return {};
    std::unique_ptr<xmlDoc,decltype(&xmlFreeDoc)> document(xmlReadMemory(bytes.data(),
        static_cast<int>(bytes.size()),nullptr,"UTF-8",XML_PARSE_NONET|XML_PARSE_NOERROR|XML_PARSE_NOWARNING),xmlFreeDoc);
    if (!document || document->intSubset || document->extSubset) return {};
    auto* root=xmlDocGetRootElement(document.get());
    unsigned count=0;
    if (!root || xml_text(root->name)!="svg" || (root->ns && xml_text(root->ns->href)!=svg_ns) ||
        !passive_svg(root,1,count)) return {};
    strip_svg_data(root);
    std::unique_ptr<xmlBuffer,decltype(&xmlBufferFree)> cleaned(xmlBufferCreate(),xmlBufferFree);
    if (!cleaned || xmlNodeDump(cleaned.get(),document.get(),root,0,0)<0) return {};
    // In-memory input deliberately has no base URI. librsvg cannot follow
    // external file references even if a future SVG element passes validation.
    std::unique_ptr<RsvgHandle,decltype(&g_object_unref)> handle(
        rsvg_handle_new_from_data(xmlBufferContent(cleaned.get()),xmlBufferLength(cleaned.get()),nullptr),g_object_unref);
    if (!handle) return {};
    RsvgRectangle view{};
    gboolean has_view=false;
    rsvg_handle_get_intrinsic_dimensions(handle.get(),nullptr,nullptr,nullptr,nullptr,&has_view,&view);
    double width=thumb, height=thumb;
    if (has_view) { width=view.width; height=view.height; }
    else if (!rsvg_handle_get_intrinsic_size_in_pixels(handle.get(),&width,&height)) return {};
    if (!std::isfinite(width) || !std::isfinite(height) || width<0.01 || height<0.01 ||
        width>8192 || height>8192) return {};
    AppIcon result(cairo_image_surface_create(CAIRO_FORMAT_ARGB32,thumb,thumb),cairo_surface_destroy);
    if (cairo_surface_status(result.get())!=CAIRO_STATUS_SUCCESS) return {};
    std::unique_ptr<cairo_t,decltype(&cairo_destroy)> cr(cairo_create(result.get()),cairo_destroy);
    const double scale=double(thumb)/std::max(width,height);
    const RsvgRectangle viewport{(thumb-width*scale)/2,(thumb-height*scale)/2,width*scale,height*scale};
    if (!rsvg_handle_render_document(handle.get(),cr.get(),&viewport,nullptr) ||
        cairo_status(cr.get())!=CAIRO_STATUS_SUCCESS) return {};
    return result;
}
#endif
AppIcon decode(const files::Root& root, const std::filesystem::path& subtree, const std::filesystem::path& path) {
    if (path.extension()==".png") return png(read_icon(root,subtree,path,encoded_limit));
#ifdef RIFT_ENABLE_SVG
    if (path.extension()==".svg") return svg(read_icon(root,subtree,path,svg_limit));
#endif
    return {};
}
}
AppIcon load_app_icon(std::string_view icon, const std::vector<files::Root>& roots) {
    if (icon.empty() || icon.size()>1024) return {};
    const std::filesystem::path name(icon);
    if (name.is_absolute()) {
        for (const auto& root:roots)
            for (auto dir:{"icons","pixmaps"}) if (auto img=decode(root,dir,name)) return img;
        return {};
    }
    if (name.has_parent_path() || name=="." || name=="..") return {};
    std::array<std::filesystem::path,2> names{name,name};
    if (name.extension()==".png" || name.extension()==".svg") names[1].clear();
    else { names[0]+=".png"; names[1]+=".svg"; }
    const auto at=[&](const files::Root& root, const char* subtree, const std::filesystem::path& dir)->AppIcon {
        for (const auto& file:names)
            if (!file.empty()) if (auto image=decode(root,subtree,dir/file)) return image;
        return {};
    };
    for (const auto& root:roots) {
        const auto icons=root.data/"icons";
        for (auto size:{"32x32","32x32@2","24x24","48x48","22x22","16x16","16x16@2","64x64",
            "36x36","72x72","96x96","128x128","192x192","256x256","384x384","512x512",
            "22x22@2","24x24@2","48x48@2","64x64@2","36x36@2","72x72@2","96x96@2",
            "128x128@2","192x192@2","256x256@2","512x512@2","1024x1024","scalable","symbolic"})
            if (auto image=at(root,"icons",icons/"hicolor"/size/"apps")) return image;
        if (auto image=at(root,"pixmaps",root.data/"pixmaps")) return image;
    }
    // A small deterministic fallback, not a dependency on the parent
    // compositor's theme or an unbounded walk through arbitrary themes.
    for (const auto& root:roots) {
        const auto icons=root.data/"icons";
        for (auto theme:{"breeze","breeze-plus","Adwaita","AdwaitaLegacy"}) {
            const auto directory=icons/theme;
            if (access(directory.c_str(),F_OK)) continue;
            const bool breeze=std::string_view(theme).starts_with("breeze");
            for (auto dir:breeze ? std::initializer_list{"apps/32","apps/48","apps/24","apps/64","apps/22",
                                     "apps/16","categories/32","categories/24","categories/22","preferences/32"}
                                 : std::initializer_list{"32x32/apps","48x48/apps","scalable/apps","symbolic/apps"})
                if (auto image=at(root,"icons",directory/dir)) return image;
        }
    }
    return {};
}
}
