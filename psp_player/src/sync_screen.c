#include <pspkernel.h>
#include <pspctrl.h>
#include <pspnet.h>
#include <pspnet_inet.h>
#include <pspnet_apctl.h>
#include <pspdisplay.h>
#include <pspwlan.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "ui.h"
#include "network.h"
#include "screens.h"

// Forward declarations
static void show_network_status(void);
static void show_network_error(int nret);
static void show_connection_info(void);
static void show_track_list(char** items, int count);
static void show_file_exists(const char* filename);
static void show_download_progress(const char* filename, int current, int total);
static void show_download_complete(void);
static void wait_for_x(const char* tag); // Declare wait_for_x function

// External variable declaration
extern int g_debug_waits;

static void wait_for_x(const char* tag) {
    if (!g_debug_waits) { sceDisplayWaitVblankStart(); sceKernelDelayThread(60*1000); return; }
    // For sync screen, we'll just wait a bit since we don't have debug output
    sceDisplayWaitVblankStart();
    sceKernelDelayThread(1000*1000); // 1 second
}

void show_sync_playlist(void) {
    // Show network status
    show_network_status();
    
    int nret = init_network();
    if (nret != 0) {
        show_network_error(nret);
        return;
    }
    
    sceDisplayWaitVblankStart();
    sceKernelDelayThread(150*1000);
    
    // Show connection info
    show_connection_info();
    
    // Fetch track list
    static char listbuf[16384];
    char listurl[256];
    build_url("list.txt", listurl, sizeof(listurl));
    if (http_get_text(listurl, listbuf, sizeof(listbuf)) != 0) {
        ui_begin(); ui_clear(COL_BG); ui_set_text_color(COL_TEXT_BRIGHT);
        ui_draw_text(16, 24, "Failed to fetch list.");
        ui_end();
        sceKernelDelayThread(2000000); // 2 second delay
        return;
    }
    
    // Parse track list
    static char* items[256];
    int count = split_lines(listbuf, items, 256);
    if (count > 256) count = 256;
    
    if (count == 0) {
        ui_begin(); ui_clear(COL_BG); ui_set_text_color(COL_TEXT_BRIGHT);
        ui_draw_text(16, 24, "No tracks found.");
        ui_end();
        sceKernelDelayThread(2000000); // 2 second delay
        return;
    }
    
    // Show track list
    show_track_list(items, count);
}

static void show_network_status(void) {
    // Show debug information while connecting to the network
    ui_begin();
    ui_clear(COL_BG);
    
    // Draw title with background
    ui_draw_rect(0, 0, 480, 40, 0x00121212); // Dark header bar
    ui_set_text_color(COL_SPOTIFY_GREEN);
    ui_set_text_size(0.9f); // Smaller title font
    ui_draw_text(20, 25, "PSP Music Downloader");
    
    // Draw network status with better styling
    ui_set_text_size(0.7f); // Smaller text
    ui_set_text_color(COL_TEXT_BRIGHT);
    int y = 55;
    ui_draw_text(20, y, "Network Status:");
    y += 20;
    
    ui_set_text_color(COL_TEXT);
    ui_draw_text(30, y, sceWlanGetSwitchState() ? "WLAN switch: ON" : "WLAN switch: OFF");
    y += 18;
    ui_draw_text(30, y, sceWlanDevIsPowerOn() ? "WLAN power: ON" : "WLAN power: OFF");
    y += 25;
    ui_set_text_color(COL_TEXT_BRIGHT);
    ui_draw_text(20, y, "Initializing network...");
    ui_end();
}

static void show_network_error(int nret) {
    ui_begin(); 
    ui_clear(COL_BG);
    
    // Draw title with background
    ui_draw_rect(0, 0, 480, 40, 0x00121212); // Dark header bar
    ui_set_text_color(COL_SPOTIFY_GREEN);
    ui_set_text_size(0.9f); // Smaller title font
    ui_draw_text(20, 25, "Network Error");
    
    // Draw error message
    ui_set_text_size(0.7f); // Smaller text
    ui_set_text_color(COL_TEXT_BRIGHT);
    char buf[64]; 
    snprintf(buf, sizeof(buf), "Network init failed: 0x%08X", nret);
    ui_draw_text(20, 65, buf);
    ui_set_text_color(COL_TEXT); 
    ui_draw_text(20, 85, "Press HOME to exit."); 
    ui_end();
    sceKernelSleepThread();
}

