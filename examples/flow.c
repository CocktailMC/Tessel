#include <tessel/graph.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TRY(expr) do { if ((expr)!=CTG_OK) { fprintf(stderr,"%s\n",ctg_error()); goto end; } } while(0)
int main(int argc,char** argv) {
    ctg_graph* g=NULL;
    ctg_value_out left,right;
    ctg_bytes bytes;
    int64_t x,y;
    FILE* file=NULL;
    char* data=NULL;
    int rc=1;
    TRY(ctg_create(CTG_ABI_V1,&g));
    int list=argc==3 && (!strcmp(argv[1],"--list") || !strcmp(argv[1],"--list-replay"));
    if (list) {
        ctg_value_in label;
        ctg_list_ports items;
        ctg_index_ports first,selected;
        TRY(ctg_number(g,"chosen","选中索引",&label));
        TRY(ctg_indexed_list(g,"items","项目 ",1000000,32,0,&items));
        TRY(ctg_scroll_position(g,"offset",1000000,&first));
        TRY(ctg_last_index(g,"selection",-1,&selected));
        TRY(ctg_wire_i64_event(g,items.scroll,first.in,CTG_BATCHED,NULL));
        TRY(ctg_wire_value(g,first.value,items.first,CTG_BATCHED,NULL));
        TRY(ctg_wire_i64_event(g,items.activate,selected.in,CTG_BATCHED,NULL));
        TRY(ctg_wire_value(g,selected.value,label,CTG_BATCHED,NULL));
        left=first.value;
        right=selected.value;
    } else {
        ctg_panel_ports a,b;
        ctg_event_out reset;
        TRY(ctg_panel(g,"left","计数器 A",0,&a));
        TRY(ctg_panel(g,"right","计数器 B",10,&b));
        TRY(ctg_button(g,"reset","全部重置",&reset));
        TRY(ctg_wire_event(g,reset,a.reset,CTG_BATCHED,NULL));
        TRY(ctg_wire_event(g,reset,b.reset,CTG_BATCHED,NULL));
        left=a.value;
        right=b.value;
    }
    if (list && !strcmp(argv[1],"--list")) {
        TRY(ctg_run(g,"Tessel List",420,540,argv[2]));
    } else if (argc==2) {
        TRY(ctg_run(g,"Tessel Panels",420,440,argv[1]));
    } else if (argc==3 && (list || !strcmp(argv[1],"--replay"))) {
        file=fopen(argv[2],"rb");
        if (!file || fseek(file,0,SEEK_END)) goto end;
        long n=ftell(file);
        if (n<=0 || n>64*1024*1024 || fseek(file,0,SEEK_SET)) goto end;
        data=malloc((size_t)n);
        if (!data || fread(data,1,(size_t)n,file)!=(size_t)n) goto end;
        TRY(ctg_replay(g,data,(size_t)n));
        TRY(ctg_read(g,left,&x));
        TRY(ctg_read(g,right,&y));
        printf("%lld %lld\n",(long long)x,(long long)y);
        TRY(ctg_inspect(g,1,&bytes));
        puts(bytes.data);
        TRY(ctg_svg(g,&bytes));
        fwrite(bytes.data,1,bytes.size,stdout);
    } else { fprintf(stderr,"flow_c23 <font> | --replay file | --list <font> | --list-replay file\n"); goto end; }
    rc=0;
end:
    free(data);
    if (file) fclose(file);
    ctg_destroy(g);
    return rc;
}
