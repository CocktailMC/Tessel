#include "atlas.hpp"
#include <cstdlib>

using namespace tessel;
void expect(bool ok) { if (!ok) std::abort(); }

int main() {
    Atlas atlas(8,2);
    Tile a,b,c,d,e;
    expect(atlas.allocate(4,4,a));
    expect(atlas.allocate(4,4,b));
    expect(atlas.allocate(8,4,c));
    expect(a.layer==b.layer && b.x==4 && c.y==4);
    expect(atlas.allocate(8,8,d) && d.layer!=a.layer);
    expect(!atlas.allocate(1,1,e)); // Both pages pinned.
    atlas.begin();
    atlas.touch(a);
    atlas.begin();
    expect(atlas.allocate(8,8,e));
    expect(e.layer==d.layer && !atlas.resident(d) && atlas.resident(b));
    atlas.begin();
    atlas.pin(c); // Protect the older page until the end of this frame.
    expect(atlas.allocate(8,8,d) && !atlas.resident(e));
    atlas.begin();
    expect(atlas.allocate(8,8,e));
    expect(!atlas.resident(a) && !atlas.resident(b) && !atlas.resident(c));
    atlas.grow(4);
    expect(atlas.layers==4 && !atlas.resident(d) && !atlas.resident(e));
    for (unsigned i=0;i<4;++i) expect(atlas.allocate(8,8,a) && a.layer==i);
    expect(!atlas.allocate(8,8,b));
    atlas.clear();
    expect(!atlas.resident(d) && !atlas.resident(e));
    try { atlas.allocate(9,1,a); return 1; }
    catch (const std::runtime_error&) {}
}