static void show_connection_info(void) {
    // Get and display connection info
    union SceNetApctlInfo info;
    
    // Display connection info in a nice UI
    ui_begin();
    ui_clear(COL_BG);
    
    // Draw title with background
    ui_draw_rect(0, 0, 480, 40, 0x00121212); // Dark header bar
    ui_set_text_color(COL_SPOTIFY_GREEN);
    ui_set_text_size(0.9f); // Smaller title font
    ui_draw_text(20, 25, "Network Connected");
    
    // Draw connection info with better styling
    ui_set_text_size(0.7f); // Smaller text
    ui_set_text_color(COL_TEXT_BRIGHT);
    int info_y = 55;
    ui_draw_text(20, info_y, "Connection Info:");
    info_y += 20;
    
    ui_set_text_color(COL_TEXT);
    if (sceNetApctlGetInfo(8, &info) == 0) {  // 8 = IP address
        char ip_text[64];
        snprintf(ip_text, sizeof(ip_text), "IP: %s", info.ip);
        ui_draw_text(30, info_y, ip_text);
        info_y += 18;
    }
    
    if (sceNetApctlGetInfo(0, &info) == 0) {  // 0 = SSID
        char ssid_text[64];
        snprintf(ssid_text, sizeof(ssid_text), "SSID: %s", info.ssid);
        ui_draw_text(30, info_y, ssid_text);
        info_y += 25;
    }
    
    ui_set_text_color(COL_TEXT_BRIGHT);
    ui_draw_text(20, info_y, "Fetching track list...");
    ui_end();
}

