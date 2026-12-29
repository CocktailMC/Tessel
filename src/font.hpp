#pragma once
#include "renderer.hpp"
#include <tessel/layout.hpp>
#include <SDL3_ttf/SDL_ttf.h>
#include <algorithm>
#include <array>
#include <list>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace tessel::detail {
inline std::vector<std::string> fontPaths(const char* primary,std::string_view fallbacks) {
#ifdef _WIN32
    constexpr char separator=';';
#else
    constexpr char separator=':';
#endif
    std::vector<std::string> paths{primary};
    while (!fallbacks.empty()) {
        auto end=fallbacks.find(separator);
        auto path=fallbacks.substr(0,end);
        if (!path.empty() && std::find(paths.begin(),paths.end(),path)==paths.end())
            paths.emplace_back(path);
        if (end==fallbacks.npos) break;
        fallbacks.remove_prefix(end+1);
    }
    return paths;
}

// One immutable font order per window, one glyph cache per pixel size.
// Measuring, hit testing and drawing must all resolve a scalar identically.
class Font {
public:
    struct Image {
        std::shared_ptr<Texture> texture;
        int offset;
    };
private:
    using Face=std::unique_ptr<TTF_Font,decltype(&TTF_CloseFont)>;
    const std::vector<std::string> paths;
    int pixels;
    std::vector<Face> faces;
    struct Glyph {
        TTF_Font* face;
        char32_t code;
        int advance;
    };
    // Measuring a long label should never evict a texture. Cache the last
    // resolution in each bucket, checking the full scalar on every hit.
    struct Measurement { char32_t input; Glyph glyph; };
    std::array<Measurement,128> measured{};
    struct Entry {
        Image image;
        std::list<char32_t>::iterator age;
    };
    std::list<char32_t> recent;
    std::map<char32_t,Entry> cache;

    TTF_Font* open(std::size_t i) {
        if (i==faces.size()) {
            Face face(TTF_OpenFont(paths.at(i).c_str(),float(pixels)),TTF_CloseFont);
            if (!face) {
                if (!i) throw std::runtime_error(SDL_GetError());
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,"Skipping fallback font %s: %s",
                            paths[i].c_str(),SDL_GetError());
            }
            // Remember failed opens too. Do not retry for every missing scalar.
            faces.push_back(std::move(face));
        }
        return faces[i].get();
    }
    Glyph lookup(char32_t cp) {
        auto& slot=measured[cp%measured.size()];
        if (slot.input!=cp || !slot.glyph.face) slot={cp,resolve(cp)};
        return slot.glyph;
    }
    Glyph resolve(char32_t cp) {
        for (std::size_t i=0;i<paths.size();++i) {
            auto* face=open(i);
            if (!face || !TTF_FontHasGlyph(face,cp)) continue;
            int bottom,top,advance;
            if (!TTF_GetGlyphMetrics(face,cp,nullptr,nullptr,&bottom,&top,&advance)) {
                if (i) continue;
                throw std::runtime_error(SDL_GetError());
            }
            // A color-only face can advertise a glyph with no outline in
            // SDL_ttf. Keep looking instead of reserving an empty ink box.
            if (i && top==bottom && !blank(cp)) continue;
            return {face,cp,advance};
        }
        // All missing scalars share one entry, including the texture.
        if (cp!=U'?') return lookup(U'?');
        int advance;
        if (!TTF_GetGlyphMetrics(faces[0].get(),cp,nullptr,nullptr,nullptr,nullptr,&advance))
            throw std::runtime_error(SDL_GetError());
        return {faces[0].get(),cp,advance};
    }
    static bool blank(char32_t cp) {
        return cp==U' ' || cp==0xa0 || cp==0x1680 || (cp>=0x2000 && cp<=0x200a) ||
               cp==0x202f || cp==0x205f || cp==0x3000;
    }
public:
    Font(const std::vector<std::string>& files,int px):paths(files),pixels(px) { open(0); }
    int lineSkip() const { return std::max(1,TTF_GetFontLineSkip(faces.front().get())); }
    Metrics measure(char32_t prev,char32_t cp) {
        auto glyph=lookup(cp);
        int kern=0;
        if (prev) {
            auto left=lookup(prev);
            if (left.face==glyph.face)
                TTF_GetGlyphKerning(glyph.face,left.code,glyph.code,&kern);
        }
        return {glyph.advance+kern,kern};
    }
    Image image(Renderer& renderer,char32_t cp) {
        auto glyph=lookup(cp);
        if (auto it=cache.find(glyph.code); it!=cache.end()) {
            recent.splice(recent.begin(),recent,it->second.age);
            return it->second.image;
        }
        std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> surface(
            TTF_RenderGlyph_Blended(glyph.face,glyph.code,{255,255,255,255}),SDL_DestroySurface);
        if (!surface) throw std::runtime_error(SDL_GetError());
        // Keep the primary baseline and line spacing even for taller faces.
        Image image{renderer.upload(surface.get()),
                    TTF_GetFontAscent(faces.front().get())-TTF_GetFontAscent(glyph.face)};
        recent.push_front(glyph.code);
        cache.emplace(glyph.code,Entry{image,recent.begin()});
        if (cache.size()>1024) {
            cache.erase(recent.back());
            recent.pop_back();
        }
        return image;
    }
};
}
