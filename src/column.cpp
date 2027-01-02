#include <tessel/column.hpp>
#include <algorithm>
#include <array>
#include "action_key.hpp"
#include "boxes.hpp"
#include "debug_text.hpp"
#include "drawing.hpp"
#include "editor.hpp"
#include "layers.hpp"
#include "list_gesture.hpp"
#include "list_hints.hpp"
#include "selection_button.hpp"
#include "two_way.hpp"
#include <cmath>
#include <fstream>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace tessel {
namespace {
constexpr auto keyRange = std::uint64_t{1} << 32;
enum class Action { Press, ReleaseInside, ReleaseOutside, Keyboard, Invoke, Cancel };
bool dimension(float x) { return std::isfinite(x) && x >= 0 && x < 1e7f; }
bool sameVisual(const RowSnapshot& a, const RowSnapshot& b) {
    auto x = a.bounds, y = b.bounds;
    return x.x==y.x && x.y==y.y && x.w==y.w && x.h==y.h && a.text==b.text &&
           a.name==b.name && a.pixels==b.pixels && a.color==b.color && a.enabled==b.enabled &&
           a.hovered==b.hovered && a.pressed==b.pressed && a.focused==b.focused && a.editor==b.editor &&
           a.selected==b.selected;
}
bool contains(ct_rect r, float x, float y) {
    if (x < r.x || x >= r.x+r.w || y < r.y || y >= r.y+r.h) return false;
    float radius = std::min({9.f, r.w/2, r.h/2});
    float dx = std::max(0.f, std::abs(x-r.x-r.w/2) - (r.w/2-radius));
    float dy = std::max(0.f, std::abs(y-r.y-r.h/2) - (r.h/2-radius));
    return dx*dx + dy*dy <= radius*radius;
}
}

ListModel::ListModel(std::vector<ListItem> rows) {
    if (rows.size()>keyRange) throw std::invalid_argument("too many list items");
    std::unordered_set<std::uint32_t> seen;
    seen.reserve(rows.size());
    for (auto& item : rows)
        if (!seen.insert(item.key).second) throw std::invalid_argument("duplicate list key");
    data = std::make_shared<const std::vector<ListItem>>(std::move(rows));
}
namespace {
constexpr std::string_view bom="\xef\xbb\xbf";

// Searching a path for "/src/" can test every slash in every label. Use
// a small sample to pick a rarer byte instead. The sample only determines
// which byte to check first. It never excludes rows or possible matches.
std::size_t searchOffset(const ListModel& rows,std::string_view query) {
    constexpr std::size_t samples=16, limit=128;
    if (rows.size()<256) return 0;
    std::array<std::uint16_t,256> counts{};
    for (std::size_t i=0;i<samples;++i) {
        std::string_view label=rows.at(i*(rows.size()/samples)).label;
        for (unsigned char c:label.substr(0,limit)) ++counts[c];
    }
    auto frequency=[&](std::size_t i) { return counts[static_cast<unsigned char>(query[i])]; };
    if (frequency(0)<=samples) return 0;
    std::size_t best=0;
    for (std::size_t i=1;i<std::min(query.size(),limit);++i)
        if (frequency(i)<frequency(best)) best=i;
    if (frequency(query.size()-1)<frequency(best)) return query.size()-1;
    return best;
}

// Keep the length constant for short comparisons. For 5–16 bytes, the
// first and last fixed-size blocks cover the whole query and can overlap.
// The caller checks that the whole query fits at this start.
bool matchesAt(const char* start,std::string_view query) {
    using Traits=std::char_traits<char>;
    switch (query.size()) {
        case 2: return Traits::compare(start,query.data(),2)==0;
        case 3: return Traits::compare(start,query.data(),3)==0;
        case 4: return Traits::compare(start,query.data(),4)==0;
        default:
            if (query.size()>=5 && query.size()<=8) {
                auto end=query.size()-4;
                return Traits::compare(start,query.data(),4)==0 &&
                       Traits::compare(start+end,query.data()+end,4)==0;
            }
            if (query.size()>=9 && query.size()<=16) {
                auto end=query.size()-8;
                return Traits::compare(start,query.data(),8)==0 &&
                       Traits::compare(start+end,query.data()+end,8)==0;
            }
            return Traits::compare(start,query.data(),query.size())==0;
    }
}

std::size_t lineCount(std::string_view text,bool last) {
    return std::size_t(std::count(text.begin(),text.end(),'\n'))+
           (last && !text.empty() && !text.ends_with('\n'));
}

// Generated line numbers are unique, so no auxiliary key set is needed.
// Only a label crossing a block boundary needs an intermediate buffer.
struct Lines {
    const std::size_t expected;
    std::vector<ListItem> rows;
    std::string partial;
    explicit Lines(std::size_t count):expected(count) {
        if (count>UINT32_MAX) throw std::invalid_argument("too many lines");
        rows.reserve(count);
    }
    void add(std::string_view tail,bool lf) {
        if (rows.size()>=expected) throw std::runtime_error("list file changed while reading");
        if (!partial.empty()) partial.append(tail);
        auto label=partial.empty() ? tail : std::string_view(partial);
        if (lf && label.ends_with('\r')) label.remove_suffix(1);
        auto key=std::uint32_t(rows.size()+1);
        try { detail::validateText(label); }
        catch (const std::invalid_argument& e) {
            throw std::invalid_argument("line "+std::to_string(key)+": "+e.what());
        }
        if (partial.empty()) rows.push_back({key,std::string(label)});
        else {
            partial.resize(label.size());
            rows.push_back({key,std::move(partial)});
            partial.clear();
        }
    }
    void parse(std::string_view block,bool last) {
        while (!block.empty()) {
            auto end=block.find('\n');
            if (end==block.npos && !last) {
                partial.append(block);
                return;
            }
            add(block.substr(0,end),end!=block.npos);
            if (end==block.npos) break;
            block.remove_prefix(end+1);
        }
    }
};
}

ListModel ListModel::fromLines(std::string_view text) {
    if (text.starts_with(bom)) text.remove_prefix(bom.size());
    if (text.empty()) return {};
    Lines lines(lineCount(text,true));
    lines.parse(text,true);
    ListModel result;
    result.data=std::make_shared<std::vector<ListItem>>(std::move(lines.rows));
    return result;
}

ListModel ListModel::fromFile(const std::filesystem::path& path) {
    return fromFile(path,{});
}
ListModel ListModel::fromFile(const std::filesystem::path& path,std::stop_token stop) {
    if (!std::filesystem::is_regular_file(path)) throw std::runtime_error("expected a regular list file");
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    const std::streamoff size=file.tellg();
    if (size<0) throw std::runtime_error("cannot open list file");
    if (size>INT32_MAX) throw std::invalid_argument("list file too large");

    // Count first to avoid reallocating the row array, especially for short labels.
    // Both passes use the same handle and check for short reads and growth.
    char buffer[64*1024];
    auto scan=[&](auto consume) {
        if (!file.seekg(0)) throw std::runtime_error("cannot rewind list file");
        for (auto left=size;left>0;) {
            if (stop.stop_requested()) throw std::runtime_error("list read cancelled");
            auto n=std::min<std::streamoff>(left,sizeof buffer);
            if (!file.read(buffer,n)) throw std::runtime_error("cannot read list file");
            std::string_view block(buffer,std::size_t(n));
            if (left==size && block.starts_with(bom)) block.remove_prefix(bom.size());
            left-=n;
            consume(block,left==0);
        }
        if (file.peek()!=std::ifstream::traits_type::eof() || file.bad())
            throw std::runtime_error("list file changed or read failed");
    };
    std::size_t count=0;
    scan([&](auto block,bool last){ count+=lineCount(block,last); });
    Lines lines(count);
    scan([&](auto block,bool last){ lines.parse(block,last); });
    if (lines.rows.size()!=count) throw std::runtime_error("list file changed while reading");
    if (!count) return {};
    ListModel result;
    result.data=std::make_shared<std::vector<ListItem>>(std::move(lines.rows));
    return result;
}
const ListItem& ListModel::at(std::size_t i) const {
    if (i>=size()) throw std::out_of_range("list index");
    return (*data)[order ? (*order)[i] : i];
}
std::optional<std::size_t> ListModel::indexOf(std::uint32_t key,
                                             std::optional<std::size_t> sourceIndex) const {
    if (!data) return {};
    // File line numbers also provide a candidate offset. Never assume that
    // a hint survived a model replacement or that a key is a line number.
    auto pos=sourceIndex.value_or(data->size());
    if (pos>=data->size() || (*data)[pos].key!=key) pos=key ? key-1 : data->size();
    if (pos<data->size() && (*data)[pos].key==key) {
        if (!order) return pos;
        // Filtering preserves offset order even for a slice of a slice.
        auto it=std::lower_bound(order->begin(),order->end(),pos);
        if (it!=order->end() && *it==pos) return std::size_t(it-order->begin());
        return {};
    }
    for (std::size_t i=0;i<size();++i)
        if (at(i).key==key) return i;
    return {};
}
bool ListModel::operator==(const ListModel& other) const {
    // Within a single immutable source each offset identifies a unique key.
    if (data==other.data)
        return order==other.order || (order && other.order && *order==*other.order);
    if (size()!=other.size()) return false;
    for (std::size_t i=0;i<size();++i) if (at(i)!=other.at(i)) return false;
    return true;
}
ListModel ListModel::matching(std::string_view query) const {
    if (query.empty()) return *this;
    if (query.size()==1)
        return filter([c=query.front()](const ListItem& item){return item.label.find(c)!=std::string::npos;});
    auto offset=searchOffset(*this,query);
    constexpr std::size_t shortLimit=32;
    if (!offset && query.size()>4 && query.size()<=shortLimit)
        return filter([query](const ListItem& item){return item.label.find(query)!=std::string::npos;});
    std::optional<detail::TwoWaySearch> prepared;
    return filter([query,offset,&prepared](const ListItem& item) {
        std::string_view text=item.label;
        if (text.size()<query.size()) return false;
        // Position i in this window corresponds to a possible start i
        // in the original label. Advance one byte to allow overlaps.
        auto window=text.substr(offset,text.size()-query.size()+1);
        auto byte=query[offset];
        unsigned misses=0;
        for (auto i=window.find(byte);i!=window.npos;i=window.find(byte,i+1)) {
            if (matchesAt(text.data()+i,query)) return true;
            // This row may have a very different byte distribution from
            // the sample. Bound the cost of a poor choice and resume at i+1.
            if (++misses==4) [[unlikely]] {
                if (query.size()<=shortLimit) return text.find(query,i+1)!=text.npos;
                text.remove_prefix(i+1);
                if (text.size()<query.size()) return false;
                // Factor a long pattern once, only if a row needs it.
                if (!prepared) prepared.emplace(query);
                return prepared->contains(text);
            }
        }
        return false;
    });
}
std::size_t ListMatcher::historyBytes() const {
    std::size_t bytes=0;
    for (const auto& entry:recent) bytes+=entry.bytes();
    return bytes;
}
ListModel ListMatcher::operator()(const ListModel& input,std::string_view query) const {
    scanned=0;
    auto id=input.identity();
    if (query.empty() || !input.size() || source.lock()!=id) {
        recent.clear();
        hint={};
        source=id;
        if (query.empty() || !input.size()) return input;
    }
    auto candidates=input;
    std::size_t prefix=0;
    if (!hint.query.empty() && query.starts_with(hint.query)) {
        if (hint.empty) return {};
        if (auto previous=hint.indices.lock()) {
            candidates.order=std::move(previous);
            prefix=hint.query.size();
            if (prefix==query.size()) return candidates;
        }
    }
    // An exact hit needs no scan. After a deletion or a branch in the edit
    // history, the longest surviving prefix gives the smallest candidate set.
    auto best=recent.end();
    for (auto it=recent.begin();it!=recent.end();++it) {
        if (it->query.size()>prefix && query.starts_with(it->query)) {
            best=it;
            prefix=it->query.size();
        }
    }
    if (best!=recent.end()) {
        std::rotate(best,best+1,recent.end());
        const auto& entry=recent.back();
        if (entry.empty) return {};
        if (entry.indices) candidates.order=entry.indices;
        if (prefix==query.size()) return candidates;
    }
    auto result=candidates.matching(query);
    scanned=candidates.size();
    // A full hit on an input slice must not keep its identity alive.
    auto indices=result.size()==input.size() ? nullptr : result.order;
    hint={};
    if (query.size()<=budget && (!indices || indices->capacity()<=(budget-query.size())/sizeof(std::uint32_t))) {
        Entry entry{std::move(indices),std::string(query),!result.size()};
        while (recent.size()>=8 || historyBytes()>budget-entry.bytes())
            recent.erase(recent.begin());
        recent.push_back(std::move(entry));
    } else if (result.size()!=input.size() && (!budget || query.size()<=budget)) {
        // Oversized indices can still narrow the next query while their
        // caller holds the result. The default matcher always uses this path.
        hint={indices,std::string(query),!result.size()};
    }
    return result;
}

