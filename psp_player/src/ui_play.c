#include "ui.h"
#include "ui_play.h"
#include <stdio.h>
#include <string.h>
#include <pspiofilemgr.h>
#include <stdint.h>
#include <pspjpeg.h>

// Very small album art cache (one entry)
static char g_artPath[256];
static uint32_t g_thumb[24*24];
static int g_thumb_w = 0, g_thumb_h = 0;
static int g_has_thumb = 0;

static int file_exists(const char* p) {
    SceIoStat st; if (sceIoGetstat(p, &st) >= 0) return 1; return 0;
}

// Try <basename>.bmp then cover.bmp in the same folder
static void make_candidate_paths(const char* songPath, char* outA, char* outB) {
    strncpy(outA, songPath, 255); outA[255]='\0';
    // replace extension with .bmp
    char* slash = strrchr(outA, '/');
    char* dot = strrchr(outA, '.');
    if (!dot || (slash && dot < slash)) dot = outA + strlen(outA);
    strcpy(dot, ".bmp");
    // cover.bmp in same folder
    if (!slash) { strncpy(outB, "cover.bmp", 255); outB[255]='\0'; }
    else {
        size_t len = (size_t)(slash - outA) + 1; if (len > 255) len = 255;
        memcpy(outB, outA, len); outB[len] = '\0';
        strncat(outB, "cover.bmp", 255 - len);
    }
}

static int load_bmp_thumb_24(const char* path, uint32_t* dst, int* outw, int* outh) {
    int fd = sceIoOpen(path, PSP_O_RDONLY, 0777); if (fd < 0) return 0;
    uint8_t hdr[54]; int rd = sceIoRead(fd, hdr, 54); if (rd < 54) { sceIoClose(fd); return 0; }
    if (hdr[0] != 'B' || hdr[1] != 'M') { sceIoClose(fd); return 0; }
    uint32_t dataOffset = *(uint32_t*)&hdr[10];
    uint32_t dibSize = *(uint32_t*)&hdr[14]; if (dibSize < 40) { sceIoClose(fd); return 0; }
    int32_t bw = *(int32_t*)&hdr[18];
    int32_t bh = *(int32_t*)&hdr[22];
    uint16_t bpp = *(uint16_t*)&hdr[28];
    uint32_t comp = *(uint32_t*)&hdr[30];
    if (bpp != 24 || comp != 0 || bw <= 0 || bh == 0) { sceIoClose(fd); return 0; }
    int flip = (bh > 0); int h = bh > 0 ? bh : -bh; int w = bw;
    // Downsample to 24x24 thumb
    int tw = 24, th = 24;
    int rowStride = ((w*3 + 3) & ~3);
    // Seek to pixel data
    sceIoLseek32(fd, (int)dataOffset, SEEK_SET);
    // Read scanlines one by one, sample into thumb
    // We avoid allocating full image: sample by rows stepping
    for (int ty=0; ty<th; ++ty) {
        int sy = (ty * h) / th; if (flip) sy = h-1 - sy;
        // Seek to start of source row
        sceIoLseek32(fd, (int)(dataOffset + sy * rowStride), SEEK_SET);
        // Read one row into a small buffer chunk-wise
        // We'll sample tw points across the row
        for (int tx=0; tx<tw; ++tx) {
            int sx = (tx * w) / tw;
            int off = sx * 3;
            uint8_t px[3];
            sceIoLseek32(fd, (int)(dataOffset + sy * rowStride + off), SEEK_SET);
            if (sceIoRead(fd, px, 3) != 3) { px[0]=px[1]=px[2]=0; }
            // BMP stores BGR
            uint32_t r = px[2], g = px[1], b = px[0];
            dst[ty*tw + tx] = (0xFFu<<24) | (r<<16) | (g<<8) | b;
        }
    }
    sceIoClose(fd);
    *outw = tw; *outh = th; return 1;
}

