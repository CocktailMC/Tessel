#include <tessel/graph.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#endif

#define TRY(expr) do { if ((expr)!=CTG_OK) { fprintf(stderr,"%s\n",ctg_error()); goto end; } } while(0)
static ctg_status text_frame(ctg_graph* g) {
    ctg_status rc=ctg_update(g,420,460);
    if (rc) return rc;
    ctg_bytes view;
    rc=ctg_inspect(g,1,&view);
    if (!rc) puts(view.data);
    return rc;
}

static int record_text(ctg_graph* g,const char* path) {
    uint32_t accepted;
    ctg_bytes tape;
    TRY(ctg_record(g,1));
#define EDIT(kind,s,start,len,flags) do { \
    TRY(ctg_edit_text(g,kind,(ctg_bytes){s,sizeof(s)-1},start,len,flags,&accepted)); \
    if (!accepted) goto end; \
} while(0)
    TRY(text_frame(g));
    TRY(ctg_route(g,CTG_TAB,0,0,0));
    EDIT(CTG_EDIT_COMPOSE,"lan",1,2,0);
    TRY(ctg_route(g,CTG_ENTER,0,0,0));
    TRY(text_frame(g));
    EDIT(CTG_EDIT_INSERT,"蓝",-1,0,0);
    EDIT(CTG_EDIT_INSERT,"蓝",-1,0,0);
    TRY(text_frame(g));
    EDIT(CTG_EDIT_INSERT,"🍵A",-1,0,0);
    TRY(text_frame(g));
    EDIT(CTG_EDIT_PLACE,"",1,0,0);
    EDIT(CTG_EDIT_PLACE,"",3,0,CTG_SHIFT);
    TRY(text_frame(g));
    EDIT(CTG_EDIT_COMPOSE,"lv",2,0,0);
    TRY(text_frame(g));
    TRY(ctg_route(g,CTG_CANCEL,0,0,0));
    EDIT(CTG_EDIT_INSERT,"绿",-1,0,0);
    TRY(ctg_route(g,CTG_ENTER,0,0,0));
    TRY(ctg_route(g,CTG_ENTER,0,0,CTG_REPEAT));
    TRY(text_frame(g));
    EDIT(CTG_EDIT_HOME,"",-1,0,0);
    EDIT(CTG_EDIT_DELETE_FORWARD,"",-1,0,0);
    EDIT(CTG_EDIT_END,"",-1,0,0);
    EDIT(CTG_EDIT_BACKSPACE,"",-1,0,0);
    TRY(text_frame(g));
    EDIT(CTG_EDIT_SELECT_ALL,"",-1,0,0);
    EDIT(CTG_EDIT_INSERT,"<&",-1,0,0);
    TRY(text_frame(g));
    EDIT(CTG_EDIT_LEFT,"",-1,0,CTG_SHIFT);
    TRY(text_frame(g));
    EDIT(CTG_EDIT_RIGHT,"",-1,0,0);
    TRY(ctg_route(g,CTG_BLUR,0,0,0));
    TRY(ctg_edit_text(g,CTG_EDIT_INSERT,(ctg_bytes){"ignored",7},-1,0,0,&accepted));
    if (accepted) goto end;
    TRY(text_frame(g));
#undef EDIT
    TRY(ctg_stop(g,&tape));
    FILE* file=fopen(path,"wb");
    if (!file) goto end;
    size_t written=fwrite(tape.data,1,tape.size,file);
    return fclose(file)!=0 || written!=tape.size;
end:
    return 1;
}

static char* read_file(const char* path,long limit,size_t* length) {
    FILE* file=fopen(path,"rb");
    char* data=NULL;
    if (!file || fseek(file,0,SEEK_END)) goto end;
    long size=ftell(file);
    if (size<0 || size>limit || fseek(file,0,SEEK_SET)) goto end;
    data=malloc((size_t)size+1);
    if (!data || fread(data,1,(size_t)size,file)!=(size_t)size) goto end;
    if (fgetc(file)!=EOF || ferror(file)) goto end;
    fclose(file);
    *length=(size_t)size;
    data[size]='\0';
    return data;
end:
    free(data);
    if (file) fclose(file);
    fprintf(stderr,"cannot load file: %s\n",path);
    return NULL;
}