struct Column::State {
    struct Field {
        EventOut<TextEdit> input;
        ValueOut<detail::Editor> state;
        EventOut<Unit> submit;
        ValueOut<std::string> value;
        bool search=false;
    };
    struct Search {
        std::uint64_t field;
        Scope scope;
        std::optional<ValueOut<ListModel>> source{};
    };
    struct List {
        std::int64_t count;
        std::size_t limit;
        std::function<std::string(std::int64_t)> label;
        ValueOut<std::int64_t> first;
        EventOut<std::int64_t> scroll, activate;
        std::optional<ValueOut<ListModel>> model{};
        std::string emptyLabel{};
        std::optional<Search> search{};
        std::optional<ValueOut<std::int64_t>> selection{};
        std::shared_ptr<detail::ListHints> hints{};
    };
    // A navigation command reads the published slice, even if a graph tick
    // has already changed the model. ListModel copies share immutable storage.
    struct Viewport {
        std::int64_t first, count, page;
        std::optional<ListModel> items;
        // Graph cursor including queued deltas, distinct from the published
        // slice after a resize. Discarded input is reconciled on display.
        std::int64_t requested=0;
        std::int64_t key(std::int64_t index) const {
            return items ? std::int64_t(items->at(std::size_t(index)).key) : index;
        }
    };
    struct Navigation {
        std::uint64_t owner, id;
        std::int64_t index, first;
    };
    struct Entry {
        std::uint64_t owner;
        std::vector<InputKind> keys{};
    };
    struct ResolvedEntry {
        std::uint64_t focus;
        std::optional<Navigation> scroll{};
        std::vector<std::uint64_t> confirms{};
    };
    struct Row {
        std::string key, name;
        RowStyle style;
        Role role;
        bool backend = false;
        std::optional<ValueOut<std::string>> formatted;
        std::optional<EventOut<Action>> route;
        std::optional<ValueOut<float>> height;
        Scope scope;
        std::uint64_t id;
        std::optional<List> list{};
        RowPaint custom{};
        std::optional<Field> field{};
        std::function<RowPaint()> labelPaint{};
        std::optional<ValueOut<bool>> selected{};
        std::size_t layer=0;
        bool changesLayer=false;
        detail::Semantic semantic=detail::Semantic::Default;
    };
    Graph& graph;
    ColumnStyle style;
    std::vector<Row> rows;
    std::map<std::string,std::size_t> keys;
    Snapshot view{};
    std::unordered_map<std::uint64_t,Viewport> viewports;
    struct SelectionRoute {
        ValueOut<std::int64_t> key;
        EventOut<std::int64_t> request;
        std::int64_t published=-1,next=-1;
    };
    std::map<std::uint64_t,SelectionRoute> selectionButtons;
    std::map<std::uint64_t,detail::ActionKey> actionKeys;
    std::optional<Navigation> navigation;
    std::vector<std::uint64_t> confirmations;
    bool edited=false;
    std::optional<Entry> entry;
    ViewStats stats{};
    Arrange arrange;
    std::optional<Box> plan;
    void validatePlan(const Box& layout,bool allowRemoved) const {
        if (!editing) return detail::BoxPass::validate(layout,keys,allowRemoved);
        auto live=keys;
        std::erase_if(live,[&](auto& item){return !graph.alive(rows[item.second].scope);});
        detail::BoxPass::validate(layout,live,allowRemoved);
    }
    std::vector<ct_rect> boxes;
    std::vector<std::size_t> targets;
    std::vector<std::pair<std::size_t,float>> constraints;
    std::vector<std::pair<std::size_t,std::uint64_t>> listSizes;
    bool layoutDirty = true, paintDirty = false, building = false;
    const ListModel* model(const List& list) const {
        if (!list.model) return nullptr;
        return &std::any_cast<const ListModel&>(graph.internalRead(list.model->erase()));
    }
    std::uint64_t layoutRows(const List& list) const {
        auto items = model(list);
        auto n = items ? std::uint64_t(items->size()) : std::uint64_t(list.count);
        return list.limit ? std::min(n,std::uint64_t(list.limit)) : n;
    }
    Viewport viewport(const Row& row,ct_rect box) const {
        auto& list=*row.list;
        const auto* items=model(list);
        auto count=items ? std::int64_t(items->size()) : list.count;
        if (!count || box.w<=0 || box.h<=0) return {};
        auto first=std::any_cast<std::int64_t>(graph.internalRead(list.first.erase()));
        auto full=std::int64_t(std::floor((double(box.h)+style.gap)/(row.style.height+style.gap)));
        auto page=std::clamp<std::int64_t>(full,1,count);
        if (list.limit && list.limit<std::uint64_t(page)) page=std::int64_t(list.limit);
        // Explicit viewports keep a full last page even after growing the
        // window. Preserve the original relative-scroll contract on auto lists.
        auto start=std::min(first,row.height ? count-page : count-1);
        return {start,count,page,items ? std::optional(*items) : std::nullopt,row.height ? first : start};
    }
    bool needsLayout(int w,int h) const {
        if (layoutDirty || w!=view.width || h!=view.height) return true;
        if (view.frame != graph.frame()) {
            for (auto [i,old] : constraints)
                if (old!=std::any_cast<float>(graph.internalRead(rows[i].height->erase()))) return true;
            for (auto [i,old] : listSizes)
                if (old!=layoutRows(*rows[i].list)) return true;
        }
        return false;
    }
    void layout(int width,int height) {
        layoutDirty = true;
        boxes.clear();
        constraints.clear();
        listSizes.clear();
        float pad=style.padding, y=pad;
        for (auto& row : rows) {
            y += row.style.before;
            float h = row.style.height;
            if (row.height) {
                h = std::any_cast<float>(graph.internalRead(row.height->erase()));
                constraints.emplace_back(boxes.size(),h);
            } else if (row.list) {
                auto n = layoutRows(*row.list);
                if (row.list->model) listSizes.emplace_back(boxes.size(),n);
                h = std::min(float(height),n ? (h+style.gap)*float(n)-style.gap : 0.f);
            }
            boxes.push_back({pad,y,std::max(0.f,width-2*pad),h});
            y += h+style.gap;
        }
        if (plan) {
            std::vector<float> before;
            before.reserve(rows.size());
            for (auto& row:rows) before.push_back(row.style.before);
            detail::BoxPass::arrange(*plan,keys,style,width,height,before,boxes);
        } else if (arrange) graph.project([&]{ arrange(width,height,boxes); });
        for (auto& b : boxes) {
            if (!std::isfinite(b.x) || !std::isfinite(b.y) || !std::isfinite(b.w) ||
                !std::isfinite(b.h) || b.x<0 || b.y<0 || b.w<0 || b.h<0)
                throw std::invalid_argument("invalid layout bounds");
            b.w = std::clamp(width-b.x,0.f,b.w);
            b.h = std::clamp(height-b.y,0.f,b.h);
        }
    }
    // Row ids are monotonic. Lists reserve one contiguous range, even though
    // only a slice appears in the published snapshot.
    const Row& owner(std::uint64_t id) const {
        return *std::prev(std::ranges::upper_bound(rows,id,{},&Row::id));
    }
    const Row& target(std::size_t i) const { return owner(view.rows[i].id); }
    using Target = std::optional<std::size_t>;
    Target focus, capture;
    std::optional<detail::TextDrag> drag;
    TextView composition;
    void cancelNavigation() {
        navigation.reset();
        confirmations.clear();
        entry.reset();
    }
    void setFocus(Target next) {
        drag.reset();
        cancelNavigation();
        if (focus!=next) { composition={}; edited=false; }
        focus=next;
    }
    struct Domain { Scope scope; std::optional<std::uint64_t> restore; };
    std::vector<Domain> domains;
    std::optional<detail::LayerRoutes> routes;
    detail::LayerStack layers;
    bool changingLayer=false;

