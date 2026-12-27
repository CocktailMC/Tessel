#include <tessel/graph.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>

static_assert(sizeof(ctg_value_out)==8 && sizeof(ctg_event_in)==8);
static_assert(sizeof(ctg_panel_ports)==24 && sizeof(ctg_state)==24);
#define CHECK(x) do { if (!(x)) {fprintf(stderr,"%d: %s: %s\n",__LINE__,#x,ctg_error()); return 1;} } while(0)
int main(void) {
    ctg_graph *g=NULL,*other=NULL;
    CHECK(ctg_abi_version()==CTG_ABI_V1);
    CHECK(ctg_create(0,&g)==CTG_VERSION && !g && *ctg_error());
    CHECK(ctg_create(CTG_ABI_V1,&g)==0);
    CHECK(ctg_create(CTG_ABI_V1,&other)==0);
    CHECK(ctg_tick(NULL)==CTG_ARGUMENT);
    ctg_value_out x,y;
    CHECK(ctg_source(g,"x",1,NULL)==CTG_ARGUMENT);
    CHECK(ctg_source(g,"x",1,&x)==0);
    CHECK(ctg_source(g,"y",2,&y)==0);
    ctg_event_out e;
    CHECK(ctg_events(g,"events",&e)==0);
    ctg_counter_ports n;
    CHECK(ctg_counter(g,"count",0,&n)==0);
    CHECK(ctg_wire_event(g,(ctg_event_out){x.id},n.inc,CTG_BATCHED,NULL)==CTG_HANDLE);
    CHECK(ctg_wire_event(g,e,n.inc,90,NULL)==CTG_ARGUMENT);
    CHECK(ctg_wire_event(g,e,n.inc,CTG_DEFERRED,NULL)==0);
    ctg_sum_ports sum;
    CHECK(ctg_sum(g,"sum",&sum)==0);
    uint64_t w=0,replacement=0;
    CHECK(ctg_wire_value(g,x,sum.left,CTG_BATCHED,&w)==0);
    CHECK(ctg_validate(g)==CTG_INVALID);
    CHECK(ctg_wire_value(g,y,sum.right,CTG_BATCHED,NULL)==0);
    CHECK(ctg_validate(g)==0);
    int64_t v;
    CHECK(ctg_read(other,sum.out,&v)==CTG_HANDLE);
    CHECK(ctg_read(g,sum.out,&v)==0 && v==3);
    CHECK(ctg_emit(g,e)==0 && ctg_emit(g,e)==0 && ctg_tick(g)==0);
    CHECK(ctg_read(g,n.value,&v)==0 && v==0);
    CHECK(ctg_rewire(g,0,w,"sum.out",CTG_DEFERRED,1,&replacement)==CTG_INVALID);
    CHECK(ctg_rewire(g,0,w,"events.out",CTG_BATCHED,0,&replacement)==CTG_INVALID);
    CHECK(ctg_rewire(g,0,w,"y.out",CTG_BATCHED,1,&replacement)==0);
    CHECK(ctg_read(g,sum.out,&v)==0 && v==3);
    CHECK(ctg_rewire(g,0,w,"y.out",CTG_BATCHED,0,&replacement)==0 && replacement!=w);
    CHECK(ctg_rewire(g,0,replacement,"x.out",CTG_BATCHED,0,&w)==CTG_INVALID);
    CHECK(ctg_tick(g)==0 && ctg_read(g,n.value,&v)==0 && v==2);
    CHECK(ctg_read(g,sum.out,&v)==0 && v==4);
    ctg_state state;
    CHECK(ctg_get_state(g,&state)==0 && state.frame==2 && state.revision==1);
    ctg_bytes json;
    CHECK(ctg_inspect(g,0,&json)==0 && json.size==strlen(json.data) && !strstr(json.data,"\"value\":"));
    CHECK(ctg_set(g,y,INT64_MAX)==0 && ctg_tick(g)==CTG_RUNTIME);
    CHECK(ctg_read(g,sum.out,&v)==0 && v==4);
    ctg_destroy(g);
    ctg_destroy(other);
    ctg_destroy(NULL);
    return 0;
}