static int save_recording(const char* path,ctg_bytes tape) {
#ifdef _WIN32
    // The legacy Windows CRT may ignore fopen's exclusive 'x' flag.
    int fd=_open(path,_O_WRONLY|_O_CREAT|_O_EXCL|_O_BINARY,_S_IREAD|_S_IWRITE);
    if (fd<0) return 0;
    int n=_write(fd,tape.data,(unsigned)tape.size);
    return _close(fd)==0 && n>=0 && (size_t)n==tape.size;
#else
    FILE* file=fopen(path,"wbx");
    if (!file) return 0;
    size_t n=fwrite(tape.data,1,tape.size,file);
    return fclose(file)==0 && n==tape.size;
#endif
}

static int32_t result_rank(const char* text) {
    if (!*text || text[strspn(text,"0123456789")]) return 0;
    errno=0;
    unsigned long rank=strtoul(text,NULL,10);
    return !errno && rank<=INT32_MAX ? (int32_t)rank : 0;
}

static ctg_status search_data(ctg_graph* g,ctg_model_out* out) {
    const size_t count=100000;
    ctg_list_item* rows=malloc(count*sizeof(*rows));
    char (*labels)[32]=malloc(count*sizeof(*labels));
    ctg_status status=CTG_RUNTIME;
    if (!rows || !labels) { fputs("cannot allocate search rows\n",stderr); goto done; }
    for (size_t i=0;i<count;++i) {
        unsigned key=(unsigned)i+1;
        int n=snprintf(labels[i],sizeof labels[i],"%s #%u",key%2 ? "蓝色" : "绿色",key);
        if (n<0 || (size_t)n>=sizeof labels[i]) goto done;
        rows[i]=(ctg_list_item){key,{labels[i],(size_t)n}};
    }
    status=ctg_model_source(g,"data",rows,count,out);
done:
    free(labels);
    free(rows);
    return status;
}