    bool inMenu() const {
        return layers.active() && routes->layers.at(layers.active()-1).menu;
    }
    void request(std::int64_t op) {
        if (!routes || changingLayer) return;
        graph.internalSend(routes->request.erase(),op);
        changingLayer=true;
    }
    // Resolve the destination against the new layout, before publishing any
    // accessibility state or drawing. No synthetic focus operations on tape.
    std::optional<std::uint64_t> enterLayer() {
        changingLayer=false;
        if (!routes) return {};
        const auto& next=std::any_cast<const detail::LayerStack&>(graph.internalRead(routes->stack.erase()));
        if (layers==next) {
            if (!layers.active() || !focus) return {};
            // A menu command (e.g. Mark all read) may remove itself.
            auto box=boxes.at(keys.at(target(*focus).key));
            if (box.w>0 && box.h>0) return {};
        }
        std::string key;
        if (layers.page!=next.page && next.page<routes->pages.size()) key=routes->pages[next.page];
        else if (next.entries.size()<layers.entries.size()) key=layers.entries[next.entries.size()].opener;
        cancel();
        setFocus({});
        layers=next;
        std::optional<std::uint64_t> first;
        for (std::size_t i=0;i<rows.size();++i) {
            const auto& row=rows[i];
            if (!allowed(row) || (row.role!=Role::Button && !row.field) || !boxes[i].w || !boxes[i].h) continue;
            auto id=row.id;
            if (row.list) {
                auto range=viewport(row,boxes[i]);
                if (!range.count) continue;
                id+=range.key(range.first);
                if (row.key==key && row.list->selection) {
                    auto selected=std::any_cast<std::int64_t>(graph.internalRead(row.list->selection->erase()));
                    for (auto j=range.first;j<range.first+range.page;++j)
                        if (range.key(j)==selected) return row.id+std::uint64_t(selected);
                }
            }
            if (row.key==key) return id;
            if (!first) first=id;
        }
        return first;
    }
    std::uint64_t revision = 0, nextId = 1;
    bool allowed(const Row& row) const {
        return row.layer==layers.active() && (domains.empty() || graph.within(row.scope,domains.back().scope));
    }
    void refreshDomain(std::optional<std::uint64_t> restore = {}) {
        setFocus({});
        if (capture && !allowed(target(*capture))) cancel();
        for (std::size_t i=0;i<view.rows.size();++i) {
            auto& item = view.rows[i];
            bool enabled = allowed(target(i));
            if (item.enabled!=enabled) paintDirty = true;
            item.enabled = enabled;
            if (item.id == restore && item.canFocus()) focus = i;
        }
        if (!focus) tab(false);
        interactionDirty = true;
    }
    float x = -1, y = -1;
    bool initialized = false, interactionDirty = false, editing = false;
    std::string backendName;

    State(Graph& g, ColumnStyle s) : graph(g), style(s) {
        if (!dimension(s.padding) || !dimension(s.gap)) throw std::invalid_argument("invalid column style");
    }
    void check(const std::string& key, RowStyle s, bool list = false) const {
        if (building || graph.editing() != editing || (initialized && !editing)) throw std::logic_error("column already initialized");
        if (plan && !editing) throw std::logic_error("bind boxes after adding all rows");
        if (nextId==std::numeric_limits<std::uint64_t>::max()) throw std::overflow_error("row id exhausted");
        auto full = graph.qualify(key);
        auto it = keys.find(full);
        if (key.empty() || (it != keys.end() && graph.alive(rows[it->second].scope)))
            throw std::invalid_argument("empty or duplicate row key: " + key);
        for (auto pos = full.find('/'); pos != std::string::npos; pos = full.find('/',pos+1)) {
            it = keys.find(full.substr(0,pos));
            if (it != keys.end() && rows[it->second].list && graph.alive(rows[it->second].scope))
                throw std::invalid_argument("reserved list key: " + key);
        }
        if (list) {
            auto prefix = full + "/";
            for (it=keys.lower_bound(prefix); it!=keys.end() && it->first.starts_with(prefix); ++it)
                if (graph.alive(rows[it->second].scope)) throw std::invalid_argument("list key collision");
        }
        if (!dimension(s.height) || !dimension(s.before) || s.pixels < 1 || s.pixels > 256)
            throw std::invalid_argument("invalid row style: " + key);
    }
    void add(Row row) {
        keys[row.key] = rows.size();
        rows.push_back(std::move(row));
    }
    Target hit() const {
        for (auto it=targets.rbegin(); it!=targets.rend(); ++it) {
            auto& row = view.rows[*it];
            if (row.canFocus() && contains(row.bounds,x,y)) return *it;
        }
        return {};
    }
    // Wheel and touch drags both target the whole viewport including gaps.
    // A foreground button or field blocks the list behind it.
    const Row* scrollTarget(float x,float y) const {
        if (layoutDirty || boxes.size()!=rows.size()) return nullptr;
        for (auto i=rows.size();i>0;--i) {
            const auto& r=rows[i-1];
            auto b=boxes[i-1];
            if (!allowed(r) || x<b.x || x>=b.x+b.w || y<b.y || y>=b.y+b.h) continue;
            if (r.list) return &r;
            if (r.role==Role::Button || r.field) break;
        }
        return nullptr;
    }
    void indexTargets() {
        targets.clear();
        for (std::size_t i=0; i<view.rows.size(); ++i) {
            auto& row = view.rows[i];
            if ((row.role==Role::Button || row.role==Role::TextField) && row.bounds.w>0 && row.bounds.h>0)
                targets.push_back(i);
        }
    }
    void sendKey(const Row& row) {
        if (auto it=actionKeys.find(row.id); it!=actionKeys.end())
            graph.internalSend(it->second.input.erase(),it->second.published);
    }
    void send(std::size_t i, Action a) {
        auto& r = target(i);
        const bool activate=a==Action::ReleaseInside || a==Action::Keyboard || a==Action::Invoke;
        if (activate) sendKey(r);
        if (r.list) {
            if (activate) {
                const auto& row=view.rows[i];
                auto key=row.id-r.id;
                if (r.list->hints)
                    r.list->hints->remember(std::uint32_t(key),*viewports.at(r.id).items,row.position->index);
                graph.internalSend(r.list->activate.erase(),std::int64_t(key));
            }
        } else if (r.route) {
            graph.internalSend(r.route->erase(), a);
        } else if (activate) {
            const auto& button=selectionButtons.at(r.id);
            graph.internalSend(button.request.erase(),button.published);
        }
        if (r.changesLayer && activate) {
            changingLayer=true;
            interactionDirty=true; // also republish if the caller discards the pending graph batch
        }
    }
    bool confirm(std::uint64_t id) {
        if (changingLayer) return false;
        auto row=std::ranges::find(view.rows,id,&RowSnapshot::id);
        if (row==view.rows.end() || !row->canInvoke()) return false;
        send(std::size_t(row-view.rows.begin()),Action::Keyboard);
        return true;
    }
    void cancel() {
        drag.reset();
        if (capture) send(*capture, Action::Cancel);
        capture.reset();
    }
    void tab(bool reverse) {
        auto n = view.rows.size();
        for (std::size_t step=0; step<n; ++step) {
            auto i = reverse ? (focus.value_or(n)+n-1-step)%n : (focus ? *focus+1+step : step)%n;
            if (view.rows[i].canFocus()) { setFocus(i); return; }
        }
        setFocus({});
    }
    static void advance(const Viewport& v, InputKind kind, std::int64_t& index, std::int64_t& first) {
        using enum InputKind;
        auto last=v.count-1;
        auto step=[&](std::int64_t amount) {
            index+=std::clamp(amount,-index,last-index);
        };
        switch (kind) {
        case ListHome: index=first=0; break;
        case ListEnd: index=last; first=v.count-v.page; break;
        case PageUp: step(-v.page); first=std::max<std::int64_t>(0,first-v.page); break;
        case PageDown:
            step(v.page);
            first+=std::clamp<std::int64_t>(v.count-v.page-first,0,v.page);
            break;
        case ArrowUp: step(-1); break;
        case ArrowDown: step(1); break;
        default: return;
        }
        first=std::clamp(first,index-(v.page-1),index);
    }
    void scrollTo(const Row& row,Viewport& v,std::int64_t first,std::int64_t next) {
        if (next==first) return;
        graph.internalSend(row.list->scroll.erase(),next-(row.height ? v.requested : first));
        if (row.height) v.requested=next;
    }
    // The first Down follows an uncommitted edit. Resolve subsequent keys
    // against the new matches and page size before drawing or publishing focus.
    std::optional<ResolvedEntry> resolveEntry() const {
        using enum InputKind;
        if (!entry) return {};
        const auto& row=owner(entry->owner);
        if (!allowed(row)) return {};
        auto v=viewport(row,boxes[keys.at(row.key)]);
        if (!v.count) return {};
        auto id=[&](std::int64_t index){return row.id+std::uint64_t(v.key(index));};
        auto index=v.first, first=v.first;
        ResolvedEntry result{id(index)};
        // There is no stable key yet. A source replacement (as distinct
        // from filtering) must not take a confirmation meant for older data.
        const auto& link=row.list->search;
        bool replaced=link && link->source && graph.internalChangedAt(link->source->erase())>view.frame;
        bool inside=true;
        for (auto key:entry->keys) {
            if (!inside) {
                inside=key==ArrowDown;
            } else if (key==ArrowUp && index==0) {
                inside=false;
                result.confirms.clear();
            } else if (key==Enter || key==Space) {
                if (replaced) continue;
                result.confirms.push_back(id(index));
                if (row.changesLayer) break;
            } else advance(v,key,index,first);
        }
        if (!inside) return {};
        if (first==v.first) result.focus=id(index);
        else result.scroll=Navigation{row.id,id(index),index,first};
        return result;
    }
    void navigate(InputKind kind) {
        using enum InputKind;
        if (!focus || !composition.preedit.empty()) return;
        if (entry) { entry->keys.push_back(kind); return; }
        auto& row=target(*focus);
        if (row.field && kind==ArrowDown) {
            if (edited) {
                // Text and Down may share a batch. Resolve the first result
                // against the new filter, including an old empty viewport.
                for (auto i=keys.at(row.key)+1; i<rows.size(); ++i) {
                    auto& next=rows[i];
                    if (!allowed(next) || (next.role!=Role::Button && !next.field)) continue;
                    if (next.list) entry=Entry{next.id};
                    return;
                }
                return;
            }
            // Only step from a text field into its immediately following
            // focusable list. Do not skip intervening buttons or focus domains.
            for (auto i=*focus+1;i<view.rows.size();++i) {
                if (!view.rows[i].canFocus()) continue;
                const auto& next=target(i);
                if (!next.list) return;
                // An empty bound list has no snapshot rows. Never fall
                // through it into an unrelated list in another column.
                if (!next.list->search || next.list->search->field!=row.id) {
                    auto stop=keys.at(next.key);
                    for (auto j=keys.at(row.key)+1; j<stop; ++j) {
                        const auto& r=rows[j];
                        if (allowed(r) && r.list && r.list->search && r.list->search->field==row.id) return;
                    }
                }
                setFocus(i);
                return;
            }
        }
        if (!row.list) return;
        auto& v=viewports.at(row.id);
        auto current=view.rows[*focus].position->index;
        auto begin=*focus-std::size_t(current-v.first);
        auto index=navigation ? navigation->index : current;
        auto first=navigation ? navigation->first : v.first;
        auto next=first;
        if (kind==ArrowUp && !navigation && index==0) {
            for (auto i=begin;i>0;--i) {
                if (!view.rows[i-1].canFocus()) continue;
                if (target(i-1).field) setFocus(i-1);
                break;
            }
            return;
        }
        // The graph remains the sole owner of the first visible position.
        // Accumulate repeated keys against the pending destination in this batch.
        advance(v,kind,index,next);
        scrollTo(row,v,first,next);
        auto id=row.id+std::uint64_t(v.key(index));
        if (index>=v.first && std::uint64_t(index-v.first)<view.rows.size()-begin) {
            auto i=begin+std::size_t(index-v.first);
            if (view.rows[i].id==id) {
                focus=i;
                if (next==v.first) { navigation.reset(); return; }
            }
        }
        navigation=Navigation{row.id,id,index,next};
    }
};

