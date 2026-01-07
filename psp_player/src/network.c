#include <pspkernel.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspnet.h>
#include <pspnet_inet.h>
#include <pspnet_apctl.h>
#include <psputility_netparam.h>
#include <psputility.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include "ui.h"
#include "network.h"

#define BUF_SIZE 8192
static int g_inited = 0;

// URL building function
static const char* BASE_HOST = "10.233.12.187";
static const int BASE_PORT = 3005;

extern int g_debug_waits; // declared in main.c
static void wait_for_x(const char* tag) {
    if (!g_debug_waits) { sceDisplayWaitVblankStart(); sceKernelDelayThread(60*1000); return; }
    pspDebugScreenPrintf("[WAIT] %s - Press X to continue\n", tag);
    SceCtrlData pad;
    int pressed = 0;
    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);
        if (!pressed && (pad.Buttons & PSP_CTRL_CROSS)) {
            pressed = 1;
        }
        if (pressed && !(pad.Buttons & PSP_CTRL_CROSS)) {
            break;
        }
        sceDisplayWaitVblankStart();
    }
}

/* Initialize PSP networking */
int init_network() {
    if (g_inited) return 0;
    int ret;
    
    pspDebugScreenPrintf("Loading net modules...\n");
    ret = sceUtilityLoadNetModule(PSP_NET_MODULE_COMMON);
    if (ret < 0) { pspDebugScreenPrintf("sceUtilityLoadNetModule(COMMON) failed 0x%08X\n", ret); return ret; }
    ret = sceUtilityLoadNetModule(PSP_NET_MODULE_INET);
    if (ret < 0) { pspDebugScreenPrintf("sceUtilityLoadNetModule(INET) failed 0x%08X\n", ret); return ret; }

    pspDebugScreenPrintf("Initializing network stacks...\n");
    ret = sceNetInit(128 * 1024, 42, 4096, 42, 4096);
    if (ret < 0) { pspDebugScreenPrintf("sceNetInit failed 0x%08X\n", ret); return ret; }
    ret = sceNetInetInit();
    if (ret < 0) { pspDebugScreenPrintf("sceNetInetInit failed 0x%08X\n", ret); return ret; }
    ret = sceNetApctlInit(0x8000, 48);
    if (ret < 0) { pspDebugScreenPrintf("sceNetApctlInit failed 0x%08X\n", ret); return ret; }
    
    // Connect to first profile
    pspDebugScreenPrintf("Connecting with profile 1...\n");
    ret = sceNetApctlConnect(1);
    if (ret < 0) { pspDebugScreenPrintf("sceNetApctlConnect failed 0x%08X\n", ret); return ret; }
    
    // Wait for connection
    int status = -1;
    int last = -1;
    int attempts = 0;
    const char* state_name = "";
    while (1) {
        ret = sceNetApctlGetState(&status);
        if (ret < 0) { pspDebugScreenPrintf("sceNetApctlGetState failed 0x%08X\n", ret); return ret; }
        if (status != last) {
            switch (status) {
                case 0: state_name = "DISCONNECTED"; break;
                case 1: state_name = "GATHERING"; break;
                case 2: state_name = "SCANNING"; break;
                case 3: state_name = "JOINING"; break;
                case 4: state_name = "GOT_IP"; break;
                default: state_name = "UNKNOWN"; break;
            }
            pspDebugScreenPrintf("APCTL state: %d (%s)\n", status, state_name);
            last = status;
        }
        if (status == 4) break;
        if (++attempts > 200) { pspDebugScreenPrintf("Timeout waiting for IP\n"); return -1; }
        sceKernelDelayThread(50 * 1000);
    }
    
    g_inited = 1;
    pspDebugScreenPrintf("Network ready.\n");
    return 0;
}

