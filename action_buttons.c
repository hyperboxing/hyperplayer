#include "action_buttons.h"
#include "directory_listing_win32.h"
#include "mp4_export.h"
#include "player.h"
#include "ui.h"

static void play_and_show_tunnel(AppState *app)
{
    if (!app) {
        return;
    }

    app->showFileBrowser = false;
    player_play(app);
}


typedef struct RectI {
    int x;
    int y;
    int w;
    int h;
} RectI;

static const RectI BUTTON_PREVPOS = { 1312, 55, 16, 23 };
static const RectI BUTTON_NEXTPOS = { 1335, 55, 16, 23 };

static const RectI BUTTON_PREV = { 1241, 177, 17, 19 };
static const RectI BUTTON_STOP = { 1265, 177, 19, 19 };
static const RectI BUTTON_PLAY = { 1291, 177, 15, 19 };
static const RectI BUTTON_PAUSE = { 1313, 177, 14, 19 };
static const RectI BUTTON_NEXT = { 1334, 177, 17, 19 };
static const RectI BUTTON_EXPORT = { 1750, 68, 153, 24 };

static bool point_in_rect(int px, int py, const RectI *r)
{
    return (px >= r->x && px <= r->x + r->w && py >= r->y && py <= r->y + r->h);
}

void action_buttons_draw_export(const AppState *app, HDC hdc, bool exportActive)
{
    static const wchar_t label[] = L"MP4 Export";
    const COLORREF highlight = RGB(0xBB, 0xBB, 0xBB);
    const COLORREF shadow = RGB(0x59, 0x59, 0x59);
    const RECT rect = {
        BUTTON_EXPORT.x, BUTTON_EXPORT.y,
        BUTTON_EXPORT.x + BUTTON_EXPORT.w, BUTTON_EXPORT.y + BUTTON_EXPORT.h
    };
    const RECT bevel = { rect.left, rect.top, rect.right - 2, rect.bottom - 2 };
    const RECT face = { rect.left + 2, rect.top + 2, bevel.right, bevel.bottom };
    const bool enabled = player_is_loaded(app) && !exportActive;
    const int savedDc = SaveDC(hdc);
    const HBRUSH brush = (HBRUSH)GetStockObject(DC_BRUSH);
    SIZE labelSize = {0};

    SetDCBrushColor(hdc, enabled ? shadow : RGB(0x70, 0x70, 0x70));
    FillRect(hdc, &rect, brush);
    SetDCBrushColor(hdc, enabled ? highlight : RGB(0x98, 0x98, 0x98));
    FillRect(hdc, &bevel, brush);
    SetDCBrushColor(hdc, RGB(0x88, 0x88, 0x88));
    FillRect(hdc, &face, brush);
    SelectObject(hdc, app->fonts.dir);
    GetTextExtentPoint32W(hdc, label, ARRAYSIZE(label) - 1, &labelSize);
    const int x = rect.left + (BUTTON_EXPORT.w - labelSize.cx - 2) / 2;
    const int y = rect.top + (BUTTON_EXPORT.h - labelSize.cy - 2) / 2;
    ui_draw_shadowed_text(hdc, app->fonts.dir, label, x, y, highlight,
                          shadow, 2, 2, &face, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
    RestoreDC(hdc, savedDc);
}

static bool ensure_selected_loaded(AppState *app)
{
    if (player_is_loaded(app)) {
        return true;
    }

    if (app->currentSelectedFile[0] == L'\0' || app->currentSelectedName[0] == L'\0') {
        app_set_status(app, L"Select a MOD first.");
        return false;
    }

    return player_load_module(app, app->currentSelectedFile, app->currentSelectedName);
}

bool action_buttons_mouse_down(AppState *app, int x, int y)
{
    if (!app) {
        return false;
    }

    if (point_in_rect(x, y, &BUTTON_EXPORT)) {
        if (player_is_loaded(app) && !mp4_export_get_progress(app, NULL)) {
            mp4_export_begin(app);
        }
        return true;
    }

    if (point_in_rect(x, y, &BUTTON_PREVPOS)) {
        if (ensure_selected_loaded(app)) {
            player_jump_to_order(app, -1);
        }
        return true;
    }

    if (point_in_rect(x, y, &BUTTON_NEXTPOS)) {
        if (ensure_selected_loaded(app)) {
            player_jump_to_order(app, 1);
        }
        return true;
    }

    if (point_in_rect(x, y, &BUTTON_STOP)) {
        player_stop(app);
        return true;
    }

    if (point_in_rect(x, y, &BUTTON_PLAY)) {
        if (ensure_selected_loaded(app)) {
            play_and_show_tunnel(app);
        }
        return true;
    }

    if (point_in_rect(x, y, &BUTTON_PAUSE)) {
        if (player_is_paused(app) || player_is_stopped(app)) {
            if (ensure_selected_loaded(app)) {
                play_and_show_tunnel(app);
            }
        } else {
            player_pause(app);
        }
        return true;
    }

    if (point_in_rect(x, y, &BUTTON_NEXT)) {
        if (!directory_listing_move_to_neighbor(app, 1)) {
            app_set_status(app, L"No next MOD file in this folder");
        } else {
            play_and_show_tunnel(app);
        }
        return true;
    }

    if (point_in_rect(x, y, &BUTTON_PREV)) {
        if (!directory_listing_move_to_neighbor(app, -1)) {
            app_set_status(app, L"No previous MOD file in this folder");
        } else {
            play_and_show_tunnel(app);
        }
        return true;
    }

    return false;
}
