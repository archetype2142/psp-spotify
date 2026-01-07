#define COL_BG            0x00000000
#define COL_TEXT          0x00B3B3B3
#define COL_TEXT_BRIGHT   0x00FFFFFF
#define COL_SPOTIFY_GREEN 0x001DB954
#ifndef UI_H
#define UI_H

#include <psptypes.h>

#ifdef __cplusplus
extern "C" {
#endif

void ui_init(void);
void ui_shutdown(void);
void ui_begin(void);
void ui_end(void);
void ui_clear(unsigned int rgba);
void ui_set_text_color(unsigned int rgba);
void ui_set_text_size(float size);
void ui_draw_text(float x, float y, const char* text);
void ui_draw_text_ellipsized(float x, float y, const char* text, int max_width_px);
float ui_text_width(const char* text);
void ui_set_clip(int x, int y, int w, int h);
void ui_reset_clip(void);
void ui_draw_rect(int x, int y, int w, int h, unsigned int rgba);
void ui_draw_progress(int x, int y, int w, int h, int pct, unsigned int fg, unsigned int bg);

#ifdef __cplusplus
}
#endif

#endif