Column::Column(Graph& g, ColumnStyle style) : state(std::make_unique<State>(g,style)) {}
Column::~Column() = default;
void Column::text(std::string key, std::string label, RowStyle style) {
    state->check(key,style);
    state->add({state->graph.qualify(key), std::move(label), style, Role::Text, false, {}, {}, {},state->graph.scope(),state->nextId++});
}
ValueIn<std::string> Column::textLabel(std::string key, RowStyle style) {
    state->check(key,style);
    auto& g=graph();
    auto label=g.map<std::string,std::string>(key,[](const std::string& text){ return text; });
    state->add({g.qualify(key),{},style,Role::Text,false,label.out,{},{},g.scope(),state->nextId++});
    return label.in;
}
void Column::backend(std::string key, RowStyle style) {
    text(std::move(key), {}, style);
    state->rows.back().backend = true;
}
Number Column::number(std::string key, std::string name, RowStyle style) {
    state->check(key,style);
    auto node = state->graph.map<std::int64_t,std::string>(key, [](auto n){ return std::to_string(n); });
    state->add({state->graph.qualify(key), std::move(name), style, Role::Number, false, node.out, {}, {},state->graph.scope(),state->nextId++});
    return {node.in};
}
Button Column::button(std::string key, std::string label, RowStyle style) {
    state->check(key,style);
    auto& g = state->graph;
    auto route = g.events<Action>(key + "/route");
    auto recognize = g.filterMap<Action,Unit>(key, [](Action action) -> std::optional<Unit> {
        if (action == Action::ReleaseInside || action == Action::Keyboard || action == Action::Invoke)
            return Unit{};
        return {};
    });
    g.wire(route, recognize.in, Policy::Immediate);
    state->add({state->graph.qualify(key), std::move(label), style, Role::Button, false, {}, route, {},g.scope(),state->nextId++});
    return {recognize.out};
}
void detail::ActionKey::bind(Column& view,const std::string& control) const {
    auto& s=*view.state;
    const auto& row=s.rows.at(s.keys.at(control));
    if (!s.actionKeys.emplace(row.id,*this).second)
        throw std::invalid_argument("duplicate action key: "+control);
}
detail::SelectionButton detail::SelectionButton::add(Column& view,const std::string& key,
                                                     std::string label,RowStyle style) {
    auto& s=*view.state;
    s.check(key,style);
    auto& g=s.graph;
    auto selected=g.map<std::int64_t,std::int64_t>(key+"/selection",std::identity{});
    auto request=g.events<std::int64_t>(key+"/request");
    auto id=s.nextId++;
    s.add({g.qualify(key),std::move(label),style,Role::Button,false,{},{},{},g.scope(),id});
    s.selectionButtons.emplace(id,Column::State::SelectionRoute{selected.out,request});
    return {selected.in,request};
}
TextField Column::textField(std::string key,std::string label,std::string initial,RowStyle style) {
    state->check(key,style);
    detail::Editor initialState(std::move(initial));
    auto& g=graph();
    auto input=g.events<TextEdit>(key+"/edit");
    auto editor=g.fold<TextEdit>(key+"/state",std::move(initialState),detail::reduceEdit);
    auto text=g.map<detail::Editor,std::string>(key+"/value",[](const auto& s){return s.value;});
    auto inserted=g.filterMap<TextEdit,std::string>(key+"/insert",[](const TextEdit& e)->std::optional<std::string>{
        if (e.kind==EditKind::Insert) return e.text;
        return {};
    });
    auto submit=g.events<Unit>(key+"/submit");
    g.wire(input,editor.in,Policy::Immediate);
    g.wire(input,inserted.in,Policy::Immediate);
    g.wire(editor.value,text.in);
    State::Row row{g.qualify(key),std::move(label),style,Role::TextField,false,{},{},{},g.scope(),state->nextId++};
    row.field=State::Field{input,editor.value,submit,text.out};
    state->add(std::move(row));
    return {text.out,inserted.out,submit};
}
TextField Column::searchBox(std::string key,std::string label,std::string initial,RowStyle style) {
    auto box=textField(std::move(key),std::move(label),std::move(initial),style);
    state->rows.back().field->search=true;
    return box;
}
ListPorts Column::virtualList(std::string key, std::int64_t count,
        std::function<std::string(std::int64_t)> label, RowStyle style, std::size_t maxRows) {
    auto& s = *state;
    s.check(key,style,true);
    if (count < 0 || !label || style.height < 1 ||
        std::uint64_t(count) >= std::numeric_limits<std::uint64_t>::max()-s.nextId)
        throw std::invalid_argument("invalid virtual list");
    auto& g = s.graph;
    auto first = g.map<std::int64_t,std::int64_t>(key+"/first",[count](auto n){
        return std::clamp<std::int64_t>(n,0,std::max<std::int64_t>(0,count-1));
    });
    auto scroll = g.events<std::int64_t>(key+"/scroll");
    auto activate = g.events<std::int64_t>(key+"/activate");
    s.add({g.qualify(key),{},style,Role::Button,false,{},{},{},g.scope(),s.nextId,
           State::List{count,maxRows,std::move(label),first.out,scroll,activate}});
    s.nextId += std::max<std::int64_t>(count,1);
    return {first.in,scroll,activate};
}
KeyedListPorts Column::keyedList(std::string key, RowStyle style, std::size_t maxRows) {
    return keyedList(std::move(key),style,maxRows,{});
}
KeyedListPorts Column::keyedList(std::string key, RowStyle style, std::size_t maxRows,std::string emptyLabel) {
    auto& s = *state;
    s.check(key,style,true);
    if (style.height < 1 || keyRange >= std::numeric_limits<std::uint64_t>::max()-s.nextId)
        throw std::invalid_argument("invalid keyed list");
    auto& g = s.graph;
    auto items = g.map<ListModel,ListModel>(key+"/items",[](const ListModel& m){ return m; });
    auto first = g.map<std::int64_t,std::int64_t>(key+"/first",[](auto n){return std::max<std::int64_t>(0,n);});
    auto scroll = g.events<std::int64_t>(key+"/scroll");
    auto activate = g.events<std::int64_t>(key+"/activate");
    s.add({g.qualify(key),{},style,Role::Button,false,{},{},{},g.scope(),s.nextId,
           State::List{0,maxRows,{},first.out,scroll,activate,items.out,std::move(emptyLabel)}});
    // Reserve numbers only. No per-item UI objects or translation table.
    s.nextId += keyRange;
    return {items.in,first.in,scroll,activate};
}
void Column::bindSearch(ValueOut<std::string> query,EventOut<std::int64_t> activate) {
    auto& s=*state;
    auto& g=s.graph;
    if (s.building || g.editing()!=s.editing || (s.initialized && !s.editing))
        throw std::logic_error("column already initialized");
    auto value=g.check(query.erase()),action=g.check(activate.erase());
    g.requireVisible(value);
    g.requireVisible(action);
    State::Row* field=nullptr;
    State::List* list=nullptr;
    for (auto& row:s.rows) if (g.alive(row.scope)) {
        if (row.field && g.check(row.field->value.erase())==value) field=&row;
        if (row.list && g.check(row.list->activate.erase())==action) list=&*row.list;
    }
    if (!field || !list) throw std::invalid_argument("expected field value and list activation in this column");
    if (list->search && g.alive(list->search->scope)) throw std::invalid_argument("list already has a search field");
    list->search=State::Search{field->id,field->scope};
}
std::optional<detail::ListGesture> detail::ListGesture::pressed(const Column& c) {
    const auto& s=*c.state;
    if (!s.capture) return {};
    const auto& row=s.target(*s.capture);
    if (!row.list) return {};
    const auto& items=s.viewports.at(row.id).items;
    return ListGesture{row.id,row.style.height+s.style.gap,items ? items->identity() : nullptr};
}
bool detail::ListGesture::matches(const Column& c,float x,float y) const {
    const auto& s=*c.state;
    auto row=s.scrollTarget(x,y);
    if (!row || row->id!=owner) return false;
    auto viewport=s.viewports.find(owner);
    if (viewport==s.viewports.end()) return false;
    const auto& items=viewport->second.items;
    return !items || items->identity()==model.lock();
}
std::shared_ptr<const detail::ListHints> detail::ListHints::bind(Column& c,const std::string& key) {
    auto& s=*c.state;
    auto& list=s.rows.at(s.keys.at(key)).list.value();
    if (!list.model) throw std::invalid_argument("list hints require stable keys");
    if (!list.hints) list.hints=std::make_shared<ListHints>();
    return list.hints;
}
void detail::SearchRoutes::watchSource(Column& c,const std::string& key,ValueOut<ListModel> source) {
    auto& s=*c.state;
    s.rows.at(s.keys.at(key)).list.value().search.value().source=source;
}
bool detail::SearchRoutes::enteringList(const Column& c) {
    return c.state->entry.has_value();
}
void Column::setLayout(Arrange layout) {
    if (state->building || state->initialized || graph().editing() || graph().scope().generation())
        throw std::logic_error("layout requires initial root scope");
    state->plan.reset();
    state->arrange = std::move(layout);
}
void Column::setBoxes(Box layout) {
    auto& s=*state;
    if (s.building || graph().editing()!=s.editing || (s.initialized && !s.editing) || graph().scope().generation())
        throw std::logic_error("bind boxes at root before update or in a column edit");
    s.validatePlan(layout,false);
    s.plan=std::move(layout);
    s.arrange={};
    s.layoutDirty=true;
}
void Column::setLabelPaint(const std::string& key,std::function<RowPaint()> prepare) {
    setPaint(key,{});
    state->rows.at(state->keys.at(graph().qualify(key))).labelPaint=std::move(prepare);
}
void Column::setPaint(const std::string& key, RowPaint paint) {
    auto& s = *state;
    if (s.building || s.graph.editing()!=s.editing || (s.initialized && !s.editing)) throw std::logic_error("column already initialized");
    auto it = s.keys.find(s.graph.qualify(key));
    if (it == s.keys.end() || !s.graph.alive(s.rows[it->second].scope))
        throw std::invalid_argument("unknown row: "+key);
    s.rows[it->second].custom = std::move(paint);
    s.rows[it->second].labelPaint = {};
    s.paintDirty = true;
}
ViewStats Column::stats() const { return state->stats; }
void Column::bindLabel(const std::string& key, ValueOut<std::string> source) {
    auto& s=*state;
    if (s.building || s.graph.editing()!=s.editing || (s.initialized && !s.editing))
        throw std::logic_error("column already initialized");
    for (auto& row:s.rows) if (row.key==s.graph.qualify(key) && s.graph.alive(row.scope)) {
        if (row.role!=Role::Button || row.list || row.formatted)
            throw std::invalid_argument("expected unbound button");
        auto label=s.graph.map<std::string,std::string>(key+"/caption",[](const auto& text){return text;});
        s.graph.wire(source,label.in);
        row.formatted=label.out;
        return;
    }
    throw std::invalid_argument("unknown row: "+key);
}
void Column::bindSelected(const std::string& key, ValueOut<bool> source) {
    auto& s=*state;
    if (s.building || s.graph.editing()!=s.editing || (s.initialized && !s.editing))
        throw std::logic_error("column already initialized");
    auto it=s.keys.find(s.graph.qualify(key));
    if (it==s.keys.end()) throw std::invalid_argument("unknown row: "+key);
    auto& row=s.rows.at(it->second);
    if (!s.graph.alive(row.scope) || row.role!=Role::Button || row.list || row.selected)
        throw std::invalid_argument("expected button without selection binding");
    auto selected=s.graph.map<bool,bool>(key+"/selected",[](bool value){return value;});
    s.graph.wire(source,selected.in);
    row.selected=selected.out;
}
void Column::bindListSelection(const std::string& key,ValueOut<std::int64_t> source) {
    auto& s=*state;
    if (s.building || s.graph.editing()!=s.editing || (s.initialized && !s.editing))
        throw std::logic_error("column already initialized");
    auto it=s.keys.find(s.graph.qualify(key));
    if (it==s.keys.end()) throw std::invalid_argument("unknown row: "+key);
    auto& row=s.rows.at(it->second);
    if (!s.graph.alive(row.scope) || !row.list || !row.list->model || row.list->selection)
        throw std::invalid_argument("expected keyed list without selection binding");
    auto selected=s.graph.map<std::int64_t,std::int64_t>(key+"/selected",[](auto value){return value;});
    s.graph.wire(source,selected.in);
    row.list->selection=selected.out;
}
void Column::bindHeight(const std::string& key, ValueOut<float> source) {
    auto& s = *state;
    if (s.building || s.graph.editing() != s.editing || (s.initialized && !s.editing)) throw std::logic_error("column already initialized");
    for (auto& row : s.rows) if (row.key == s.graph.qualify(key) && s.graph.alive(row.scope)) {
        if (row.height || (row.list && !row.list->model)) throw std::invalid_argument("height already bound or fixed list pitch");
        auto h = s.graph.map<float,float>(key + "/height", [](float v) {
            if (!dimension(v)) throw std::invalid_argument("invalid row height");
            return v;
        });
        s.graph.wire(source,h.in);
        row.height = h.out;
        return;
    }
    throw std::invalid_argument("unknown row: " + key);
}
Graph& Column::graph() const { return state->graph; }
void Column::withRows(const std::function<void()>& build) {
    if (state->building) throw std::logic_error("column is building");
    auto saved = std::make_unique<State>(*state);
    try { build(); }
    catch (...) { state = std::move(saved); throw; }
}
void Column::edit(const std::function<void()>& changes) {
    withRows([&]{
        state->editing = true;
        graph().edit([&] {
            changes();
            if (state->plan) state->validatePlan(*state->plan,true);
        });
        state->editing = false;
    });
    synchronize();
}
void Column::synchronize() const {
    auto& s = *state;
    if (s.building) throw std::logic_error("recursive column access during layout or drawing");
    if (s.graph.editing()) throw std::logic_error("input during graph edit");
    if (s.revision == s.graph.revision()) return;
    s.revision = s.graph.revision();
    s.drag.reset();
    s.cancelNavigation();
    s.interactionDirty = true;
    s.layoutDirty = true;
    // Retain surviving targets by identity, even when earlier siblings are removed.
    auto remap = [&](State::Target& target) {
        if (!target) return;
        if (!s.graph.alive(s.target(*target).scope)) { target.reset(); return; }
        *target -= std::count_if(s.view.rows.begin(),s.view.rows.begin()+*target,
            [&](auto& r){ return !s.graph.alive(s.owner(r.id).scope); });
    };
    auto lost = s.focus && !s.graph.alive(s.target(*s.focus).scope);
    if (lost) s.composition={};
    std::size_t survivingBefore = 0;
    if (lost) survivingBefore = std::count_if(s.view.rows.begin(),s.view.rows.begin()+*s.focus,
        [&](auto& r){ return s.graph.alive(s.owner(r.id).scope); });
    remap(s.focus);
    remap(s.capture);
    std::erase_if(s.view.rows,[&](auto& r){ return !s.graph.alive(s.owner(r.id).scope); });
    s.indexTargets();
    if (std::erase_if(s.rows,[&](auto& row){
        if (s.graph.alive(row.scope)) return false;
        if (row.list) s.viewports.erase(row.id);
        s.selectionButtons.erase(row.id);
        s.actionKeys.erase(row.id);
        return true;
    })) {
        s.keys.clear();
        for (std::size_t i=0;i<s.rows.size();++i) s.keys.emplace(s.rows[i].key,i);
    }
    bool popped = false;
    std::optional<std::uint64_t> restore;
    while (!s.domains.empty() && !s.graph.alive(s.domains.back().scope)) {
        restore = s.domains.back().restore;
        s.domains.pop_back();
        popped = true;
    }
    if (popped) s.refreshDomain(restore);
    else if (lost && !s.view.rows.empty()) {
        s.focus = (survivingBefore + s.view.rows.size()-1)%s.view.rows.size();
        s.tab(false);
    }
}
void Column::pushFocus(Scope owner) {
    synchronize();
    auto& s = *state;
    if (!s.graph.alive(owner) || (!s.domains.empty() && !s.graph.within(owner,s.domains.back().scope)))
        throw std::invalid_argument("invalid focus domain");
    std::optional<std::uint64_t> restore;
    if (s.focus) restore = s.view.rows[*s.focus].id;
    s.domains.push_back({owner,restore});
    if (graph().recording()) graph().note("push "+std::to_string(owner.generation()));
    s.refreshDomain();
}
void Column::popFocus() {
    synchronize();
    auto& s = *state;
    if (s.domains.empty()) throw std::logic_error("empty focus stack");
    if (graph().recording()) graph().note("pop");
    auto restore = s.domains.back().restore;
    s.domains.pop_back();
    s.refreshDomain(restore);
}
bool Column::focus(std::uint64_t id) {
    synchronize();
    if (state->changingLayer) return false;
    auto& s = *state;
    for (std::size_t i=0;i<s.view.rows.size();++i)
        if (s.view.rows[i].id == id && s.view.rows[i].canFocus()) {
            if (graph().recording()) graph().note("focus "+std::to_string(id));
            s.setFocus(i);
            s.interactionDirty = true;
            return true;
        }
    return false;
}
bool Column::focusSearch() {
    synchronize();
    auto& s=*state;
    if (!s.initialized || s.changingLayer || s.capture || s.drag || !s.composition.preedit.empty()) return false;
    const auto* origin=s.focus ? &s.target(*s.focus) : nullptr;
    std::uint64_t id=0;
    // Search the declared lists, never their potentially large item models.
    // Respect a focused search box, otherwise require one unambiguous
    // visible destination. Hidden and out-of-domain fields are excluded.
    if (origin && origin->field && origin->field->search) return editText({EditKind::SelectAll});
    for (auto i:s.targets) {
        const auto& r=s.view.rows[i];
        if (r.role!=Role::TextField || !r.canFocus() || !s.target(i).field->search) continue;
        if (id) return false;
        id=r.id;
    }
    for (auto& row:s.rows) {
        if (!row.list || !row.list->search || !s.allowed(row)) continue;
        auto& link=*row.list->search;
        if (origin && origin!=&row && origin->id!=link.field) continue;
        if (!s.graph.alive(link.scope) ||
            (!s.domains.empty() && !s.graph.within(link.scope,s.domains.back().scope))) continue;
        if (id && id!=link.field) return false;
        id=link.field;
    }
    // Record ordinary focus and edit operations so older readers replay the
    // resolved target. focus() also drops pending navigation and confirmations.
    return id && focus(id) && editText({EditKind::SelectAll});
}
const RowSnapshot* Column::focusedField() const {
    synchronize();
    auto& s=*state;
    if (!s.focus) return nullptr;
    const auto& row=s.view.rows[*s.focus];
    return row.editor && row.canFocus() ? &row : nullptr;
}
bool Column::editText(TextEdit e) {
    using enum EditKind;
    if (!focusedField() || state->changingLayer) return false;
    auto& s=*state;
    if (!detail::validEdit(e.kind,!e.text.empty(),e.start,e.length,e.extend))
        throw std::invalid_argument("invalid edit");
    if (e.kind!=Compose && e.kind!=Insert && !s.composition.preedit.empty()) return false;
    if (e.kind==Insert && e.text.empty()) return false;
    if (e.kind==SegmentLeft || e.kind==SegmentRight) {
        // A paste or another movement may still be queued. Resolve it on
        // the private fold before recording, without publishing a new frame.
        const auto& field=*s.target(*s.focus).field;
        auto preview=graph().previewFold(field.input.erase(),field.state.erase());
        if (!preview.has_value()) return false;
        auto moved=detail::reduceEdit(std::any_cast<detail::Editor>(std::move(preview)),e);
        e={Place,{},moved.caret,0,e.extend};
    }
    int count=detail::validateText(e.text);
    if (graph().recording()) graph().note("text",[&](std::string& line) {
        line+=" "+std::to_string(int(e.kind))+" "+std::to_string(e.start)+" "+
              std::to_string(e.length)+" "+std::to_string(e.extend);
        detail::appendField(line,e.text);
    });
    s.drag.reset();
    s.interactionDirty=true;
    s.entry.reset();
    if (e.kind==Compose) {
        int start=e.start<0 ? count : std::min(e.start,count);
        s.composition={0,0,std::move(e.text),start,std::clamp(e.length,0,count-start)};
    } else {
        s.composition={};
        if (e.kind==Insert || e.kind==Backspace || e.kind==DeleteForward || e.kind==Undo || e.kind==Redo)
            s.edited=true;
        graph().internalSend(s.target(*s.focus).field->input.erase(),std::move(e));
    }
    return true;
}
bool Column::clipboard(ClipboardAction action,TextClipboard& clipboard) {
    using enum ClipboardAction;
    synchronize();
    const auto& s=*state;
    if (!s.focus || s.entry || !s.composition.preedit.empty() || graph().replaying) return false;
    const auto& row=s.view.rows[*s.focus];
    if (!row.canFocus()) return false;
    const auto& owner=s.target(*s.focus);
    if (owner.list) {
        // Copy only a visible destination. During a page change the old
        // focus can remain on screen until its replacement is published.
        if (action!=Copy || (s.navigation && s.navigation->id!=row.id)) return false;
        const auto& viewport=s.viewports.at(owner.id);
        const auto* text=&row.text;
        if (viewport.items) {
            // Read the original label, not the placeholder or an elided
            // drawing. The published slice may predate a graph tick.
            const auto& item=viewport.items->at(std::size_t(row.position->index));
            if (owner.id+item.key!=row.id) return false;
            text=&item.label;
        }
        if (text->empty()) return false;
        try { detail::validateText(*text); }
        catch (const std::invalid_argument&) { return false; }
        return clipboard.writeText(*text);
    }
    if (!owner.field) return false;
    const auto& field=*owner.field;
    auto preview=graph().previewFold(field.input.erase(),field.state.erase());
    if (!preview.has_value()) return false;
    const auto& editor=std::any_cast<const detail::Editor&>(preview);
    auto [lo,hi]=std::minmax(editor.anchor,editor.caret);
    auto [first,length]=lo==hi ? detail::ValidatedText::Range{}
                              : detail::ValidatedText{editor.value,editor.length}.range(lo,hi);
    switch (action) {
    case Copy: case Cut:
        if (!length || !clipboard.writeText(editor.value.substr(first,length))) return false;
        return action==Copy || editText({EditKind::Backspace});
    case Paste: {
        auto text=clipboard.readText();
        if (text.empty() || text.size()>TextClipboard::pasteLimit ||
            editor.value.size()-length>TextClipboard::pasteLimit-text.size()) return false;
        try { detail::validateText(text); }
        catch (const std::invalid_argument&) { return false; }
        return editText({EditKind::Insert,std::move(text)});
    }
    }
    return false;
}
const detail::FieldLayout* detail::TextDrag::held(const Column& ui) {
    ui.synchronize();
    auto& drag=ui.state->drag;
    return drag ? &drag->layout : nullptr;
}
bool detail::TextDrag::extend(Column& ui,int pos) {
    auto& active=ui.state->drag;
    active->pressX.reset();
    if (active->last==pos) return true;
    // External edits end capture. Preserve it only for this gesture.
    auto drag=std::exchange(active,std::nullopt);
    if (!ui.editText({EditKind::Place,{},pos,0,true})) return false;
    drag->last=pos;
    active=std::move(drag);
    return true;
}
void detail::TextDrag::route(Column& ui,Input in,const Advance& measure,std::uint64_t now) {
    using enum InputKind;
    ui.route(in);
    auto& s=*ui.state;
    if (in.kind==Down) {
        auto row=ui.focusedField();
        if (!row || !contains(row->bounds,in.x,in.y) || s.capture || !s.composition.preedit.empty() || !row->editor->preedit.empty()) return;
        auto layout=layoutField(*row,measure);
        int pos=layout.hit(in.x);
        layout.reveal(*row,pos,measure);
        if (ui.editText({EditKind::Place,{},pos,0,in.shift}))
            s.drag=TextDrag{row->id,std::move(layout),pos,in.x};
    } else if (s.drag && (in.kind==Move || in.kind==Up)) {
        // Reflow can put a different glyph under a stationary pointer.
        // Extend only after horizontal motion or a timed scroll.
        if (s.drag->pressX!=in.x && !extend(ui,s.drag->layout.hit(in.x))) return;
        if (in.kind==Up) { s.drag.reset(); return; }
        // Only actual motion into a margin arms the timer. Further motion
        // on that side must not postpone it indefinitely.
        auto& drag=*s.drag;
        auto line=drag.layout.line;
        int direction=in.x<line.x ? -1 : in.x>line.x+line.w ? 1 : 0;
        if (!drag.layout.canScroll(direction)) direction=0;
        if (direction!=drag.direction) {
            drag.direction=direction;
            drag.due=now+dwellMs;
        }
    }
}
int detail::TextDrag::wait(const Column& ui,std::uint64_t now) {
    ui.synchronize();
    const auto& drag=ui.state->drag;
    if (!drag || !drag->direction) return -1;
    return now>=drag->due ? 0 : int(drag->due-now);
}
bool detail::TextDrag::scroll(Column& ui,const Advance& measure,std::uint64_t now) {
    if (wait(ui,now)!=0) return false;
    auto& drag=ui.state->drag;
    auto next=drag->layout.scroll(*ui.focusedField(),drag->direction,measure);
    if (!extend(ui,next.caret)) return false;
    drag->layout=std::move(next);
    if (!drag->layout.canScroll(drag->direction)) drag->direction=0;
    // Do not catch up missed intervals in a burst after a long frame.
    drag->due=now+repeatMs;
    return true;
}
void detail::LayerRoutes::tag(Column& c,const std::string& key,Semantic role) {
    auto& s=*c.state;
    s.rows.at(s.keys.at(key)).semantic=role;
}
detail::Semantic detail::LayerRoutes::semantic(const Column& c,const RowSnapshot& row) {
    const auto& s=*c.state;
    auto it=s.keys.find(row.key);
    return it==s.keys.end()?Semantic::Default:s.rows[it->second].semantic;
}
void detail::LayerRoutes::bind(Column& c,const std::vector<std::size_t>& membership,
                               const std::vector<std::string>& triggers) && {
    auto& s=*c.state;
    if (s.initialized || s.routes || s.rows.size()!=membership.size())
        throw std::logic_error("invalid layer binding");
    for (std::size_t i=0;i<membership.size();++i) s.rows[i].layer=membership[i];
    for (auto& key:triggers) s.rows.at(s.keys.at(key)).changesLayer=true;
    s.routes=std::move(*this);
}

