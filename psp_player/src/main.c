// Optional: boost clocks if pspower is present (weak symbol avoids link dep)
extern int scePowerSetClockFrequency(int cpu, int bus, int pll) __attribute__((weak));
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspnet.h>
#include <pspnet_inet.h>
#include <pspnet_apctl.h>
#include <psputility_netparam.h>
#include <psputility.h>
#include <psppower.h>
#include <pspwlan.h>
#include <pspmp3.h>
#include <pspaudio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui.h"
#include "player.h"
#include "network.h"
#include "screens.h"
#include "ui_play.h"

PSP_MODULE_INFO("PSP Music Player", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(-1024);

#define printf pspDebugScreenPrintf


int g_debug_waits = 0; // 0 = normal, 1 = step-through waits

static void wait_for_x(const char* tag);

static void wait_for_x(const char* tag) {
    if (!g_debug_waits) { sceDisplayWaitVblankStart(); sceKernelDelayThread(80*1000); return; }
    printf("[WAIT] %s - Press X to continue\n", tag);
    SceCtrlData pad;
    // Debounce: wait until all buttons released
    for (int i=0;i<8;i++) { sceCtrlReadBufferPositive(&pad, 1); sceDisplayWaitVblankStart(); }
    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);
        if (pad.Buttons & PSP_CTRL_CROSS) {
            // wait for release
            do { sceCtrlReadBufferPositive(&pad, 1); sceDisplayWaitVblankStart(); } while (pad.Buttons & PSP_CTRL_CROSS);
            break;
        }
        sceDisplayWaitVblankStart();
    }
}

/* Exit callback */
int exitCallback(int arg1, int arg2, void *common) {
    sceMp3TermResource();
    sceKernelExitGame();
    return 0;
}

/* Callback thread */
int callbackThread(SceSize args, void *argp) {
    int cbid;
    cbid = sceKernelCreateCallback("Exit Callback", exitCallback, NULL);
    sceKernelRegisterExitCallback(cbid);
    sceKernelSleepThreadCB();
    return 0;
}

/* Sets up the callback thread */
void setupCallbacks(void) {
    int thid = sceKernelCreateThread("update_thread", callbackThread, 0x11, 0xFA0, 0, 0);
    if (thid >= 0) sceKernelStartThread(thid, 0, 0);
}

// --- Structs, Buffers, and Functions ---
typedef struct {
    char fname[160];
    char title[128];
    char artist[128];
    unsigned int size_bytes;
} TrackInfo;

static unsigned char mp3Buf[16*1024]  __attribute__((aligned(64)));
static unsigned char pcmBuf[16*(1152/2)]  __attribute__((aligned(64)));

static int fillStreamBuffer(int fd, int handle) {
    unsigned char* dst;
    long int write;
    long int pos;
    int status = sceMp3GetInfoToAddStreamData(handle, &dst, &write, &pos);
    if (status < 0) return 0;
    status = sceIoLseek32(fd, pos, SEEK_SET);
    if (status < 0) return 0;
    int read = sceIoRead(fd, dst, write);
    if (read <= 0) return 0;
    status = sceMp3NotifyAddStreamData(handle, read);
    if (status < 0) return 0;
    return (read > 0);
}

static int read_id3v1(const char* path, char* title, int tcap, char* artist, int acap) {
    int fd = sceIoOpen(path, PSP_O_RDONLY, 0777);
    if (fd < 0) return 0;
    SceOff sz = sceIoLseek32(fd, 0, SEEK_END);
    if (sz < 128) { sceIoClose(fd); return 0; }
    sceIoLseek32(fd, sz - 128, SEEK_SET);
    unsigned char buf[128]; int rd = sceIoRead(fd, buf, 128); sceIoClose(fd);
    if (rd != 128 || buf[0]!='T'||buf[1]!='A'||buf[2]!='G') return 0;
    int i; int n;
    n = 30; for (i=0;i<n&&i<tcap-1;i++){ title[i]=buf[3+i]; } title[i]='\0';
    while (i>0 && (title[i-1]==' '||title[i-1]=='\0')) { title[--i]='\0'; }
    n = 30; for (i=0;i<n&&i<acap-1;i++){ artist[i]=buf[33+i]; } artist[i]='\0';
    while (i>0 && (artist[i-1]==' '||artist[i-1]=='\0')) { artist[--i]='\0'; }
    return 1;
}

static void split_filename_meta(const char* fname, char* title, int tcap, char* artist, int acap) {
    char tmp[192]; strncpy(tmp, fname, sizeof(tmp)-1); tmp[sizeof(tmp)-1]='\0';
    size_t L = strlen(tmp); if (L>4 && !strcasecmp(tmp+L-4, ".mp3")) tmp[L-4]='\0';
    char* sep = strstr(tmp, " - ");
    if (sep) {
        *sep='\0'; strncpy(artist, tmp, acap-1); artist[acap-1]='\0';
        strncpy(title, sep+3, tcap-1); title[tcap-1]='\0';
    } else {
        artist[0]='\0'; strncpy(title, tmp, tcap-1); title[tcap-1]='\0';
    }
}

