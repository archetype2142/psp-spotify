#include <pspgu.h>
#include <pspgum.h>
#include <pspdisplay.h>
#include <pspge.h>
#include <psptypes.h>
#include <string.h>
#include <stdio.h>
#include <pspdebug.h>
#include <intrafont.h>

#include "ui.h"

// Double buffering
#define BUF_WIDTH (512)
#define SCR_WIDTH (480)
#define SCR_HEIGHT (272)

static unsigned int __attribute__((aligned(16))) list[262144];
static unsigned int g_text_color = 0xFFFFFFFF; // ARGB for intraFont
static float g_text_size = 1.0f;
static intraFont* g_font = NULL;

static unsigned int ui_make_opaque(unsigned int color) {
    if ((color & 0xFF000000) == 0) color |= 0xFF000000; // ensure alpha
    return color;
}

void ui_set_clip(int x, int y, int w, int h) {
    if (w < 0) w = 0; if (h < 0) h = 0;
    sceGuScissor(x, y, x + w, y + h);
}

void ui_reset_clip(void) {
    sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
}

// Convert from 0x00RRGGBB (common usage in this app) to intraFont ARGB (AABBGGRR)
static unsigned int ui_to_intrafont_color(unsigned int rrggbb) {
    unsigned int r = (rrggbb >> 16) & 0xFF;
    unsigned int g = (rrggbb >> 8) & 0xFF;
    unsigned int b = (rrggbb) & 0xFF;
    unsigned int a = 0xFF;
    return (a << 24) | (b << 16) | (g << 8) | (r);
}

void ui_init(void) {
    sceGuInit();

    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, (void*)0, BUF_WIDTH);
    sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, (void*)(BUF_WIDTH * SCR_HEIGHT * 4), BUF_WIDTH);
    sceGuOffset(2048 - (SCR_WIDTH/2), 2048 - (SCR_HEIGHT/2));
    sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT);
    sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuFinish();
    sceGuSync(0, 0);

    sceDisplaySetMode(0, SCR_WIDTH, SCR_HEIGHT);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);

    // intraFont init and font load
    intraFontInit();
    g_font = intraFontLoad("flash0:/font/ltn0.pgf", INTRAFONT_CACHE_MED);
    if (!g_font) {
        g_font = intraFontLoad("flash0:/font/ltn8.pgf", INTRAFONT_CACHE_MED);
    }
    if (g_font) {
        intraFontSetStyle(g_font, g_text_size, g_text_color, 0x00000000, 0.0f, INTRAFONT_ALIGN_LEFT);
    }
}

float ui_text_width(const char* text) {
    if (g_font) {
        return intraFontMeasureText(g_font, text);
    }
    // rough fallback: 8px per char
    return (float)(text ? (int)strlen(text) * 8 : 0);
}

void ui_draw_text_ellipsized(float x, float y, const char* text, int max_width_px) {
    if (!text) return;
    if ((int)ui_text_width(text) <= max_width_px) { ui_draw_text(x, y, text); return; }
    char buf[192];
    size_t n = strlen(text);
    if (n >= sizeof(buf)) n = sizeof(buf) - 1;
    strncpy(buf, text, n);
    buf[n] = '\0';
    const char* ell = "...";
    int ell_w = (int)ui_text_width(ell);
    while ((int)ui_text_width(buf) > (max_width_px - ell_w) && n > 0) {
        buf[--n] = '\0';
    }
    strncat(buf, ell, sizeof(buf)-strlen(buf)-1);
    ui_draw_text(x, y, buf);
}

void ui_shutdown(void) {
    if (g_font) { intraFontUnload(g_font); g_font = NULL; }
    intraFontShutdown();
    sceGuTerm();
}

void ui_begin(void) {
    sceGuStart(GU_DIRECT, list);
}

void ui_end(void) {
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuSwapBuffers();
}

void ui_clear(unsigned int rgba) {
    sceGuClearColor(ui_make_opaque(rgba));
    sceGuClear(GU_COLOR_BUFFER_BIT);
}

void ui_set_text_color(unsigned int rgba) {
    g_text_color = ui_to_intrafont_color(rgba);
    if (g_font) {
        // Keep size and no shadow
        intraFontSetStyle(g_font, g_text_size, g_text_color, 0x00000000, 0.0f, INTRAFONT_ALIGN_LEFT);
    }
}

void ui_set_text_size(float size) {
    if (size < 0.5f) size = 0.5f; if (size > 2.0f) size = 2.0f;
    g_text_size = size;
    if (g_font) {
        intraFontSetStyle(g_font, g_text_size, g_text_color, 0x00000000, 0.0f, INTRAFONT_ALIGN_LEFT);
    }
}

void ui_draw_text(float x, float y, const char* text) {
    if (g_font) {
        intraFontSetStyle(g_font, g_text_size, g_text_color, 0x00000000, 0.0f, INTRAFONT_ALIGN_LEFT);
        intraFontPrint(g_font, x, y, text);
    } else {
        // Fallback using debug screen if font failed
        int cx = (int)(x / 8.0f);
        int cy = (int)(y / 8.0f);
        pspDebugScreenSetTextColor(g_text_color);
        pspDebugScreenSetXY(cx, cy);
        pspDebugScreenPrintf("%s", text);
    }
}

typedef struct {
    float x, y, z;
} Vertex;

void ui_draw_rect(int x, int y, int w, int h, unsigned int rgba) {
    sceGuDisable(GU_TEXTURE_2D);
    sceGuColor(ui_make_opaque(rgba));
    Vertex* verts = (Vertex*)sceGuGetMemory(2 * sizeof(Vertex));
    verts[0].x = (float)x;         verts[0].y = (float)y;         verts[0].z = 0.0f;
    verts[1].x = (float)(x + w);   verts[1].y = (float)(y + h);   verts[1].z = 0.0f;
    sceGuDrawArray(GU_SPRITES, GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, verts);
}

void ui_draw_progress(int x, int y, int w, int h, int pct, unsigned int fg, unsigned int bg) {
    if (pct < 0) pct = 0; if (pct > 100) pct = 100;
    // background bar
    ui_draw_rect(x, y, w, h, bg);
    // foreground
    int fw = (w * pct) / 100;
    if (fw > 0) ui_draw_rect(x, y, fw, h, fg);
}