void Column::route(Input in) {
    synchronize();
    auto& s = *state;
    if (!s.initialized) throw std::logic_error("route requires initial snapshot");
    if (graph().recording()) {
        auto line = detail::output();
        line<<"route "<<int(in.kind)<<' '<<in.x<<' '<<in.y<<' '<<in.shift<<' '<<in.repeat;
        if (in.kind == InputKind::Scroll) line<<' '<<in.lines;
        graph().note(line.str());
    }
    using enum InputKind;
    // Do not reuse a snapshot that is about to lose its input domain.
    if (s.changingLayer && in.kind!=Blur && in.kind!=Leave && in.kind!=Move) return;
    if (in.kind == Move && !s.interactionDirty) {
        s.x = in.x;
        s.y = in.y;
        s.interactionDirty = std::ranges::any_of(s.targets,[&](auto i) {
            auto& row = s.view.rows[i];
            return row.hovered != (row.canFocus() && contains(row.bounds,s.x,s.y));
        });
        return;
    }
    s.interactionDirty = true;
    switch (in.kind) {
    case Back: case Forward:
        if (s.routes && !in.repeat && s.composition.preedit.empty())
            s.request(in.kind==Back ? detail::LayerRoutes::back : detail::LayerRoutes::forward);
        break;
    case ArrowUp: case ArrowDown: case PageUp: case PageDown: case ListHome: case ListEnd:
        if (s.inMenu() && !s.capture && s.composition.preedit.empty()) {
            if (in.kind==ListHome || in.kind==ListEnd) s.setFocus({});
            s.tab(in.kind==ArrowUp || in.kind==ListEnd || in.kind==PageUp);
        } else s.navigate(in.kind);
        break;
    case Scroll: {
        if (!in.lines) break;
        auto row=s.scrollTarget(in.x,in.y);
        if (!row) break;
        if (s.focus && s.target(*s.focus).id==row->id) s.cancelNavigation();
        auto delta=std::int64_t(in.lines);
        if (row->height) {
            auto it=s.viewports.find(row->id);
            if (it==s.viewports.end()) break;
            auto& v=it->second;
            auto last=v.count-v.page;
            auto target=std::clamp(std::min(v.requested,last)+delta,std::int64_t{0},last);
            delta=target-v.requested;
            v.requested=target;
        }
        if (delta) s.graph.internalSend(row->list->scroll.erase(),delta);
        break;
    }
    case Move: case Down: case Up:
        s.x = in.x;
        s.y = in.y;
        if (in.kind == Down && !s.capture) {
            auto hit=s.hit();
            if (!hit && s.layers.active()) {
                const auto& panel=s.routes->layers.at(s.layers.active()-1);
                auto box=s.boxes.at(s.keys.at(panel.panel));
                if (panel.menu && (in.x<box.x || in.x>=box.x+box.w || in.y<box.y || in.y>=box.y+box.h))
                    s.request(detail::LayerRoutes::dismiss);
                break;
            }
            s.setFocus(hit);
            if (s.focus && s.view.rows[*s.focus].canInvoke()) s.capture=s.focus;
            if (s.capture) s.send(*s.capture, Action::Press);
        } else if (in.kind == Up && s.capture) {
            s.send(*s.capture, s.hit() == s.capture ? Action::ReleaseInside : Action::ReleaseOutside);
            s.capture.reset();
        }
        break;
    case Blur:
        if (s.inMenu()) s.request(detail::LayerRoutes::dismiss);
        s.cancel();
        s.setFocus({});
        [[fallthrough]];
    case Leave: s.x = s.y = -1; break;
    case Cancel:
        if (!in.repeat && s.layers.active() && s.composition.preedit.empty() && !s.capture && !s.drag)
            s.request(detail::LayerRoutes::dismiss);
        s.cancel(); s.composition={}; s.cancelNavigation();
        break;
    case Tab: if (!in.repeat) s.tab(in.shift); break;
    case Enter: case Space:
        if (s.focus && !in.repeat) {
            auto& r=s.target(*s.focus);
            if (s.entry) {
                s.entry->keys.push_back(in.kind);
            } else if (r.field) {
                if (in.kind==Enter && s.composition.preedit.empty()) {
                    s.sendKey(r);
                    s.graph.internalSend(r.field->submit.erase(),Unit{});
                    if (r.changesLayer) s.changingLayer=true;
                }
            } else if (!s.confirmations.empty() || (s.navigation && s.navigation->id!=s.view.rows[*s.focus].id)) {
                // Never invoke the old row while waiting for the next viewport.
                s.confirmations.push_back(s.navigation ? s.navigation->id : s.view.rows[*s.focus].id);
            } else s.send(*s.focus, Action::Keyboard);
        }
        break;
    }
}
bool Column::invoke(std::uint64_t id) {
    synchronize();
    for (auto& row : state->view.rows) if (row.id == id) return invoke(row.key);
    return false;
}
bool Column::invoke(const std::string& key) {
    synchronize();
    if (state->changingLayer) return false;
    for (std::size_t i=0; i<state->view.rows.size(); ++i) {
        auto& row = state->view.rows[i];
        if (row.key == key && row.canInvoke()) {
            state->send(i,Action::Invoke);
            if (graph().recording()) graph().note("invoke "+std::to_string(row.id));
            return true;
        }
    }
    return false;
}
bool Column::captured() const { synchronize(); return state->capture || state->drag; }
bool Column::pending() const {
    synchronize();
    // The first layout, an IME update and an independently committed graph tick
    // can each require a fresh snapshot with no events left in the graph.
    const auto& s=*state;
    return s.layoutDirty || s.interactionDirty || s.view.frame!=s.graph.frame() || s.graph.pending();
}
const Snapshot& Column::snapshot() const { synchronize(); return state->view; }

