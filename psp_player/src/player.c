#include <pspkernel.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspiofilemgr.h>
#include <pspaudio.h>
#include <pspmp3.h>
#include <psputility.h>
#include <psputility_avmodules.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdarg.h>
#include "ui.h"
#include "ui_play.h"
#include "player.h"

// File-based debug logging
static int debug_log_fd = -1;

static void debug_log(const char* message) {
    // Simple check to see if this function is being called at all
    // We'll use a static variable to count calls
    static int call_count = 0;
    call_count++;
    
    if (debug_log_fd < 0) {
        debug_log_fd = sceIoOpen("ms0:/debug_log.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
        if (debug_log_fd < 0) return;
    }
    
    int len = strlen(message);
    if (len > 0) {
        sceIoWrite(debug_log_fd, message, len);
        // Periodically flush the file to ensure data is written
        static int write_count = 0;
        write_count++;
        if (write_count % 10 == 0) {  // Flush every 10 writes
            // sceIoFlush is not available, so we'll close and reopen the file
            sceIoClose(debug_log_fd);
            debug_log_fd = sceIoOpen("ms0:/debug_log.txt", PSP_O_WRONLY | PSP_O_APPEND, 0777);
        }
    }
}

static void debug_log_with_int(const char* message, int value) {
    char buffer[256];
    snprintf(buffer, sizeof(buffer), message, value);
    debug_log(buffer);
}

static void debug_log_with_string(const char* message, const char* value) {
    char buffer[256];
    snprintf(buffer, sizeof(buffer), message, value);
    debug_log(buffer);
}

static void close_debug_log(void) {
    if (debug_log_fd >= 0) {
        sceIoClose(debug_log_fd);
        debug_log_fd = -1;
    }
}

// Function to fill the MP3 stream buffer
static int fillStreamBuffer(int fd, int handle) {
    unsigned char* dst;
    long int write;
    long int pos;
    // Get Info on the stream (where to fill to, how much to fill, where to fill from)
    int status = sceMp3GetInfoToAddStreamData(handle, &dst, &write, &pos);
    if (status < 0) {
        debug_log_with_int("fillStreamBuffer: sceMp3GetInfoToAddStreamData returned 0x%08X\n", status);
        return 0;
    }

    // Seek file to position requested
    status = sceIoLseek32(fd, pos, SEEK_SET);
    if (status < 0) {
        debug_log_with_int("fillStreamBuffer: sceIoLseek32 returned 0x%08X\n", status);
        return 0;
    }
    
    // Read the amount of data
    int read = sceIoRead(fd, dst, (int)write);
    if (read < 0) {
        debug_log_with_int("fillStreamBuffer: Could not read from file - 0x%08X\n", read);
        return 0;
    }
    
    if (read == 0) {
        // End of file?
        return 0;
    }
    
    // Notify mp3 library about how much we really wrote to the stream buffer
    status = sceMp3NotifyAddStreamData(handle, read);
    if (status < 0) {
        debug_log_with_int("fillStreamBuffer: sceMp3NotifyAddStreamData returned 0x%08X\n", status);
        return 0;
    }
    
    return 1;
}

// MP3 decode/playback using pspmp3
static unsigned char mp3Buf[32*1024] __attribute__((aligned(64)));
static unsigned char pcmBuf[16*(1152/2)] __attribute__((aligned(64)));
static short accum[1152*4*2];
// Navigation request for caller: -1 prev, 0 none, +1 next
static int g_nav_request = 0;

// draw_play_ui is now in ui_play.c

static int try_legacy_load(void) {
    // Unload then load using legacy API
    sceUtilityUnloadModule(PSP_MODULE_AV_MP3);
    sceUtilityUnloadModule(PSP_MODULE_AV_AVCODEC);
    int a = sceUtilityLoadModule(PSP_MODULE_AV_AVCODEC);
    int b = sceUtilityLoadModule(PSP_MODULE_AV_MP3);
    if (a < 0 || b < 0) return (a < 0 ? a : b);
    return 0;
}

static int load_av_modules_with_fallback(void) {
    // First try legacy unload+load which tends to be most reliable on real PSP
    int st = try_legacy_load();
    if (st >= 0) return 0;
    // Then try AvModule API
    int a = sceUtilityLoadAvModule(PSP_AV_MODULE_AVCODEC);
    int b = sceUtilityLoadAvModule(PSP_AV_MODULE_MP3);
    if (a < 0 || b < 0) return (a < 0 ? a : b);
    return 0;
}


// List UI moved to player_screen.c