static int list_downloaded(TrackInfo* out, int max_items) {
    int count = 0;
    SceUID d = sceIoDopen("ms0:/MUSIC");
    if (d < 0) return 0;
    SceIoDirent de; memset(&de, 0, sizeof(de));
    while (count < max_items && sceIoDread(d, &de) > 0) {
        if (strncmp(de.d_name, "._", 2) == 0) continue;
        if (de.d_stat.st_mode & FIO_S_IFREG) {
            const char* n = de.d_name;
            size_t len = strlen(n);
            if (len > 4 && (strncasecmp(n+len-4, ".mp3", 4) == 0)) {
                TrackInfo* ti = &out[count];
                strncpy(ti->fname, n, sizeof(ti->fname)-1); ti->fname[sizeof(ti->fname)-1]='\0';
                char path[256]; snprintf(path, sizeof(path), "ms0:/MUSIC/%s", n);
                ti->title[0]=ti->artist[0]='\0';
                if (!read_id3v1(path, ti->title, sizeof(ti->title), ti->artist, sizeof(ti->artist))) {
                    split_filename_meta(n, ti->title, sizeof(ti->title), ti->artist, sizeof(ti->artist));
                }
                ti->size_bytes = (unsigned int)de.d_stat.st_size;
                count++;
            }
        }
        memset(&de, 0, sizeof(de));
    }
    sceIoDclose(d);
    return count;
}

static void play_track(const char* path) {
    int fd = sceIoOpen(path, PSP_O_RDONLY, 0777);
    if (fd < 0) return;
    SceOff size = sceIoLseek32(fd, 0, SEEK_END);
    sceIoLseek32(fd, 0, SEEK_SET);
    SceMp3InitArg mp3Init;
    mp3Init.mp3StreamStart = 0;
    mp3Init.mp3StreamEnd = (int)size;
    mp3Init.mp3Buf = mp3Buf;
    mp3Init.mp3BufSize = sizeof(mp3Buf);
    mp3Init.pcmBuf = pcmBuf;
    mp3Init.pcmBufSize = sizeof(pcmBuf);
    int handle = sceMp3ReserveMp3Handle(&mp3Init);
    if (handle < 0) { sceIoClose(fd); return; }
    if (!fillStreamBuffer(fd, handle)) { sceMp3ReleaseMp3Handle(handle); sceIoClose(fd); return; }
    if (sceMp3Init(handle) < 0) { sceMp3ReleaseMp3Handle(handle); sceIoClose(fd); return; }
    int samplingRate = sceMp3GetSamplingRate(handle);
    int numChannels = sceMp3GetMp3ChannelNum(handle);
    int kbps = sceMp3GetBitRate(handle);
    int totalSeconds = 0;
    unsigned int bits = (unsigned int)size * 8U;
    if (kbps > 0) { totalSeconds = (int)(bits / (unsigned int)(kbps * 1000)); }
    else { kbps = 128; totalSeconds = (int)(bits / (unsigned int)(kbps * 1000)); }
    int channel = -1;
    int lastDecoded = 0;
    int volume = PSP_AUDIO_VOLUME_MAX;
    int numPlayed = 0;
    int paused = 0;
    SceCtrlData pad;
    unsigned int prev_buttons = 0;
    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);
        unsigned int pressed = pad.Buttons & ~prev_buttons;
        if (pressed & PSP_CTRL_CIRCLE) { paused ^= 1; }
        if (pressed & PSP_CTRL_SQUARE) { break; }
        if (!paused) {
            if (sceMp3CheckStreamDataNeeded(handle) > 0) { fillStreamBuffer(fd, handle); }
            short* buf;
            int bytesDecoded;
            int retries = 0;
            for (; retries < 3; retries++) {
                bytesDecoded = sceMp3Decode(handle, &buf);
                if (bytesDecoded > 0) break;
                if (sceMp3CheckStreamDataNeeded(handle) <= 0) break;
                if (!fillStreamBuffer(fd, handle)) break;
            }
            if (bytesDecoded <= 0) { break; }
            else {
                if (channel < 0 || lastDecoded != bytesDecoded) {
                    if (channel >= 0) sceAudioSRCChRelease();
                    channel = sceAudioSRCChReserve(bytesDecoded / (2 * numChannels), samplingRate, numChannels);
                }
                if (channel >= 0) { numPlayed += sceAudioSRCOutputBlocking(volume, buf); }
                lastDecoded = bytesDecoded;
            }
        }
        // --- UI Update ---
        // Only update the UI every 16 frames to reduce overhead
        static int frame_count = 0;
        if (frame_count++ % 16 == 0) {
            int seconds = (samplingRate > 0) ? (numPlayed / samplingRate) : 0;
            draw_play_ui(path, samplingRate, kbps, numChannels, seconds, totalSeconds, paused, 0);
        }

        prev_buttons = pad.Buttons;
        sceDisplayWaitVblankStart();
    }
    if (channel >= 0) sceAudioSRCChRelease();
    sceMp3ReleaseMp3Handle(handle);
    sceIoClose(fd);
}