int main(int argc,char** argv) {
    ctg_graph* g=NULL;
    ctg_value_out left,right;
    ctg_bytes bytes;
    int64_t x,y;
    const char* recording=NULL;
    char* tape=NULL;
    size_t tape_size=0;
    int rc=1;
    TRY(ctg_create(CTG_ABI_V1,&g));
    if (((argc==6 && !strcmp(argv[1],"--search")) ||
         ((argc==6 || argc==7) && !strcmp(argv[1],"--search-pick"))) &&
        !strcmp(argv[argc-2],"--record")) {
        recording=argv[argc-1];
        argc-=2;
    }
    int list=argc==3 && (!strcmp(argv[1],"--list") || !strcmp(argv[1],"--list-replay"));
    int pick=(argc==4 || argc==5) && !strcmp(argv[1],"--search-pick");
    int search_window=(argc==3 || argc==4) && !strcmp(argv[1],"--search");
    int search_replay=(argc==3 || argc==4) && !strcmp(argv[1],"--search-replay");
    int search=pick || search_window || search_replay;
    const char* source=pick ? argv[2] : (search && argc==4 ? argv[3] : NULL);
    int32_t rank=pick && argc==5 ? result_rank(argv[4]) : 1;
    if (!rank) { fputs("invalid result rank\n",stderr); goto end; }
    int text=argc==3 && (!strcmp(argv[1],"--text") || !strcmp(argv[1],"--text-record") || !strcmp(argv[1],"--text-replay"));
    if (search_replay || (argc==3 && (!strcmp(argv[1],"--replay") || !strcmp(argv[1],"--list-replay")
                                  || !strcmp(argv[1],"--text-replay")))) {
        tape=read_file(argv[2],64*1024*1024,&tape_size);
        if (!tape) goto end;
    }
    ctg_text_field_ports field;
    ctg_text_length_ports length;
    ctg_last_text_ports last;
    ctg_model_filter_ports filter;
    ctg_model_out model;
    if (search) {
        ctg_value_in matches={0},chosen;
        ctg_keyed_list_ports items;
        ctg_model_position_ports position;
        ctg_index_ports selected;
        if (source) {
            size_t length;
            char* data=read_file(source,INT32_MAX,&length);
            if (!data) goto end;
            ctg_status status=ctg_model_lines(g,"file",(ctg_bytes){data,length},&model);
            free(data);
            TRY(status);
        } else TRY(search_data(g,&model));
        TRY(ctg_text_field(g,"query","输入关键词筛选",(ctg_bytes){0},&field));
        // Select the previous numeric layout only from its header, never from a view.
        const char* marker=tape ? strstr(tape,"{\"key\":\"matches\",\"op\":\"map\"") : NULL;
        int legacy=marker && (size_t)(marker-tape)<strcspn(tape,"\n");
        if (legacy) {
            TRY(ctg_label(g,"matchesTitle","匹配行数"));
            TRY(ctg_number(g,"matches","匹配行数",&matches));
            TRY(ctg_label(g,"chosenTitle","已选键"));
            TRY(ctg_number(g,"chosen","已选键",&chosen));
            TRY(ctg_keyed_list(g,"items",32,0,&items));
        } else {
            ctg_search_panel_ports panel;
            TRY(ctg_search_panel(g,"items",&panel));
            TRY(ctg_wire_model(g,model,panel.source,CTG_BATCHED,NULL));
            items=panel.list;
            chosen=panel.selected;
        }
        TRY(ctg_model_filter(g,"filter",&filter));
        TRY(ctg_model_position(g,"offset",&position));
        TRY(ctg_last_index(g,"selection",-1,&selected));
        TRY(ctg_wire_model(g,model,filter.items,CTG_BATCHED,NULL));
        TRY(ctg_wire_text_value(g,field.value,filter.query,CTG_BATCHED,NULL));
        TRY(ctg_wire_model(g,filter.out,items.items,CTG_BATCHED,NULL));
        TRY(ctg_wire_model(g,filter.out,position.items,CTG_BATCHED,NULL));
        TRY(ctg_wire_i64_event(g,items.scroll,position.scroll,CTG_BATCHED,NULL));
        TRY(ctg_wire_value(g,position.first,items.first,CTG_BATCHED,NULL));
        if (legacy) TRY(ctg_wire_value(g,position.count,matches,CTG_BATCHED,NULL));
        TRY(ctg_wire_i64_event(g,items.activate,selected.in,CTG_BATCHED,NULL));
        TRY(ctg_wire_value(g,selected.value,chosen,CTG_BATCHED,NULL));
        left=position.first;
        right=selected.value;
    } else if (text) {
        ctg_count_text_ports inserts;
        ctg_counter_ports submits;
        TRY(ctg_text_field(g,"query","输入文字，按回车提交",(ctg_bytes){0},&field));
        TRY(ctg_text_length(g,"length",&length));
        TRY(ctg_count_text(g,"inserts",&inserts));
        TRY(ctg_last_text(g,"last",&last));
        TRY(ctg_counter(g,"submits",0,&submits));
        TRY(ctg_wire_text_value(g,field.value,length.in,CTG_BATCHED,NULL));
        TRY(ctg_wire_text_event(g,field.inserted,inserts.in,CTG_BATCHED,NULL));
        TRY(ctg_wire_text_event(g,field.inserted,last.in,CTG_BATCHED,NULL));
        TRY(ctg_wire_event(g,field.submit,submits.inc,CTG_BATCHED,NULL));
        const struct { const char *key,*label,*title; ctg_value_out value; } metrics[]={
            {"size","sizeTitle","字符数",length.out},
            {"fragments","fragmentsTitle","插入次数",inserts.value},
            {"sent","sentTitle","提交次数",submits.value}
        };
        for (size_t i=0;i<sizeof(metrics)/sizeof(metrics[0]);++i) {
            ctg_value_in number;
            TRY(ctg_label(g,metrics[i].label,metrics[i].title));
            TRY(ctg_number(g,metrics[i].key,metrics[i].title,&number));
            TRY(ctg_wire_value(g,metrics[i].value,number,CTG_BATCHED,NULL));
        }
        left=inserts.value;
        right=submits.value;
    } else if (list) {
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
    if (pick || search_window) {
        if (recording) TRY(ctg_record(g,1));
        TRY(ctg_update(g,480,640));
        TRY(ctg_route(g,CTG_TAB,0,0,0));
        if (pick) {
            uint32_t accepted;
            size_t count;
            if (*argv[3]) {
                TRY(ctg_edit_text(g,CTG_EDIT_INSERT,(ctg_bytes){argv[3],strlen(argv[3])},-1,0,0,&accepted));
                if (!accepted) { fputs("query was not accepted\n",stderr); goto end; }
            }
            TRY(ctg_update(g,480,640));
            TRY(ctg_read_model_size(g,filter.out,&count));
            if ((size_t)rank<=count) {
                if (rank>1) {
                    TRY(ctg_scroll(g,60,176,rank-1));
                    TRY(ctg_update(g,480,640));
                }
                TRY(ctg_route(g,CTG_ARROW_DOWN,0,0,0));
                TRY(ctg_route(g,CTG_ENTER,0,0,0));
                TRY(ctg_update(g,480,640));
                ctg_list_item expected;
                TRY(ctg_read_model_item(g,filter.out,(size_t)(rank-1),&expected));
                TRY(ctg_read(g,right,&y));
                if (y!=expected.key) { fputs("could not select requested result\n",stderr); goto end; }
            }
        } else TRY(ctg_run(g,"Tessel Flow Search",480,640,argv[2]));
        if (recording) {
            TRY(ctg_stop(g,&bytes));
            if (!save_recording(recording,bytes)) { perror("cannot save recording"); goto end; }
        }
    } else if (search_replay && source) {
        TRY(ctg_replay(g,tape,tape_size));
    } else if (text && !strcmp(argv[1],"--text-record")) {
        rc=record_text(g,argv[2]);
        goto end;
    } else if (text && !strcmp(argv[1],"--text")) {
        TRY(ctg_update(g,420,460));
        TRY(ctg_route(g,CTG_TAB,0,0,0));
        TRY(ctg_run(g,"Tessel Text",420,460,argv[2]));
    } else if (list && !strcmp(argv[1],"--list")) {
        TRY(ctg_run(g,"Tessel List",420,540,argv[2]));
    } else if (argc==2) {
        TRY(ctg_run(g,"Tessel Panels",420,440,argv[1]));
    } else if (tape) {
        TRY(ctg_replay(g,tape,tape_size));
        TRY(ctg_read(g,left,&x));
        TRY(ctg_read(g,right,&y));
        if (search) {
            size_t count;
            TRY(ctg_read_model_size(g,filter.out,&count));
            printf("%zu ",count);
        }
        if (text) {
            int64_t scalars;
            TRY(ctg_read_text(g,field.value,&bytes));
            puts(bytes.data);
            TRY(ctg_read_text(g,last.value,&bytes));
            puts(bytes.data);
            TRY(ctg_read(g,length.out,&scalars));
            printf("%lld ",(long long)scalars);
        }
        printf("%lld %lld\n",(long long)x,(long long)y);
        TRY(ctg_inspect(g,1,&bytes));
        puts(bytes.data);
        TRY(ctg_svg(g,&bytes));
        fwrite(bytes.data,1,bytes.size,stdout);
    } else { fprintf(stderr,"flow_c23 <font> | --replay file | --list <font> | --list-replay file | --text <font> | --text-record file | --text-replay file | --search <font> [lines.txt [--record tape]] | --search-pick lines.txt query [rank] [--record tape] | --search-replay tape [lines.txt]\n"); goto end; }
    if (source) {
        TRY(ctg_read(g,right,&y));
        if (y>0) {
            ctg_list_item item;
            TRY(ctg_read_model_item(g,model,(size_t)(y-1),&item));
            printf("%lld\t",(long long)y);
            fwrite(item.label.data,1,item.label.size,stdout);
            putchar('\n');
        }
    }
    rc=0;
end:
    free(tape);
    ctg_destroy(g);
    return rc;
}