static void decode_and_cache_art(const char* songPath) {
    if (!songPath || !songPath[0] || (g_has_thumb && strcmp(songPath, g_artPath) == 0)) return;
    strncpy(g_artPath, songPath, sizeof(g_artPath)-1); g_artPath[sizeof(g_artPath)-1]=0;
    g_has_thumb = 0;

    int fd = sceIoOpen(songPath, PSP_O_RDONLY, 0777);
    if (fd < 0) return;

    uint8_t hdr[10]; int rd = sceIoRead(fd, hdr, 10);
    if (rd == 10 && hdr[0]=='I' && hdr[1]=='D' && hdr[2]=='3') {
        uint8_t ver = hdr[3];
        uint32_t tagSize = ((hdr[6] & 0x7F) << 21) | ((hdr[7] & 0x7F) << 14) | ((hdr[8] & 0x7F) << 7) | (hdr[9] & 0x7F);
        uint32_t pos = 10;
        while (pos + 10 <= 10 + tagSize) {
            uint8_t fh[10]; sceIoLseek32(fd, pos, SEEK_SET); if (sceIoRead(fd, fh, 10) != 10) break;
            if (fh[0]==0) break;
            uint32_t fsize = (ver==4) ? (((fh[4]&0x7F)<<21)|((fh[5]&0x7F)<<14)|((fh[6]&0x7F)<<7)|(fh[7]&0x7F)) : ((fh[4]<<24)|(fh[5]<<16)|(fh[6]<<8)|fh[7]);
            if (fsize < 4) { pos += 10; continue; }
            if (fh[0]=='A' && fh[1]=='P' && fh[2]=='I' && fh[3]=='C') {
                uint8_t enc; sceIoLseek32(fd, pos+10, SEEK_SET); sceIoRead(fd, &enc, 1);
                char mime[32]; int mi=0; while(mi<31){ sceIoRead(fd,&mime[mi],1); if(mime[mi]==0)break; mi++; } mime[mi]=0;
                sceIoLseek32(fd, 1, SEEK_CUR); // pic type
                if (enc==0||enc==3) { uint8_t b; do{sceIoRead(fd,&b,1);}while(b!=0); } else { uint8_t b1,b2; do{sceIoRead(fd,&b1,1);sceIoRead(fd,&b2,1);}while(b1!=0||b2!=0); }
                int dataStart = (int)sceIoLseek32(fd, 0, SEEK_CUR);
                int imgSize = (int)(pos + 10 + fsize) - dataStart;
                if (imgSize > 0 && strstr(mime, "jpeg")) {
                    static uint8_t jpgBuf[512*1024]; if (imgSize > (int)sizeof(jpgBuf)) imgSize = (int)sizeof(jpgBuf);
                    if (sceIoRead(fd, jpgBuf, imgSize) == imgSize && sceJpegInitMJpeg() >= 0) {
                        int colourInfo=0; int need = sceJpegGetOutputInfo(jpgBuf, imgSize, &colourInfo, 0);
                        if (need > 0 && need < 512*1024) {
                            static uint8_t ycbcr[512*1024];
                            int wh = sceJpegDecodeMJpegYCbCr(jpgBuf, imgSize, ycbcr, need, 0);
                            if (wh > 0) {
                                int w = (wh>>16)&0xFFFF, h = wh&0xFFFF;
                                if (w>0 && h>0) {
                                    uint8_t* Y = ycbcr;
                                    for (int ty=0; ty<24; ++ty) for (int tx=0; tx<24; ++tx) {
                                        int sx = (tx*w)/24, sy = (ty*h)/24;
                                        uint8_t yv = Y[sy*w + sx];
                                        g_thumb[ty*24+tx] = (0xFFu<<24)|(yv<<16)|(yv<<8)|yv;
                                    }
                                    g_has_thumb=1;
                                }
                            }
                        }
                        sceJpegFinishMJpeg();
                    }
                }
                break;
            }
            pos += 10 + fsize;
        }
    }
    sceIoClose(fd);
}