int main(void) {
    // Initialize PSP
    pspDebugScreenInit();
    pspDebugScreenPrintf("PSP Player\n");
    
    // Setup callbacks
    setupCallbacks();
    
    // Initialize GPU UI
    ui_init();
    // Load AV modules for MP3 playback
    sceUtilityLoadModule(PSP_MODULE_AV_AVCODEC);
    sceUtilityLoadModule(PSP_MODULE_AV_MP3);

    // Init mp3 resources
    sceMp3InitResource();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    
    // Boost clocks for smooth MP3 decoding (if available)
    if (scePowerSetClockFrequency) {
        scePowerSetClockFrequency(333, 333, 166);
    }

    // --- New Main Loop ---
    static TrackInfo tracks[256];
    int count = list_downloaded(tracks, 256);
    int cur = 0;
    int start = 0;
    unsigned int prev = 0;

    while(1) {
        SceCtrlData pad;
        sceCtrlReadBufferPositive(&pad, 1);
        unsigned int pressed = pad.Buttons & ~prev;

        if (pressed & PSP_CTRL_DOWN) { if (cur < count - 1) cur++; }
        if (pressed & PSP_CTRL_UP) { if (cur > 0) cur--; }
        if (pressed & PSP_CTRL_RTRIGGER) { cur = (cur + 10 < count) ? cur + 10 : count - 1; }
        if (pressed & PSP_CTRL_LTRIGGER) { cur = (cur > 10) ? cur - 10 : 0; }
        if (pressed & PSP_CTRL_SQUARE) { break; }
        if (pressed & PSP_CTRL_CROSS) {
            char full_path[512];
            snprintf(full_path, sizeof(full_path), "ms0:/MUSIC/%s", tracks[cur].fname);
            play_track(full_path);
        }

        ui_begin(); 
        ui_clear(COL_BG);
        
        // Draw title with background
        ui_draw_rect(0, 0, 480, 40, 0x00121212); // Dark header bar
        ui_set_text_color(0xFF00FF00); // COL_SPOTIFY_GREEN
        ui_set_text_size(0.9f);
        char header[96]; 
        snprintf(header, sizeof(header), "PSP Music Player - %d tracks", count);
        ui_draw_text(20, 25, header);
        
        // Draw instructions
        ui_set_text_size(0.6f);
        ui_set_text_color(0xFFFFFFFF);
        ui_draw_text(20, 50, "L/R: Page  X: Play  SQUARE: Exit");
        
        // Draw column headers
        ui_set_text_color(0xFFCCCCCC);
        ui_set_text_size(0.6f);
        ui_draw_text(20, 65, "#"); 
        ui_draw_text(50, 65, "Title");
        
        if (count > 0) {
            const int row_h = 45;
            int visible = 6;
            if (cur < start) start = cur; 
            if (cur >= start+visible) start = cur - (visible-1);
            int y = 80;
            
            for (int row=0; row<visible && (start+row)<count; row++) {
                int idx = start + row; 
                int sel = (idx==cur);
                
                if (sel) {
                    ui_draw_rect(10, y-5, 460, row_h, 0x3000FF00);
                    ui_draw_rect(10, y-5, 4, row_h, 0xFF00FF00);
                }
                
                ui_set_text_color(sel ? 0xFF00FF00 : 0xFFCCCCCC);
                ui_set_text_size(0.6f);
                char rownum[8]; 
                snprintf(rownum, sizeof(rownum), "%d", idx+1);
                ui_draw_text(20, y+15, rownum);
                
                TrackInfo* t = &tracks[idx];
                
                ui_set_text_color(sel ? 0xFFFFFFFF : 0xFFCCCCCC);
                ui_set_text_size(0.7f);
                char* title = t->title[0] ? t->title : t->fname;
                ui_draw_text_ellipsized(50, y+15, title, 380);
                
                ui_set_text_color(sel ? 0xFFCCCCCC : 0xFFAAAAAA);
                ui_set_text_size(0.6f);
                ui_draw_text_ellipsized(50, y+30, t->artist[0] ? t->artist : "Unknown Artist", 380);
                
                y += row_h;
            }
        }
        ui_end();
        sceDisplayWaitVblankStart();
        prev = pad.Buttons;
    }

    sceKernelExitGame();
    return 0;
}