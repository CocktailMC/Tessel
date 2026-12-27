#pragma once
#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace tessel {
struct Tile {
    uint32_t layer=0;
    int x=0,y=0;
    uint64_t generation=0;
};

// Each shelf belongs to one array layer. A generation change invalidates all
// references to the old contents without walking the font caches.
class Atlas {
    struct Page {
        int x=0,y=0,row=0;
        uint64_t generation=1,lastUse=0;
        bool pinned=false;

        void reset() {
            auto next=generation+1;
            *this=Page{};
            generation=next;
        }
    };
    std::vector<Page> pages;
    uint64_t clock=0;

    bool append(uint32_t layer,int w,int h,Tile& tile) {
        auto& page=pages[layer];
        int x=page.x,y=page.y,row=page.row;
        if (x+w>side) { x=0; y+=row; row=0; }
        if (y+h>side) return false;
        tile={layer,x,y,page.generation};
        page.x=x+w;
        page.y=y;
        page.row=std::max(row,h);
        touch(tile);
        return true;
    }

public:
    const int side;
    uint32_t layers;
    Atlas(int dimension,uint32_t count):side(dimension),layers(count) {
        if (side<1 || side>4096 || !count || count>256)
            throw std::invalid_argument("Invalid atlas dimensions");
        pages.resize(count);
    }

    // Replacing the backing image discards old coordinates, including tiles
    // retained in the CPU font cache outside the current frame.
    void grow(uint32_t count) {
        if (count<layers || count>256) throw std::invalid_argument("Invalid atlas growth");
        pages.resize(count);
        layers=count;
        clear();
    }

    void begin() {
        for (auto& page:pages) page.pinned=false;
    }
    void clear() {
        for (auto& page:pages) page.reset();
    }
    bool resident(const Tile& tile) const {
        return tile.layer<layers && pages[tile.layer].generation==tile.generation;
    }
    void pin(const Tile& tile) {
        if (resident(tile)) pages[tile.layer].pinned=true;
    }
    void touch(const Tile& tile) {
        auto& page=pages[tile.layer];
        page.pinned=true;
        page.lastUse=++clock;
    }

    bool allocate(int w,int h,Tile& tile) {
        if (w<=0 || h<=0 || w>side || h>side)
            throw std::runtime_error("Glyph does not fit an atlas page");
        // Prefer already referenced pages, then any free space, then cold pages.
        uint32_t victim=layers;
        for (bool pinned:{true,false}) {
            for (uint32_t i=0;i<layers;++i) {
                auto& page=pages[i];
                if (page.pinned!=pinned) continue;
                if (append(i,w,h,tile)) return true;
                if (!pinned && (victim==layers || page.lastUse<pages[victim].lastUse))
                    victim=i;
            }
        }
        if (victim==layers) return false;
        pages[victim].reset();
        return append(victim,w,h,tile);
    }
};
}
