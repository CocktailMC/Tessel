#include <tessel/column.hpp>
#include "list_hints.hpp"
#include "two_way.hpp"
#include <iostream>
#include <random>

using namespace tessel;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while(false)

namespace {
void activationHints() {
    Graph g;
    Column ui(g,{0,0});
    auto list=ui.keyedList("rows",{20});
    auto hints=detail::ListHints::bind(ui,"rows");
    ListModel all({{9,"skip"},{0,"one"},{4,"skip"},{51,"two"},{UINT32_MAX,"three"}});
    auto subset=all.filter([](const ListItem& item){return item.label!="skip";});
    auto hits=subset.matching("t");
    auto source=g.source("data",hits);
    g.wire(source,list.items);
    g.wire(g.source<std::int64_t>("first",0),list.first);
    ui.update(300,100);
    CHECK(!hints->find(0) && !hints->find(51));
    // The graph can be ahead of the published viewport. Route using its
    // original backing offsets, even through two different filters.
    g.set(source,ListModel({{UINT32_MAX,"new"},{51,"moved"}}));
    g.tick();
    ui.route({InputKind::Down,10,10});
    ui.route({InputKind::Up,10,10});
    CHECK(hints->find(51)==3);
    CHECK(ui.invoke("rows/4294967295") && hints->find(UINT32_MAX)==4);
    CHECK(subset.indexOf(UINT32_MAX,hints->find(UINT32_MAX))==2);
    ui.update(300,100);
    CHECK(ui.focus(ui.snapshot().rows.front().id));
    ui.route({InputKind::Enter});
    CHECK(hints->find(UINT32_MAX)==0);
    for (int i=0;i<8;++i) CHECK(ui.invoke("rows/51"));
    CHECK(!hints->find(UINT32_MAX) && hints->find(51)==1);
}

void predicateOrder() {
    auto rows=ListModel::fromLines("a\nb\nc\nd\ne\nf\ng");
    auto odd=rows.filter([](const ListItem& row){return row.key%2;});
    // Every rejection pattern, including a long accepted prefix and no matches.
    for (unsigned mask=0;mask<16;++mask) {
        unsigned calls=0;
        auto subset=odd.filter([&](const ListItem& row) {
            CHECK(row.key==calls*2+1);
            return mask & (1u<<calls++);
        });
        CHECK(calls==4);
        unsigned accepted=0;
        for (unsigned i=0;i<4;++i)
            if (mask & (1u<<i)) CHECK(&subset.at(accepted++)==&rows.at(i*2));
        CHECK(subset.size()==accepted);
        CHECK(subset.retainedRows()==(mask ? rows.size() : 0));
        CHECK((subset==odd)==(mask==15));
    }
    // Predicates may replace the caller's handle during a scan.
    auto result=rows.filter([&](const ListItem& row) {
        rows={};
        return row.key==7;
    });
    CHECK(result.size()==1 && result.at(0).label=="g");
}

void substringSearch() {
    // Most labels contain many slashes, repeated letters and UTF-8 lead
    // bytes. Rare bytes may appear only on rows outside the sample.
    std::vector<ListItem> items;
    for (std::uint32_t i=0;i<1025;++i)
        items.push_back({i*13,"/home/dev/文档/文本/文件夹/aaaaaa/示例"+std::to_string(i)});
    const auto longQuery=std::string(150,'a')+'z';
    items[1].label="";
    items[2].label="/";
    items[3].label="/src/";
    items[4].label="/src/src/";
    items[5].label="xx/src/src/";
    items[6].label="abbaba"; // false candidate followed by an overlapping hit
    items[7].label="文档文字文明🍵";
    items[8].label="aaa"+longQuery;
    items[9].label=std::string("a\0b\0c",5);
    items[10].label="bbbbbbbbbbbbab"; // a frequent byte on an unsampled row
    items[11].label="xsxsxsxsxsx/src/";
    items.back().label="/a/a/a/文件.cpp";
    ListModel all(std::move(items));
    auto verify=[](const ListModel& input,std::string_view query) {
        auto actual=input.matching(query);
        std::size_t count=0;
        for (std::size_t i=0;i<input.size();++i) {
            const auto& row=input.at(i);
            if (row.label.find(query)!=std::string::npos)
                CHECK(&actual.at(count++)==&row);
        }
        CHECK(actual.size()==count);
    };
    for (std::size_t n:{1,255,256,257,1025}) {
        auto rows=all.filter([n](const ListItem& row){return row.key/13<n;});
        for (auto q:{"","/","/s","/src","/src/","/src/src/","/src/src/x","//",
                     "ab","aba","abaa","文","文明","文件","🍵","件.cpp",".CPP","z"})
            verify(rows,q);
        verify(rows,longQuery);
        verify(rows,longQuery+"z");
        verify(rows,std::string_view("a\0b",3));
        // A string_view need not end at the end of its backing string.
        verify(rows,std::string_view("xx/src/y").substr(2,5));
    }
    auto odd=all.filter([](const ListItem& row){return row.key%2;});
    verify(odd,"/src/");
    verify(odd,"文档");
    verify(odd,"文明");
}

void shortComparisons() {
    // Force a nonzero probe offset. A difference anywhere in a candidate
    // must fail, including bytes where the fixed-size comparisons overlap.
    for (std::size_t n=2;n<=17;++n) {
        std::string query(n,'a');
        query[n/2]='b';
        std::vector<ListItem> items;
        for (std::uint32_t i=0;i<512;++i) items.push_back({i,std::string(n,'a')});
        for (std::size_t j=0;j<n;++j) {
            auto& label=items[j+1].label;
            label=query;
            label[j]='x';
        }
        items[100].label=query;
        items[200].label="prefix"+query;
        auto hits=ListModel(std::move(items)).matching(query);
        CHECK(hits.size()==2 && hits.at(0).key==100 && hits.at(1).key==200);
    }
}

void twoWaySearch() {
    // Exhaust all short binary strings, including NULs, empty patterns,
    // overlaps and cuts at either end. Reuse each plan on different rows.
    auto binary=[](unsigned code) {
        std::string result;
        while (code>1) {
            result+=code&1 ? '\xff' : '\0';
            code>>=1;
        }
        return result;
    };
    std::vector<std::string> labels;
    for (unsigned code=1;code<2048;++code) labels.push_back(binary(code));
    for (unsigned code=1;code<256;++code) {
        const auto& query=labels[code-1];
        detail::TwoWaySearch search(query);
        for (auto& label:labels)
            CHECK(search.contains(label)==(label.find(query)!=label.npos));
    }

    // Long patterns with periods that do and do not divide their length.
    std::mt19937 random(813);
    for (int trial=0;trial<1000;++trial) {
        std::string period(1+random()%37,'a');
        for (auto& c:period) c=char('a'+random()%3);
        std::string text;
        while (text.size()<1024) text+=period;
        auto query=text.substr(random()%37,33+random()%300);
        if (trial%2) query[random()%query.size()]='d';
        for (int i=0;i<8;++i) text[random()%text.size()]='d';
        detail::TwoWaySearch search(query);
        CHECK(search.contains(text)==(text.find(query)!=text.npos));
        text.replace(text.size()-query.size(),query.size(),query);
        CHECK(search.contains(text));
    }
}

void longFilter() {
    for (std::size_t n:{31,32,33,4096}) {
        auto query=std::string(n-1,'a')+'b';
        std::vector<ListItem> items{
            {10,std::string(n+3,'a')}, // exactly four rejected starts
            {11,"aaaa"+query},        // first possible start after the fourth
            {12,std::string(32768,'a')},
            {13,std::string(32768,'a')+'b'},
            {14,query.substr(1)}, {15,query}};
        ListModel rows(std::move(items));
        auto matcher=ListMatcher::withHistory();
        auto hits=matcher(rows,query);
        CHECK(hits.size()==3 && matcher.examined()==6);
        CHECK(&hits.at(0)==&rows.at(1) && &hits.at(1)==&rows.at(3) && &hits.at(2)==&rows.at(5));
        CHECK(matcher(rows,query+"c").size()==0 && matcher.examined()==3);
        CHECK(matcher(rows,query)==hits && matcher.examined()==0);
    }

    // Sampling picks the last byte ('b'). On other rows the probe itself
    // is frequent. Resume in the original text, not the probe window.
    std::vector<ListItem> items;
    for (std::uint32_t i=0;i<512;++i) items.push_back({i,std::string(80,'a')});
    auto pattern=std::string(64,'a')+'b';
    items[5].label=std::string(512,'b')+pattern;
    items[7].label=std::string(512,'b');
    items[9].label=std::string(512,'b')+pattern+"tail";
    ListModel all(std::move(items));
    auto odd=all.filter([](const ListItem& row){return row.key%2;});
    auto hits=odd.matching(std::string_view(all.at(9).label).substr(512,pattern.size()));
    CHECK(hits.size()==2 && &hits.at(0)==&all.at(5) && &hits.at(1)==&all.at(9));
}

void narrow() {
    std::string text;
    for (int i=1;i<=100000;++i) text+="行号 #"+std::to_string(i)+"\n";
    auto all=ListModel::fromLines(text);
    ListMatcher match;
    ListModel result;
    auto step=[&](std::string_view query,std::size_t visits,std::size_t expected) {
        result=match(all,query);
        CHECK(match.examined()==visits && result.size()==expected);
        CHECK(result==all.matching(query));
        CHECK(result.retainedRows()==(expected ? all.size() : 0));
    };
    step("行",100000,100000);
    step("4",100000,40951);
    step("42",40951,3970);
    step("42",0,3970);
    step("421",3970,300);
    step("4210",300,20);
    step("42",100000,3970); // deletion broadens the search
    step("42x",3970,0);
    step("42xy",0,0);
    step("42xz",0,0); // another extension of the same known miss
    step("42z",100000,0);
    step("",0,100000);
    step("4",100000,40951);
    result={}; // the hint must not own the old result index
    step("42",100000,3970);
}

void history() {
    std::string text;
    for (int i=1;i<=100000;++i) text+="行号 #"+std::to_string(i)+"\n";
    auto all=ListModel::fromLines(text);
    auto match=ListMatcher::withHistory();
    auto step=[&](std::string_view query,std::size_t visits) {
        // Drop every returned model before the next edit.
        CHECK(match(all,query)==all.matching(query));
        CHECK(match.examined()==visits && match.historyBytes()<=4*1024*1024);
    };
    step("4",100000);
    step("42",40951);
    step("421",3970);
    step("42",0);
    step("421",0);
    step("42",0);
    step("4",0);
    step("429",3970); // use the longest prefix, even if it's not the newest
    step("43",40951);
    step("43x",3970);
    step("43xy",0);
    step("行",100000);
    step("行",0);
    CHECK(match.historyBytes()>0);
    auto copy=match;
    step("",0);
    CHECK(match.historyBytes()==0);
    CHECK(copy(all,"4")==all.matching("4") && copy.examined()==0);
    step("4",100000);
    CHECK(match({},"4").size()==0 && match.historyBytes()==0);
}

void limits() {
    auto rows=ListModel::fromLines("q0\nq1\nq2\nq3\nq4\nq5\nq6\nq7\nq8");
    auto match=ListMatcher::withHistory();
    for (int i=0;i<8;++i) CHECK(match(rows,"q"+std::to_string(i)).size()==1);
    CHECK(match(rows,"q0").size()==1 && match.examined()==0);
    CHECK(match(rows,"q8").size()==1 && match.examined()==9);
    CHECK(match(rows,"q0").size()==1 && match.examined()==0);
    CHECK(match(rows,"q1").size()==1 && match.examined()==9); // least recently used

    // Measure the actual allocation instead of assuming a vector growth policy.
    auto probe=ListMatcher::withHistory();
    CHECK(probe(rows,"q2").size()==1);
    auto bytes=probe.historyBytes();
    CHECK(bytes>=2+sizeof(std::uint32_t));
    auto one=ListMatcher::withHistory(bytes);
    CHECK(one(rows,"q2").size()==1 && one.historyBytes()==bytes);
    CHECK(one(rows,"q1").size()==1 && one.historyBytes()==bytes);
    CHECK(one(rows,"q1").size()==1 && one.examined()==0);
    CHECK(one(rows,"q2").size()==1 && one.examined()==9);

    auto tiny=ListMatcher::withHistory(2);
    for (auto miss:{"x","y","z"}) CHECK(!tiny(rows,miss).size() && tiny.examined()==9);
    CHECK(tiny.historyBytes()==2);
    CHECK(!tiny(rows,"y").size() && tiny.examined()==0);
    CHECK(!tiny(rows,"x").size() && tiny.examined()==9);
    CHECK(!tiny(rows,"abc").size() && tiny.historyBytes()==2);
    CHECK(!tiny(rows,"abc").size() && tiny.examined()==9);

    rows=ListModel::fromLines("aa\nab\nb");
    for (auto small:{ListMatcher::withHistory(0),ListMatcher::withHistory(2)}) {
        auto held=small(rows,"a");
        CHECK(held.size()==2 && small.historyBytes()==0);
        CHECK(small(rows,"ab").size()==1 && small.examined()==2);
        CHECK(small(rows,"ab").size()==1 && small.examined()==3);
        CHECK(small.historyBytes()==0);
    }
}

void editHistory() {
    Graph g;
    Column ui(g);
    auto field=ui.textField("query","搜索");
    auto rows=ListModel::fromLines("蓝天\n蓝色\n红色");
    auto match=ListMatcher::withHistory();
    auto filter=g.combine<ListModel,std::string,ListModel>("filter",std::ref(match));
    g.wire(g.source("data",rows),filter.left);
    g.wire(field.value,filter.right);
    ui.update(240,120);
    ui.route({InputKind::Tab});
    auto step=[&](TextEdit edit,std::string_view query,std::size_t visits) {
        CHECK(ui.editText(edit));
        ui.update(240,120);
        CHECK(g.read(field.value)==query && match.examined()==visits);
        CHECK(g.read(filter.out)==rows.matching(query));
    };
    step({EditKind::Insert,"蓝"},"蓝",3);
    step({EditKind::Insert,"色"},"蓝色",2);
    step({EditKind::Backspace},"蓝",0);
    step({EditKind::Undo},"蓝色",0);
    step({EditKind::Redo},"蓝",0);
    step({EditKind::Backspace},"",0);
    CHECK(match.historyBytes()==0);
    step({EditKind::Undo},"蓝",3);
}

void sourceIdentity(ListMatcher match) {
    auto all=ListModel::fromLines("蓝色\n红色\n蓝色\n黄色");
    auto left=all.filter([](const ListItem& row){return row.key<=2;});
    auto right=all.filter([](const ListItem& row){return row.key>2;});
    auto first=match(left,"蓝");
    auto second=match(right,"蓝色");
    CHECK(match.examined()==2 && first.at(0).key==1 && second.at(0).key==3);
    CHECK(first!=second);
    CHECK(match(left,"黄").size()==0);
    CHECK(match(right,"黄色").at(0).key==4);
    auto replacement=ListModel::fromLines("黄色\n蓝色");
    CHECK(match(replacement,"黄色").at(0).key==1);
    CHECK(match(replacement,"黄色")==ListModel::fromLines("黄色"));
    // The old input slice has gone away, but its previous match is still live.
    auto slice=all.filter([](const ListItem& row){return row.key!=3;});
    auto retained=match(slice,"蓝");
    slice={};
    CHECK(match(right,"蓝色").at(0).key==3 && retained.at(0).key==1);
}

void rollback(ListMatcher match) {
    Graph g;
    auto data=g.source("data",ListModel::fromLines("aa\nabb\nac\nxx"));
    auto other=g.source("other",ListModel::fromLines("abb\nac\nxx\naa"));
    auto query=g.source("query",std::string("a"));
    auto filter=g.combine<ListModel,std::string,ListModel>("filter",match);
    bool fail=false;
    auto count=g.map<ListModel,std::size_t>("count",[&](const ListModel& rows) {
        if (fail) throw std::invalid_argument("abort");
        return rows.size();
    });
    auto wire=g.wire(data,filter.left);
    g.wire(query,filter.right);
    g.wire(filter.out,count.in);
    g.validate();
    CHECK(g.read(count.out)==3);
    fail=true;
    g.set(query,"ab");
    try { g.tick(); CHECK(false); } catch (const std::invalid_argument&) {}
    CHECK(g.frame()==0 && g.read(query)=="a" && g.read(count.out)==3);
    g.discardInputs();
    fail=false;
    g.rewire(0,wire,"other.out",Policy::Batched,true);
    g.set(query,"abb");
    g.tick();
    CHECK(g.read(filter.out).at(0).key==2 && g.read(count.out)==1);
    g.rewire(0,wire,"other.out",Policy::Batched);
    CHECK(g.read(filter.out).at(0).key==1);
    g.set(query,"abbb");
    g.tick();
    CHECK(g.read(filter.out).retainedRows()==0);
    g.set(other,ListModel::fromLines("abbbc\nother"));
    g.set(query,"abbbc");
    g.tick();
    CHECK(g.read(count.out)==1 && g.read(filter.out).at(0).label=="abbbc");
}

void releaseOnUnmount() {
    auto all=ListModel::fromLines("ab\nac\nb");
    Graph g;
    ListMatcher match;
    g.validate();
    for (int i=0;i<50;++i) {
        auto scope=g.scope();
        g.edit([&]{
            scope=g.mount("search",[&](Graph& child) {
                auto filter=child.combine<ListModel,std::string,ListModel>("filter",std::ref(match));
                child.wire(child.source("data",all),filter.left);
                child.wire(child.source("query",std::string("a")),filter.right);
                return child.expose(filter.out);
            }).scope;
        });
        CHECK(match(all,"a").size()==2 && match.examined()==0);
        g.edit([&]{g.unmount(scope);});
        CHECK(match(all,"ab").size()==1 && match.examined()==3);
        CHECK(g.stats().nodes==0 && g.stats().slots==0);
    }
    auto cached=std::make_shared<ListMatcher>(ListMatcher::withHistory());
    std::weak_ptr<ListMatcher> lifetime=cached;
    auto scope=g.scope();
    g.edit([&]{
        scope=g.mount("history",[&](Graph& child) {
            auto filter=child.combine<ListModel,std::string,ListModel>("filter",
                [cached](const auto& rows,const auto& q){return (*cached)(rows,q);});
            child.wire(child.source("data",all),filter.left);
            child.wire(child.source("query",std::string("a")),filter.right);
            return child.expose(filter.out);
        }).scope;
    });
    CHECK(cached->historyBytes()>0);
    cached.reset();
    CHECK(!lifetime.expired());
    g.edit([&]{g.unmount(scope);});
    CHECK(lifetime.expired());
}
}

int main() try {
    activationHints();
    predicateOrder();
    substringSearch();
    shortComparisons();
    twoWaySearch();
    longFilter();
    narrow();
    history();
    limits();
    editHistory();
    for (auto match:{ListMatcher{},ListMatcher::withHistory()}) {
        sourceIdentity(match);
        rollback(match);
    }
    releaseOnUnmount();
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