static void draw_cached_art(int x, int y, int size) {
    if (!g_has_thumb) {
        ui_draw_rect(x, y, size, size, 0x00212A2C);
        ui_set_text_color(COL_TEXT_BRIGHT);
        ui_draw_text(x + size/2 - 8, y + size/2, "♪");
        return;
    }
    int cell = size/24; if (cell < 1) cell = 1;
    for (int ty=0; ty<24; ++ty) for (int tx=0; tx<24; ++tx) {
        ui_draw_rect(x + tx*cell, y + ty*cell, cell, cell, g_thumb[ty*24+tx]);
    }
}

void draw_play_ui(const char* name, int samplingRate, int kbps, int channels, int seconds, int totalSeconds, int paused, int force_redraw) {
    // Simplified, robust drawing: Clear and redraw everything every time.
    // This is slightly less efficient but eliminates all visual artifacts.
    
    // Load/decode art if the track has changed or a redraw is forced.
    if (force_redraw) {
        decode_and_cache_art(name);
    }
    
    ui_begin();
    ui_clear(COL_BG);
    
    // Draw background
    ui_draw_rect(0, 0, 480, 272, 0x00121212); // Dark background
    
    // Draw header
    ui_draw_rect(0, 0, 480, 40, 0x001A1A1A); // Header bar
    ui_set_text_color(COL_SPOTIFY_GREEN);
    ui_set_text_size(0.9f);
    ui_draw_text(20, 25, "Now Playing");
    
    // Draw album art card
    ui_draw_rect(16, 56, 120, 120, 0x001A1A1A); // Album art background
    draw_cached_art(20, 60, 100);
    
    // Draw track info card
    ui_draw_rect(150, 56, 314, 120, 0x001A1A1A); // Track info background
    
    // Draw main title
    ui_set_text_color(COL_TEXT_BRIGHT);
    ui_set_text_size(0.8f);
    ui_draw_text_ellipsized(160, 70, name ? name : "", 290);
    
    // Draw specs
    char specs[64];
    snprintf(specs, sizeof(specs), "%d Hz  %s  %dkbps", samplingRate, channels==2?"Stereo":"Mono", kbps/1000);
    ui_draw_text_ellipsized(160, 90, specs, 290);
    
    // Draw progress bar with better styling
    int barX = 16, barY = 185, barW = 448, barH = 6;
    ui_draw_rect(barX, barY, barW, barH, 0x00333A3D); // Background bar
    float pct = (totalSeconds > 0) ? (seconds / (float)totalSeconds) : 0.0f;
    if (pct < 0) pct = 0; if (pct > 1) pct = 1;
    if (pct > 0) {
        int fillW = (barW * pct) / 100;
        ui_draw_rect(barX, barY, fillW, barH, COL_SPOTIFY_GREEN); // Progress fill
    }
    
    // Draw time
    char time_str[32];
    snprintf(time_str, sizeof(time_str), "%d:%02d / %d:%02d", seconds/60, seconds%60, totalSeconds/60, totalSeconds%60);
    ui_set_text_color(COL_TEXT);
    ui_set_text_size(0.6f);
    ui_draw_text(16, 200, time_str);
    
    // Draw controls with better styling
    ui_set_text_color(COL_TEXT_BRIGHT);
    ui_set_text_size(0.7f);
    ui_draw_text(380, 200, paused ? "[X] Play" : "[X] Pause");
    ui_draw_text(16, 230, "[O] Back");
    
    // Add a footer bar
    ui_draw_rect(0, 262, 480, 10, 0x001A1A1A); // Footer bar
    
    // Draw footer hints
    ui_set_text_color(COL_TEXT);
    ui_draw_text(16, 252, "X: Play/Pause  O: Back");
    
    ui_end();
}