const Snapshot& Column::update(int width, int height, std::string backend) {
    synchronize();
    if (width < 0 || height < 0) throw std::invalid_argument("negative viewport");
    graph().validate();
    if (graph().pending()) graph().tick();
    const auto& view = display(width,height,std::move(backend));
    if (graph().recording()) noteView();
    return view;
}
const Snapshot& Column::display(int width,int height,std::string backend) {
    synchronize();
    auto& s = *state;
    // An exposure can replay the published snapshot without layout or graph reads.
    if (s.initialized && !s.layoutDirty && !s.interactionDirty && s.view.width == width && s.view.height == height &&
        s.view.frame == s.graph.frame() && s.backendName == backend) return s.view;
    struct Guard {
        bool& busy;
        explicit Guard(bool& b) : busy(b) { busy = true; }
        ~Guard() { busy = false; }
    } guard(s.building);
    ViewStats stats{s.stats.layoutPasses};
    const bool relayout=s.needsLayout(width,height);
    if (relayout) {
        s.layout(width,height);
        ++stats.layoutPasses;
    }
    Snapshot next{width,height,s.graph.frame(),{}};
    next.rows.reserve(s.rows.size());
    State::Target focus, capture;
    decltype(s.viewports) viewports;
    bool waiting=false;
    auto entryId=s.enterLayer();
    auto entry=s.resolveEntry();
    if (entry) entryId=entry->focus;
    for (auto& [id,button]:s.selectionButtons)
        button.next=std::any_cast<std::int64_t>(s.graph.internalRead(button.key.erase()));
    for (auto& [id,key]:s.actionKeys)
        key.next=std::any_cast<std::int64_t>(s.graph.internalRead(key.value.erase()));
    // Owner ranges stay ordered. Only a keyed list may permute its contents.
    // Index that previous visible slice alone, leaving static lists on the merge path.
    std::size_t previous = 0;
    std::unordered_map<std::uint64_t,std::size_t> keyed;
    for (std::size_t i=0;i<s.rows.size();++i) {
        const auto& r = s.rows[i];
        auto box = s.boxes[i];
        const bool enabled = s.allowed(r);
        auto destination=entryId;
        if (r.list && r.list->model) {
            keyed.clear();
            while (previous<s.view.rows.size() && s.view.rows[previous].id<r.id+keyRange) {
                auto id = s.view.rows[previous].id;
                if (id>=r.id) keyed.emplace(id,previous);
                ++previous;
            }
        }
        auto append = [&](std::uint64_t id, ct_rect rect, std::int64_t index, const ListItem* item=nullptr,
                          std::optional<ListPosition> position={}) {
            auto prior = s.view.rows.size();
            if (item) {
                auto found = keyed.find(id);
                if (found!=keyed.end()) prior = found->second;
            } else {
                while (previous<s.view.rows.size() && s.view.rows[previous].id<id) ++previous;
                if (previous<s.view.rows.size() && s.view.rows[previous].id==id) prior = previous;
            }
            const RowSnapshot* old = prior<s.view.rows.size() ? &s.view.rows[prior] : nullptr;
            bool active = enabled && (r.role==Role::Button || r.field) && rect.w>0 && rect.h>0;
            bool held = active && old && s.capture==prior;
            if (held) {
                // A press on one selection cannot be released on another.
                auto button=s.selectionButtons.find(r.id);
                if (button!=s.selectionButtons.end() && button->second.next!=button->second.published)
                    held=false;
                auto action=s.actionKeys.find(r.id);
                if (action!=s.actionKeys.end() && action->second.next!=action->second.published)
                    held=false;
            }
            bool selected = active && (destination ? id==*destination : old && s.focus==prior);
            if (held) capture = next.rows.size();
            if (selected) focus = next.rows.size();
            std::string name;
            if (item) {
                name = item->label.empty() ? r.list->emptyLabel : item->label;
                if (!old || old->name!=name) ++stats.generated;
            } else if (r.list) {
                if (old) name = old->name;
                else {
                    s.graph.project([&]{ name = r.list->label(index); });
                    ++stats.generated;
                }
            } else name = r.backend ? backend : r.name;
            auto text = r.formatted ? std::any_cast<std::string>(s.graph.internalRead(r.formatted->erase())) : name;
            if ((r.role==Role::Text || r.role==Role::Button) && r.formatted) name=text;
            auto key = r.list ? r.key+"/"+std::to_string(index) : r.key;
            RowSnapshot row{std::move(key),std::move(name),std::move(text),r.role,rect,r.style.pixels,
                            r.style.color,active && contains(rect,s.x,s.y),held,selected,id,enabled,{}};
            row.position=position;
            if (item && r.list->selection)
                row.selected=index==std::any_cast<std::int64_t>(s.graph.internalRead(r.list->selection->erase()));
            if (r.selected) row.selected=std::any_cast<bool>(s.graph.internalRead(r.selected->erase()));
            if (r.field) {
                const auto& editor=std::any_cast<const detail::Editor&>(s.graph.internalRead(r.field->state.erase()));
                row.text=editor.value;
                row.editor=selected ? s.composition : TextView{};
                row.editor->caret=editor.caret;
                row.editor->anchor=editor.anchor;
            }
            if (rect.w>0 && rect.h>0) {
                if (old && old->drawing && !s.paintDirty && sameVisual(row,*old) &&
                    (!r.custom || row.position==old->position)) {
                    row.drawing = old->drawing;
                    ++stats.reused;
                } else {
                    if (r.labelPaint) {
                        auto custom=r.labelPaint();
                        s.graph.project([&]{ row.drawing=detail::draw(row,custom); });
                    } else if (r.custom) s.graph.project([&]{ row.drawing = detail::draw(row,r.custom); });
                    else row.drawing = detail::draw(row,{});
                    ++stats.painted;
                }
            }
            next.rows.push_back(std::move(row));
        };
        if (!r.list) { append(r.id,box,0); continue; }
        auto range=s.viewport(r,box);
        if (!range.count) continue;
        const auto& viewport=viewports.emplace(r.id,std::move(range)).first->second;
        const auto& items=viewport.items;
        auto first=viewport.first, count=viewport.count, page=viewport.page;
        float pitch = r.style.height+s.style.gap;
        auto visible=[&](std::int64_t k) {
            return k>=0 && k<count-first && float(k)*pitch<box.h &&
                   (!r.list->limit || std::uint64_t(k)<r.list->limit);
        };
        if (enabled && s.navigation && s.navigation->owner==r.id) {
            auto& nav=*s.navigation;
            if (nav.index<count && r.id+std::uint64_t(viewport.key(nav.index))==nav.id) {
                if (visible(nav.index-first)) destination=nav.id;
                else if (s.focus && s.graph.deferredAt(r.list->scroll.erase(),r.list->first.erase())) {
                    // A previous navigation step may just have moved the viewport.
                    // Keep the focus at its row within this intermediate page.
                    auto old=s.view.rows[*s.focus].position->index-s.viewports.at(r.id).first;
                    auto anchor=first+std::min({old,page-1,count-first-1});
                    destination=r.id+std::uint64_t(viewport.key(anchor));
                    waiting=true;
                }
            } else if (items) {
                // A concurrent model replacement may have moved this key.
                // Only the visible slice is eligible for focus or activation.
                for (std::int64_t k=0;visible(k);++k) {
                    if (r.id+std::uint64_t(viewport.key(first+k))==nav.id) {
                        destination=nav.id;
                        break;
                    }
                }
            }
        }
        for (std::int64_t k=0;visible(k);++k) {
            float offset = float(k)*pitch;
            ct_rect rect{box.x,box.y+offset,box.w,std::min(r.style.height,box.h-offset)};
            auto item = items ? &items->at(std::size_t(first+k)) : nullptr;
            auto key = item ? std::int64_t(item->key) : first+k;
            append(r.id+key,rect,key,item,ListPosition{first+k,count});
        }
    }
    if (s.capture && !capture) s.cancel();
    if (s.drag) {
        const auto* field=focus ? &next.rows[*focus] : nullptr;
        if (relayout || !field || field->id!=s.drag->id || field->editor->caret!=s.drag->last ||
            field->text!=s.view.rows[*s.focus].text) {
            s.drag.reset();
        } else {
            s.drag->layout.anchor=field->editor->anchor;
            s.drag->layout.caret=field->editor->caret;
        }
    }
    if (!focus) s.composition={};
    s.focus = focus;
    s.capture = capture;
    s.view = std::move(next);
    s.viewports = std::move(viewports);
    for (auto& [id,button]:s.selectionButtons) button.published=button.next;
    for (auto& [id,key]:s.actionKeys) key.published=key.next;
    s.indexTargets();
    s.stats = stats;
    s.layoutDirty = s.paintDirty = false;
    s.backendName = std::move(backend);
    s.initialized = true;
    s.interactionDirty = false;
    s.edited=false;
    if (entry && focus && s.view.rows[*focus].id==entry->focus) {
        s.entry.reset();
        s.confirmations=std::move(entry->confirms);
        if (entry->scroll) {
            // Send the visible prefix in order, before moving its rows away.
            auto pending=s.confirmations.begin();
            while (pending!=s.confirmations.end() && s.confirm(*pending)) ++pending;
            s.confirmations.erase(s.confirmations.begin(),pending);
            // Scroll only after a successful projection. Normal navigation
            // will validate the saved keys again when that slice arrives.
            s.navigation=entry->scroll;
            auto& v=s.viewports.at(s.navigation->owner);
            s.scrollTo(s.target(*focus),v,v.first,s.navigation->first);
            return s.view;
        }
    }
    if (!waiting || !focus) {
        // A key press on an offscreen destination becomes actionable only
        // after publication. Keep the order, never substitute a recycled row.
        for (auto id:s.confirmations) s.confirm(id);
        s.cancelNavigation();
    }
    return s.view;
}