/* Download a file from HTTP into buffer */
int download_file(const char* url, char* buffer, int max_len) {
    if (!g_inited) init_network();
    
    char host[64], path[128];
    int port = 3005;
    
    if (sscanf(url, "http://%63[^:/]:%d/%127[^\n]", host, &port, path) == 3) {
        pspDebugScreenPrintf("Parsed URL host=%s port=%d path=%s\n", host, port, path);
    }
    else if (sscanf(url, "http://%63[^/]/%127[^\n]", host, path) == 2) {
        port = 80;
        pspDebugScreenPrintf("Parsed URL host=%s port=%d path=%s\n", host, port, path);
    }
    else {
        pspDebugScreenPrintf("Failed to parse URL: %s\n", url);
        return -1;
    }
    
    int sock = sceNetInetSocket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) { pspDebugScreenPrintf("sceNetInetSocket failed: %d\n", sock); return -1; }
    wait_for_x("socket created");
    
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = inet_addr(host);
    
    pspDebugScreenPrintf("Connecting to %s:%d ...\n", host, port);
    int cRet = sceNetInetConnect(sock, (struct sockaddr*)&addr, sizeof(addr));
    if (cRet < 0) {
        pspDebugScreenPrintf("sceNetInetConnect failed: %d\n", cRet);
        sceNetInetClose(sock);
        return -1;
    }
    pspDebugScreenPrintf("Connected\n");
    wait_for_x("connected");
    
    char request[256];
    snprintf(request, sizeof(request),
             "GET /%s HTTP/1.0\r\nHost: %s\r\n\r\n", path, host);
    
    int sRet = sceNetInetSend(sock, request, strlen(request), 0);
    if (sRet < 0) {
        pspDebugScreenPrintf("sceNetInetSend failed: %d\n", sRet);
        sceNetInetClose(sock);
        return -1;
    } else {
        pspDebugScreenPrintf("Sent %d bytes request\n", sRet);
    }
    sceDisplayWaitVblankStart(); sceKernelDelayThread(150*1000);
    
    // Read headers into a small temporary buffer
    char hdrbuf[2048];
    int hdrlen = 0;
    while (hdrlen < (int)sizeof(hdrbuf) - 1) {
        int n = sceNetInetRecv(sock, hdrbuf + hdrlen, 1, 0);
        if (n <= 0) break;
        hdrlen += n;
        if (hdrlen >= 4 && memcmp(hdrbuf + hdrlen - 4, "\r\n\r\n", 4) == 0) break;
    }
    hdrbuf[hdrlen] = 0;
    pspDebugScreenPrintf("[GET] header bytes: %d\n", hdrlen);
    // Parse status code
    int status = -1;
    if (hdrlen >= 12 && !memcmp(hdrbuf, "HTTP/1.", 7)) {
        const char* sp = strchr(hdrbuf, ' ');
        if (sp && (sp+3) <= hdrbuf + hdrlen) {
            status = (sp[1]-'0')*100 + (sp[2]-'0')*10 + (sp[3]-'0');
        }
    }
    pspDebugScreenPrintf("[GET] status: %d\n", status);
    if (status != 200) {
        pspDebugScreenPrintf("[GET] non-200, aborting\n");
        sceNetInetClose(sock);
        return -1;
    }
    wait_for_x("got headers");

    // Copy any body bytes already received into output buffer
    int out = 0;
    char* body = NULL;
    for (int i = 3; i < hdrlen; ++i) {
        if (hdrbuf[i-3]=='\r' && hdrbuf[i-2]=='\n' && hdrbuf[i-1]=='\r' && hdrbuf[i]=='\n') {
            body = hdrbuf + i + 1;
            break;
        }
    }
    if (body) {
        int rem = hdrlen - (int)(body - hdrbuf);
        if (rem > 0) {
            int tocpy = (rem < (max_len - 1)) ? rem : (max_len - 1);
            memcpy(buffer, body, tocpy);
            out += tocpy;
        }
    }

    // Read remainder of body until close or buffer full
    while (out < max_len - 1) {
        int n = sceNetInetRecv(sock, buffer + out, (max_len - 1) - out, 0);
        if (n <= 0) break;
        out += n;
    }
    buffer[out] = 0;
    pspDebugScreenPrintf("[GET] body bytes: %d\n", out);
    // print preview of body
    int prev = (out > 80) ? 80 : out;
    if (prev > 0) {
        char preview[81];
        memcpy(preview, buffer, prev);
        preview[prev] = '\0';
        pspDebugScreenPrintf("[GET] body preview: %s\n", preview);
    }
    wait_for_x("got body");

    sceNetInetClose(sock);
    return out > 0 ? 0 : -1;
}

/* HTTP GET text helper */
int http_get_text(const char* url, char* buffer, int max_len) {
    return download_file(url, buffer, max_len);
}

/* Check if a file exists on storage */
int file_exists(const char* path) {
    SceIoStat st;
    int r = sceIoGetstat(path, &st);
    return (r >= 0);
}

