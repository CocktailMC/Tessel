#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct ct_frame ct_frame;
typedef struct ct_rect { float x, y, w, h; } ct_rect;
// Alignment values for the final argument of ct_text.
enum ct_align { CT_ALIGN_LEFT = 0, CT_ALIGN_CENTER = 1, CT_ALIGN_RIGHT = 2 };
typedef void (*ct_draw)(ct_frame*, void*);
// All strings are UTF-8. Colors are 0xRRGGBB. Call from the main thread.
int ct_run(const char* title, int width, int height, const char* font, ct_draw draw, void* data);
const char* ct_error(void);
// Frame and its strings are borrowed for the callback only.
int ct_width(ct_frame*);
int ct_height(ct_frame*);
const char* ct_backend(ct_frame*);
void ct_fill(ct_frame*, ct_rect, uint32_t rgb);
// Radius in logical pixels, limited to half the shorter side.
void ct_fill_rounded(ct_frame*, ct_rect, uint32_t rgb, float radius);
void ct_text(ct_frame*, ct_rect, const char*, int pixels, uint32_t rgb, int align);
int ct_button(ct_frame*, uint64_t id, ct_rect, const char*);
void ct_quit(ct_frame*);
#ifdef __cplusplus
}
#endif