void Column::noteView() const {
    graph().note("view",[&](std::string& line) {
        auto& v=snapshot();
        line+=" "+std::to_string(v.width)+" "+std::to_string(v.height);
        detail::appendField(line,state->backendName);
        detail::appendJsonField(line,[&](auto& out){ writeRows(out,true); });
    });
}
void Column::record(bool payloads) {
    if (state->capture || state->focus || !state->domains.empty() || state->interactionDirty)
        throw std::logic_error("start recording before interaction");
    graph().record(payloads);
    if (state->initialized) noteView();
}
std::string Column::inspect(bool values) const {
    auto json = graph().inspect(values);
    json.pop_back();
    detail::JsonOutput::append(json,[&](auto& out){ writeRows(out,values); });
    return json;
}
void Column::writeRows(detail::JsonOutput& out,bool values) const {
    auto& view = snapshot();
    using quote = detail::JsonQuote;
    out << ",\"width\":" << view.width << ",\"height\":" << view.height << ",\"rows\":[";
    bool first=true;
    for (auto& row:view.rows) {
        if (!first) out<<',';
        first=false;
        auto b=row.bounds;
        out << "{\"key\":" << quote(row.key) << ",\"id\":" << row.id << ",\"role\":" << int(row.role)
            << ",\"bounds\":[" << b.x << ',' << b.y << ',' << b.w << ',' << b.h << ']'
            << ",\"focus\":" << int(row.focused) << ",\"invoke\":" << int(row.canInvoke());
        if (values) out << ",\"text\":" << quote(row.text);
        if (values && row.selected) out << ",\"selected\":" << int(*row.selected);
        if (values && row.editor) {
            auto& e=*row.editor;
            out << ",\"caret\":" << e.caret << ",\"anchor\":" << e.anchor
                << ",\"preedit\":" << quote(e.preedit) << ",\"start\":" << e.start << ",\"length\":" << e.length;
        }
        out << '}';
    }
    out << "]}";
}
}