/* Minimal URL encoder */
void url_encode(const char* in, char* out, int outsz) {
    static const char hex[] = "0123456789ABCDEF";
    int oi = 0;
    for (int i = 0; in[i] && oi < outsz - 1; ++i) {
        unsigned char c = (unsigned char)in[i];
        // Treat '/' as safe to preserve relative paths from server list
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c=='-' || c=='_' || c=='.' || c=='~' || c=='/') {
            out[oi++] = c;
        } else {
            if (oi + 3 >= outsz) break;
            out[oi++] = '%';
            out[oi++] = hex[(c >> 4) & 0xF];
            out[oi++] = hex[c & 0xF];
        }
    }
    out[oi] = '\0';
}

/* Streaming HTTP download to file with progress */
int http_download_to(const char* url, const char* dest_path) {
    if (!g_inited) init_network();

    char host[64], path[256];
    int port = 80;

    if (sscanf(url, "http://%63[^:/]:%d/%255[^\n]", host, &port, path) == 3) {
        pspDebugScreenPrintf("[DL] host=%s port=%d path=/%s\n", host, port, path);
    } else if (sscanf(url, "http://%63[^/]/%255[^\n]", host, path) == 2) {
        port = 80;
        pspDebugScreenPrintf("[DL] host=%s port=%d path=/%s\n", host, port, path);
    } else {
        pspDebugScreenPrintf("[DL] URL parse failed: %s\n", url);
        return -1;
    }

    int sock = sceNetInetSocket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) { pspDebugScreenPrintf("[DL] socket failed: %d\n", sock); return -1; }
    wait_for_x("dl socket created");

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = inet_addr(host);

    int cRet = sceNetInetConnect(sock, (struct sockaddr*)&addr, sizeof(addr));
    if (cRet < 0) { pspDebugScreenPrintf("[DL] connect failed: %d\n", cRet); sceNetInetClose(sock); return -1; }
    wait_for_x("dl connected");

    char req[384];
    snprintf(req, sizeof(req), "GET /%s HTTP/1.0\r\nHost: %s\r\nConnection: close\r\n\r\n", path, host);
    int sRet = sceNetInetSend(sock, req, strlen(req), 0);
    if (sRet < 0) { pspDebugScreenPrintf("[DL] send failed: %d\n", sRet); sceNetInetClose(sock); return -1; }
    wait_for_x("dl request sent");

    // Read headers until CRLFCRLF
    char hdrbuf[2048];
    int hdrlen = 0;
    while (hdrlen < (int)sizeof(hdrbuf) - 1) {
        int n = sceNetInetRecv(sock, hdrbuf + hdrlen, 1, 0);
        if (n <= 0) break;
        hdrlen += n;
        if (hdrlen >= 4 && memcmp(hdrbuf + hdrlen - 4, "\r\n\r\n", 4) == 0) break;
    }
    hdrbuf[hdrlen] = 0;
    pspDebugScreenPrintf("[DL] header bytes: %d\n", hdrlen);
    // Parse status code
    int status = -1;
    if (hdrlen >= 12 && !memcmp(hdrbuf, "HTTP/1.", 7)) {
        const char* sp = strchr(hdrbuf, ' ');
        if (sp && (sp+3) <= hdrbuf + hdrlen) {
            status = (sp[1]-'0')*100 + (sp[2]-'0')*10 + (sp[3]-'0');
        }
    }
    pspDebugScreenPrintf("[DL] status: %d\n", status);
    if (status != 200) {
        pspDebugScreenPrintf("[DL] non-200, aborting\n");
        sceNetInetClose(sock);
        return -1;
    }
    wait_for_x("dl headers");

    // crude case-insensitive Content-Length search
    int content_length = -1;
    char *p = strstr(hdrbuf, "Content-Length:");
    if (!p) p = strstr(hdrbuf, "Content-length:");
    if (!p) p = strstr(hdrbuf, "content-length:");
    if (p) {
        p += 15;
        while (*p == ' ' || *p == '\t') p++;
        content_length = atoi(p);
    }
    pspDebugScreenPrintf("[DL] content-length: %d\n", content_length);

    // Open destination
    SceUID fd = sceIoOpen(dest_path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd < 0) { pspDebugScreenPrintf("[DL] open failed: 0x%08X\n", fd); sceNetInetClose(sock); return -1; }
    wait_for_x("dl file opened");

    // Write any body already in header buffer
    char* body = NULL;
    for (int i = 3; i < hdrlen; ++i) {
        if (hdrbuf[i-3]=='\r' && hdrbuf[i-2]=='\n' && hdrbuf[i-1]=='\r' && hdrbuf[i]=='\n') {
            body = hdrbuf + i + 1;
            break;
        }
    }
    int downloaded = 0;
    if (body) {
        int rem = hdrlen - (int)(body - hdrbuf);
        if (rem > 0) {
            sceIoWrite(fd, body, rem);
            downloaded += rem;
        }
    }

    // Prepare progress UI (GU)
    const int barWidthPx = 360;
    const int barX = 16;
    const int barY = 72;
    const int barH = 10;
    const int maxTextW = 448;
    // Stream remainder
    char buf[BUF_SIZE];
    int lastPct = -1;
    while (1) {
        int n = sceNetInetRecv(sock, buf, sizeof(buf), 0);
        if (n <= 0) break;
        int wr = sceIoWrite(fd, buf, n);
        if (wr < 0) { pspDebugScreenPrintf("[DL] write failed: 0x%08X\n", wr); sceIoClose(fd); sceNetInetClose(sock); return -1; }
        downloaded += n;
        if (content_length > 0) {
            int pct = (downloaded * 100) / content_length;
            if (pct != lastPct) {
                ui_begin();
                ui_clear(COL_BG);
                // Draw header
                ui_draw_rect(0, 0, 480, 40, 0x00121212); // Dark header bar
                ui_set_text_color(COL_SPOTIFY_GREEN);
                ui_set_text_size(0.9f); // Smaller title font
                ui_draw_text(20, 25, "Downloading...");
                // Draw file name
                ui_set_text_color(COL_TEXT);
                ui_set_text_size(0.7f); // Smaller text
                ui_draw_text_ellipsized(20, 55, dest_path, 440);
                // Draw progress bar with better styling
                int barX = 20, barY = 80, barW = 440, barH = 8;
                ui_draw_rect(barX, barY, barW, barH, 0x00333A3D); // Background bar
                if (pct > 0) {
                    int fillW = (barW * pct) / 100;
                    ui_draw_rect(barX, barY, fillW, barH, COL_SPOTIFY_GREEN); // Progress fill
                }
                // Draw progress info
                char info[96];
                snprintf(info, sizeof(info), "%d / %d bytes  %3d%%", downloaded, content_length, pct);
                ui_set_text_color(COL_TEXT_BRIGHT);
                ui_set_text_size(0.7f); // Smaller text
                ui_draw_text(20, 100, info);
                ui_end();
                lastPct = pct;
            }
        } else {
            // Unknown length: show bytes every ~16KB
            if ((downloaded & 0x3FFF) == 0) {
                ui_begin();
                ui_clear(COL_BG);
                // Draw header
                ui_draw_rect(0, 0, 480, 40, 0x00121212); // Dark header bar
                ui_set_text_color(COL_SPOTIFY_GREEN);
                ui_set_text_size(0.9f); // Smaller title font
                ui_draw_text(20, 25, "Downloading...");
                // Draw file name
                ui_set_text_color(COL_TEXT);
                ui_set_text_size(0.7f); // Smaller text
                ui_draw_text_ellipsized(20, 55, dest_path, 440);
                // Draw progress info
                char info[64]; snprintf(info, sizeof(info), "%d bytes downloaded", downloaded);
                ui_set_text_color(COL_TEXT_BRIGHT);
                ui_set_text_size(0.7f); // Smaller text
                ui_draw_text(20, 80, info);
                ui_end();
            }
        }
    }

    sceIoClose(fd);
    sceNetInetClose(sock);
    ui_begin();
    ui_clear(COL_BG);
    
    // Draw header
    ui_draw_rect(0, 0, 480, 40, 0x00121212); // Dark header bar
    ui_set_text_color(COL_SPOTIFY_GREEN);
    ui_set_text_size(0.9f); // Smaller title font
    ui_draw_text(20, 25, "Download Complete");
    
    // Draw completion message
    ui_set_text_color(COL_TEXT_BRIGHT);
    ui_set_text_size(0.7f); // Smaller text
    char donebuf[96]; snprintf(donebuf, sizeof(donebuf), "Done: %d bytes", downloaded);
    ui_draw_text(20, 60, donebuf);
    
    ui_end();
    wait_for_x("dl finished");
    return (downloaded > 0) ? 0 : -1;
}

int split_lines(char* text, char* items[], int max_items) {
    int count = 0;
    char* s = text;
    while (*s && count < max_items) {
        while (*s == '\r' || *s == '\n') s++;
        if (!*s) break;
        items[count++] = s;
        while (*s && *s != '\r' && *s != '\n') s++;
        if (*s) { *s = 0; s++; }
    }
    return count;
}

void build_url(const char* path, char* out, int outsz) {
    snprintf(out, outsz, "http://%s:%d/%s", BASE_HOST, BASE_PORT, path);
}