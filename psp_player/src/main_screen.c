#include <pspkernel.h>
#include <pspctrl.h>
#include "ui.h"
#include "screens.h"

void show_main_menu(int *selected_mode) {
    // Main menu loop
    while (1) {
        ui_begin();
        ui_clear(COL_BG);
        
        // Draw title with background
        ui_draw_rect(0, 0, 480, 40, 0x00121212); // Dark header bar
        ui_set_text_color(COL_SPOTIFY_GREEN);
        ui_set_text_size(0.9f); // Smaller title font
        ui_draw_text(20, 25, "PSP Music Player");
        
        // Draw menu options with card-like styling
        ui_set_text_size(0.7f); // Smaller menu font
        int x = 20, y = 60;
        
        // Add description
        ui_set_text_color(COL_TEXT);
        ui_set_text_size(0.6f); // Smaller description font
        ui_draw_text(x, y, "Choose your playback mode:");
        y += 25;
        
        // Menu cards with better padding and highlighting
        const int card_width = 440;
        const int card_height = 90;
        
        if (*selected_mode == 0) {
            // Highlight selected card
            ui_draw_rect(x, y, card_width, card_height, 0x00282828); // Selected card background
            ui_draw_rect(x, y, card_width, 2, COL_SPOTIFY_GREEN); // Green top border for selected
            
            ui_set_text_color(COL_SPOTIFY_GREEN);
            ui_set_text_size(0.8f); // Larger font for main option
            ui_draw_text(x + 15, y + 25, "Offline Player");
            
            ui_set_text_color(COL_TEXT);
            ui_set_text_size(0.6f); // Smaller font for description
            ui_draw_text(x + 15, y + 45, "Play music stored on your PSP");
            
            // Icon-like indicator
            ui_draw_text(x + card_width - 30, y + 25, ">>");
            
            y += card_height + 15;
            
            // Unselected card
            ui_draw_rect(x, y, card_width, card_height, 0x001A1A1A); // Unselected card background
            ui_set_text_color(COL_TEXT_BRIGHT);
            ui_set_text_size(0.8f);
            ui_draw_text(x + 15, y + 25, "Sync Playlist");
            
            ui_set_text_color(COL_TEXT);
            ui_set_text_size(0.6f);
            ui_draw_text(x + 15, y + 45, "Download and sync music from server");
        } else {
            // Unselected card
            ui_draw_rect(x, y, card_width, card_height, 0x001A1A1A); // Unselected card background
            ui_set_text_color(COL_TEXT_BRIGHT);
            ui_set_text_size(0.8f);
            ui_draw_text(x + 15, y + 25, "Offline Player");
            
            ui_set_text_color(COL_TEXT);
            ui_set_text_size(0.6f);
            ui_draw_text(x + 15, y + 45, "Play music stored on your PSP");
            
            y += card_height + 15;
            
            // Highlight selected card
            ui_draw_rect(x, y, card_width, card_height, 0x00282828); // Selected card background
            ui_draw_rect(x, y, card_width, 2, COL_SPOTIFY_GREEN); // Green top border for selected
            
            ui_set_text_color(COL_SPOTIFY_GREEN);
            ui_set_text_size(0.8f);
            ui_draw_text(x + 15, y + 25, "Sync Playlist");
            
            ui_set_text_color(COL_TEXT);
            ui_set_text_size(0.6f);
            ui_draw_text(x + 15, y + 45, "Download and sync music from server");
            
            // Icon-like indicator
            ui_draw_text(x + card_width - 30, y + 25, ">>");
        }
        
        // Instructions
        y += card_height + 15;
        ui_set_text_size(0.6f); // Smaller instructions font
        ui_set_text_color(COL_TEXT);
        ui_draw_text(x, y, "Use UP/DOWN to select, X to confirm");
        
        ui_end();
        
        // Handle input
        SceCtrlData pad;
        sceCtrlReadBufferPositive(&pad, 1);
        
        if (pad.Buttons & PSP_CTRL_UP) {
            *selected_mode = 0;
        } else if (pad.Buttons & PSP_CTRL_DOWN) {
            *selected_mode = 1;
        } else if (pad.Buttons & PSP_CTRL_CROSS) {
            break; // Exit menu loop
        }
        
        sceKernelDelayThread(100000); // 100ms delay
    }
}