static void show_track_list(char** items, int count) {
    int selected = 0;
    int scroll_offset = 0;
    const int max_visible = 6; // Number of items that can fit on screen (reduced from 10 to 6)
    SceCtrlData pad;
    
    // Multi-select functionality
    int* selected_items = (int*)malloc(count * sizeof(int));
    if (selected_items == NULL) {
        // If we can't allocate memory, fall back to single selection
        while (1) {
            ui_begin();
            ui_clear(COL_BG);
            
            // Draw title with background
            ui_draw_rect(0, 0, 480, 40, 0x00121212); // Dark header bar
            ui_set_text_color(COL_SPOTIFY_GREEN);
            ui_set_text_size(0.9f); // Smaller title font
            ui_draw_text(20, 25, "Select Tracks");
            
            // Draw instructions with better styling - moved to avoid overlap
            ui_set_text_size(0.6f); // Smaller instructions
            ui_set_text_color(COL_TEXT);
            ui_draw_text(20, 250, "UP/DOWN: Navigate  X: Select  SQUARE: Download All  O: Back");
            
            // Draw track list with card-like styling
            int start_y = 60;
            const int item_height = 30; // Reduced height for better fit
            const int card_width = 440;
            
            for (int i = 0; i < max_visible && (scroll_offset + i) < count; i++) {
                int index = scroll_offset + i;
                int y = start_y + i * item_height;
                
                // Draw track card
                if (index == selected) {
                    // Highlight selected card
                    ui_draw_rect(20, y, card_width, item_height-1, 0x00282828); // Selected card background
                    ui_draw_rect(20, y, card_width, 2, COL_SPOTIFY_GREEN); // Green top border
                } else {
                    // Unselected card
                    ui_draw_rect(20, y, card_width, item_height-1, 0x001A1A1A); // Unselected card background
                }
                
                // Draw track name
                ui_set_text_color(index == selected ? COL_SPOTIFY_GREEN : COL_TEXT_BRIGHT);
                ui_set_text_size(0.7f); // Larger font for track name
                ui_draw_text_ellipsized(35, y + 15, items[index], 410);
                
                // Icon-like indicator for selected item
                if (index == selected) {
                    ui_draw_text(430, y + 15, ">>");
                }
            }
            
            // Draw scroll indicator if needed - moved to avoid overlap
            if (count > max_visible) {
                char scroll_info[64];
                snprintf(scroll_info, sizeof(scroll_info), "%d-%d of %d", 
                         scroll_offset + 1, 
                         (scroll_offset + max_visible) > count ? count : (scroll_offset + max_visible), 
                         count);
                ui_set_text_color(COL_TEXT);
                ui_set_text_size(0.6f); // Smaller scroll info
                ui_draw_text(20, 230, scroll_info);
            }
            
            ui_end();
            
            // Handle input
            sceCtrlReadBufferPositive(&pad, 1);
            
            if (pad.Buttons & PSP_CTRL_UP) {
                if (selected > 0) {
                    selected--;
                    // Adjust scroll if necessary
                    if (selected < scroll_offset) {
                        scroll_offset = selected;
                    }
                }
            } else if (pad.Buttons & PSP_CTRL_DOWN) {
                if (selected < count - 1) {
                    selected++;
                    // Adjust scroll if necessary
                    if (selected >= scroll_offset + max_visible) {
                        scroll_offset = selected - max_visible + 1;
                    }
                }
            } else if (pad.Buttons & PSP_CTRL_CROSS) {
                // Download selected track
                char download_url[256];
                char encoded_name[256];
                char dest_path[256];
                
                url_encode(items[selected], encoded_name, sizeof(encoded_name));
                snprintf(dest_path, sizeof(dest_path), "ms0:/MUSIC/%s", items[selected]);
                
                // Check if file already exists
                if (file_exists(dest_path)) {
                    show_file_exists(items[selected]);
                    
                    // Wait for user input
                    while (1) {
                        sceCtrlReadBufferPositive(&pad, 1);
                        if (pad.Buttons & PSP_CTRL_CROSS) {
                            // Overwrite file
                            build_url(encoded_name, download_url, sizeof(download_url));
                            http_download_to(download_url, dest_path);
                            break;
                        } else if (pad.Buttons & PSP_CTRL_CIRCLE) {
                            // Cancel
                            break;
                        }
                        sceKernelDelayThread(100000); // 100ms delay
                    }
                } else {
                    // Download file
                    build_url(encoded_name, download_url, sizeof(download_url));
                    http_download_to(download_url, dest_path);
                }
            } else if (pad.Buttons & PSP_CTRL_SQUARE) {
                // Download all tracks
                for (int i = 0; i < count; i++) {
                    char download_url[256];
                    char encoded_name[256];
                    char dest_path[256];
                    
                    url_encode(items[i], encoded_name, sizeof(encoded_name));
                    snprintf(dest_path, sizeof(dest_path), "ms0:/MUSIC/%s", items[i]);
                    
                    // Show downloading progress
                    show_download_progress(items[i], i + 1, count);
                    
                    // Download file
                    build_url(encoded_name, download_url, sizeof(download_url));
                    http_download_to(download_url, dest_path);
                }
                
                // Show completion message
                show_download_complete();
                
                // Wait for user input
                while (1) {
                    sceCtrlReadBufferPositive(&pad, 1);
                    if (pad.Buttons != 0) {
                        break;
                    }
                    sceKernelDelayThread(100000); // 100ms delay
                }
            } else if (pad.Buttons & PSP_CTRL_CIRCLE) {
                // Go back to main menu
                break;
            }
            
            sceKernelDelayThread(100000); // 100ms delay
        }
        return;
    }
    
    // Initialize selected items array
    memset(selected_items, 0, count * sizeof(int));
    
    while (1) {
        ui_begin();
        ui_clear(COL_BG);
        
        // Draw title with background
        ui_draw_rect(0, 0, 480, 40, 0x00121212); // Dark header bar
        ui_set_text_color(COL_SPOTIFY_GREEN);
        ui_set_text_size(0.9f); // Smaller title font
        ui_draw_text(20, 25, "Select Tracks");
        
        // Draw instructions with better styling - moved to avoid overlap
        ui_set_text_size(0.6f); // Smaller instructions
        ui_set_text_color(COL_TEXT);
        ui_draw_text(20, 250, "UP/DOWN: Navigate  X: Toggle Select  START: Download Selected  SQUARE: Download All  O: Back");
        
        // Draw track list with card-like styling
        int start_y = 60;
        const int item_height = 30; // Reduced height for better fit
        const int card_width = 440;
        
        // Count selected items
        int selected_count = 0;
        for (int i = 0; i < count; i++) {
            if (selected_items[i]) selected_count++;
        }
        
        // Show selected count - moved to avoid overlap
        if (selected_count > 0) {
            char count_text[32];
            snprintf(count_text, sizeof(count_text), "Selected: %d", selected_count);
            ui_set_text_color(COL_SPOTIFY_GREEN);
            ui_draw_text(300, 250, count_text);
        }
        
        for (int i = 0; i < max_visible && (scroll_offset + i) < count; i++) {
            int index = scroll_offset + i;
            int y = start_y + i * item_height;
            
            // Draw track card
            if (index == selected) {
                // Highlight selected card
                ui_draw_rect(20, y, card_width, item_height-1, 0x00282828); // Selected card background
                ui_draw_rect(20, y, card_width, 2, COL_SPOTIFY_GREEN); // Green top border
            } else {
                // Unselected card
                ui_draw_rect(20, y, card_width, item_height-1, 0x001A1A1A); // Unselected card background
            }
            
            // Draw selection indicator
            if (selected_items[index]) {
                ui_set_text_color(COL_SPOTIFY_GREEN);
                ui_draw_text(25, y + 15, "*");
            }
            
            // Draw track name
            ui_set_text_color(index == selected ? COL_SPOTIFY_GREEN : COL_TEXT_BRIGHT);
            ui_set_text_size(0.7f); // Larger font for track name
            ui_draw_text_ellipsized(35, y + 15, items[index], 410);
            
            // Icon-like indicator for selected item
            if (index == selected) {
                ui_draw_text(430, y + 15, ">>");
            }
        }
        
        // Draw scroll indicator if needed - moved to avoid overlap
        if (count > max_visible) {
            char scroll_info[64];
            snprintf(scroll_info, sizeof(scroll_info), "%d-%d of %d", 
                     scroll_offset + 1, 
                     (scroll_offset + max_visible) > count ? count : (scroll_offset + max_visible), 
                     count);
            ui_set_text_color(COL_TEXT);
            ui_set_text_size(0.6f); // Smaller scroll info
            ui_draw_text(20, 230, scroll_info);
        }
        
        ui_end();
        
        // Handle input
        sceCtrlReadBufferPositive(&pad, 1);
        
        if (pad.Buttons & PSP_CTRL_UP) {
            if (selected > 0) {
                selected--;
                // Adjust scroll if necessary
                if (selected < scroll_offset) {
                    scroll_offset = selected;
                }
            }
        } else if (pad.Buttons & PSP_CTRL_DOWN) {
            if (selected < count - 1) {
                selected++;
                // Adjust scroll if necessary
                if (selected >= scroll_offset + max_visible) {
                    scroll_offset = selected - max_visible + 1;
                }
            }
        } else if (pad.Buttons & PSP_CTRL_CROSS) {
            // Toggle selection for current item
            selected_items[selected] = !selected_items[selected];
        } else if (pad.Buttons & PSP_CTRL_START) {
            // Download selected tracks
            int download_count = 0;
            for (int i = 0; i < count; i++) {
                if (selected_items[i]) download_count++;
            }
            
            if (download_count > 0) {
                int current_download = 0;
                for (int i = 0; i < count; i++) {
                    if (selected_items[i]) {
                        current_download++;
                        char download_url[256];
                        char encoded_name[256];
                        char dest_path[256];
                        
                        url_encode(items[i], encoded_name, sizeof(encoded_name));
                        snprintf(dest_path, sizeof(dest_path), "ms0:/MUSIC/%s", items[i]);
                        
                        // Show downloading progress
                        show_download_progress(items[i], current_download, download_count);
                        
                        // Download file
                        build_url(encoded_name, download_url, sizeof(download_url));
                        http_download_to(download_url, dest_path);
                    }
                }
                
                // Show completion message
                show_download_complete();
                
                // Wait for user input
                while (1) {
                    sceCtrlReadBufferPositive(&pad, 1);
                    if (pad.Buttons != 0) {
                        break;
                    }
                    sceKernelDelayThread(100000); // 100ms delay
                }
            } else {
                // No tracks selected
                ui_begin();
                ui_clear(COL_BG);
                
                // Draw title with background
                ui_draw_rect(0, 0, 480, 40, 0x00121212); // Dark header bar
                ui_set_text_color(COL_SPOTIFY_GREEN);
                ui_set_text_size(0.9f); // Smaller title font
                ui_draw_text(20, 25, "No Tracks Selected");
                
                // Draw message
                ui_set_text_color(COL_TEXT_BRIGHT);
                ui_set_text_size(0.7f); // Smaller text
                ui_draw_text(20, 60, "No tracks selected for download.");
                ui_draw_text(20, 80, "Press any button to continue");
                
                ui_end();
                
                // Wait for user input
                while (1) {
                    sceCtrlReadBufferPositive(&pad, 1);
                    if (pad.Buttons != 0) {
                        break;
                    }
                    sceKernelDelayThread(100000); // 100ms delay
                }
            }
        } else if (pad.Buttons & PSP_CTRL_SQUARE) {
            // Download all tracks
            for (int i = 0; i < count; i++) {
                char download_url[256];
                char encoded_name[256];
                char dest_path[256];
                
                url_encode(items[i], encoded_name, sizeof(encoded_name));
                snprintf(dest_path, sizeof(dest_path), "ms0:/MUSIC/%s", items[i]);
                
                // Show downloading progress
                show_download_progress(items[i], i + 1, count);
                
                // Download file
                build_url(encoded_name, download_url, sizeof(download_url));
                http_download_to(download_url, dest_path);
            }
            
            // Show completion message
            show_download_complete();
            
            // Wait for user input
            while (1) {
                sceCtrlReadBufferPositive(&pad, 1);
                if (pad.Buttons != 0) {
                    break;
                }
                sceKernelDelayThread(100000); // 100ms delay
            }
        } else if (pad.Buttons & PSP_CTRL_CIRCLE) {
            // Go back to main menu
            free(selected_items);
            break;
        }
        
        sceKernelDelayThread(100000); // 100ms delay
    }
    
    free(selected_items);
}

