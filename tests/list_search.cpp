#include <tessel/column.hpp>
#include <iostream>

using namespace tessel;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while(false)

namespace {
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

void sourceIdentity() {
    auto all=ListModel::fromLines("蓝色\n红色\n蓝色\n黄色");
    auto left=all.filter([](const ListItem& row){return row.key<=2;});
    auto right=all.filter([](const ListItem& row){return row.key>2;});
    ListMatcher match;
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

void rollback() {
    Graph g;
    auto data=g.source("data",ListModel::fromLines("aa\nabb\nac\nxx"));
    auto other=g.source("other",ListModel::fromLines("abb\nac\nxx\naa"));
    auto query=g.source("query",std::string("a"));
    auto filter=g.combine<ListModel,std::string,ListModel>("filter",ListMatcher{});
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
}
}

int main() try {
    predicateOrder();
    narrow();
    sourceIdentity();
    rollback();
    releaseOnUnmount();
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
