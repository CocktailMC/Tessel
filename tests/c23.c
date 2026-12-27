#include <tessel/tessel.h>
#include <SDL3/SDL.h>
#include <stdio.h>

typedef struct {
    unsigned frames, clicks;
} state;

static void draw(ct_frame *frame, void *data) {
    state *s = data;
    if (!s || ct_width(frame) <= 0 || ct_height(frame) <= 0) {
        ct_quit(frame);
        return;
    }
    ct_fill_rounded(frame, (ct_rect){0, 0, 240, 120}, 0xeeeeee, 12);
    ct_text(frame, (ct_rect){0, 0, 240, 40}, "C23 中文", 16, 0x123456, CT_ALIGN_CENTER);
    if (ct_button(frame, 1, (ct_rect){10, 50, 120, 48}, "测试")) {
        ++s->clicks;
    }
    if (s->frames++ == 0) {
        puts(ct_backend(frame));
        const Uint32 events[] = {SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_BUTTON_UP, SDL_EVENT_QUIT};
        for (int i = 0; i < 3; ++i) {
            SDL_Event e = {};
            e.type = events[i];
            if (e.type != SDL_EVENT_QUIT) {
                e.button.button = SDL_BUTTON_LEFT;
                e.button.x = 20;
                e.button.y = 70;
            }
            if (!SDL_PushEvent(&e)) {
                ct_quit(frame);
                return;
            }
        }
    }
}

int main(int argc, char **argv) {
    state s = {};
    // Always check the ABI and error path without opening a window.
    if (ct_run("invalid", 0, 120, "", draw, &s) == 0 || !*ct_error() || s.frames) return 1;
    if (argc == 1) return 0;
    if (ct_run("C23", 240, 120, argv[1], draw, &s)) {
        fprintf(stderr, "%s\n", ct_error());
        return 1;
    }
    return s.clicks == 1 ? 0 : 1;
}