static void show_file_exists(const char* filename) {
    // Show file exists message
    ui_begin();
    ui_clear(COL_BG);
    
    // Draw title with background
    ui_draw_rect(0, 0, 480, 40, 0x00121212); // Dark header bar
    ui_set_text_color(COL_SPOTIFY_GREEN);
    ui_set_text_size(0.9f); // Smaller title font
    ui_draw_text(20, 25, "File Exists");
    
    // Draw message with better styling
    ui_set_text_size(0.7f); // Smaller text
    ui_set_text_color(COL_TEXT_BRIGHT);
    ui_draw_text(20, 60, "File already exists:");
    ui_set_text_color(COL_TEXT);
    ui_draw_text_ellipsized(30, 80, filename, 420);
    ui_set_text_color(COL_TEXT_BRIGHT);
    ui_draw_text(20, 110, "Press X to overwrite, O to cancel");
    ui_end();
}

static void show_download_progress(const char* filename, int current, int total) {
    // Show downloading progress
    ui_begin();
    ui_clear(COL_BG);
    
    // Draw title with background
    ui_draw_rect(0, 0, 480, 40, 0x00121212); // Dark header bar
    ui_set_text_color(COL_SPOTIFY_GREEN);
    ui_set_text_size(0.9f); // Smaller title font
    ui_draw_text(20, 25, "Downloading Tracks");
    
    // Draw progress with better styling
    ui_set_text_size(0.7f); // Smaller text
    ui_set_text_color(COL_TEXT_BRIGHT);
    ui_draw_text(20, 60, "Downloading all tracks...");
    char progress_text[64];
    snprintf(progress_text, sizeof(progress_text), "Track %d of %d", current, total);
    ui_draw_text(20, 80, progress_text);
    ui_set_text_color(COL_TEXT);
    ui_draw_text_ellipsized(30, 100, filename, 420);
    ui_end();
}

static void show_download_complete(void) {
    // Show completion message
    ui_begin();
    ui_clear(COL_BG);
    
    // Draw title with background
    ui_draw_rect(0, 0, 480, 40, 0x00121212); // Dark header bar
    ui_set_text_color(COL_SPOTIFY_GREEN);
    ui_set_text_size(0.9f); // Smaller title font
    ui_draw_text(20, 25, "Download Complete");
    
    // Draw message with better styling
    ui_set_text_size(0.7f); // Smaller text
    ui_set_text_color(COL_TEXT_BRIGHT);
    ui_draw_text(20, 60, "All tracks downloaded!");
    ui_draw_text(20, 80, "Press any button to continue");
    ui_end();
}
