#include <tessel/tessel.h>
#include <stdio.h>

static void draw(ct_frame *frame, void *data) {
    unsigned *count = data;
    float width = (float)ct_width(frame) - 64;
    ct_text(frame, (ct_rect){32, 26, width, 30}, "COCKTAIL   /   TESSEL   /   C23",
            16, 0x11665f, CT_ALIGN_LEFT);
    ct_text(frame, (ct_rect){32, 69, width, 54}, "点击计数器", 32, 0x142e31, CT_ALIGN_LEFT);
    if (ct_button(frame, 1, (ct_rect){32, 218, width, 50}, "点击  +1")) {
        ++*count;
    }
    char value[32];
    snprintf(value, sizeof value, "%u", *count);
    ct_text(frame, (ct_rect){32, 130, width, 80}, value, 52, 0x142e31, CT_ALIGN_LEFT);
    ct_text(frame, (ct_rect){32, 288, width, 30}, ct_backend(frame), 14, 0x486964, CT_ALIGN_LEFT);
}

int main(int argc, char **argv) {
    if (argc != 2) {
        fputs("counter_c23 <font.ttf>\n", stderr);
        return 2;
    }
    unsigned count = 0;
    if (ct_run("Cocktail Tessel", 480, 340, argv[1], draw, &count)) {
        fprintf(stderr, "%s\n", ct_error());
        return 1;
    }
    return 0;
}
