#include "sample_list.h"
#include "player.h"
#include "sample_list_usage_trigger.h"
#include "ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

enum { SAMPLE_ROW_COUNT = 31, CACHE_X = 746, CACHE_WIDTH = 615 };
#define ALL_SAMPLE_ROWS UINT32_C(0x7FFFFFFF)

static const int NAME_X = 809;
static const int NUMBER_X = 758;
static const int VOLUME_X = 1144;
static const int SIZE_X = 1269;
static const int START_Y = 242;
static const int ROW_STEP = 27;
static const int ROW_HEIGHT = 27;

static const COLORREF COLOR_WHITE = RGB(0xFF, 0xFF, 0xFF);
static const COLORREF COLOR_SOFT_WHITE = RGB(0xD5, 0xD5, 0xD5);
static const COLORREF COLOR_SHADOW = RGB(0x59, 0x59, 0x59);

typedef struct SampleListCache {
    uint32_t *pixels;
    uint32_t validRows;
    int opacity[SAMPLE_ROW_COUNT];
    const PlayerState *player;
    const unsigned char *background;
    HFONT font;
} SampleListCache;

static _Thread_local SampleListCache g_cache;

static void draw_sample_row(AppState *app, HDC hdc, int index)
{
    wchar_t indexText[8];
    wchar_t nameText[64];
    wchar_t volText[16];
    wchar_t sizeText[32];
    int volume = 0;
    int size = 0;
    const int rowY = START_Y + (index - 1) * ROW_STEP;
    const RECT nameRect = { NAME_X, rowY, 1138, rowY + ROW_HEIGHT };
    const RECT volRect = { VOLUME_X, rowY, VOLUME_X + 56, rowY + ROW_HEIGHT };
    const RECT sizeRect = { SIZE_X, rowY, SIZE_X + 80, rowY + ROW_HEIGHT };

    player_get_sample_info(app, index, nameText, sizeof(nameText) / sizeof(nameText[0]), &volume, &size);

    swprintf(indexText, sizeof(indexText) / sizeof(indexText[0]), L"%02X", index);
    swprintf(volText, sizeof(volText) / sizeof(volText[0]), L"%02d", volume);
    swprintf(sizeText, sizeof(sizeText) / sizeof(sizeText[0]), L"%d", size);

    ui_draw_shadowed_text(hdc, app->fonts.sampleList, indexText, NUMBER_X, rowY, COLOR_SOFT_WHITE, COLOR_SHADOW, 1, 1, NULL, 0);
    ui_draw_shadowed_text(hdc, app->fonts.sampleList, nameText, NAME_X, rowY, COLOR_WHITE, COLOR_SHADOW, 1, 1, &nameRect, DT_LEFT | DT_NOPREFIX | DT_SINGLELINE | DT_END_ELLIPSIS);
    ui_draw_shadowed_text(hdc, app->fonts.sampleList, volText, VOLUME_X, rowY, COLOR_SOFT_WHITE, COLOR_SHADOW, 1, 1, &volRect, DT_RIGHT | DT_NOPREFIX | DT_SINGLELINE);
    ui_draw_shadowed_text(hdc, app->fonts.sampleList, sizeText, SIZE_X, rowY, COLOR_SOFT_WHITE, COLOR_SHADOW, 1, 1, &sizeRect, DT_RIGHT | DT_NOPREFIX | DT_SINGLELINE);
}

void sample_list_draw(AppState *app, HDC hdc)
{
    if (!app || !hdc) {
        return;
    }

    for (int i = 1; i <= SAMPLE_ROW_COUNT; ++i) {
        draw_sample_row(app, hdc, i);
    }
}

void sample_list_release(void)
{
    free(g_cache.pixels);
    g_cache = (SampleListCache){0};
}

void sample_list_draw_offline(AppState *app, HDC hdc, uint32_t *pixels, int stride)
{
    if (!app || !hdc) {
        return;
    }

    const size_t rowPixels = (size_t)CACHE_WIDTH * ROW_HEIGHT;
    if (!g_cache.pixels && pixels && stride >= CACHE_X + CACHE_WIDTH) {
        g_cache.pixels = malloc(SAMPLE_ROW_COUNT * rowPixels * sizeof(*pixels));
    }
    if (!g_cache.pixels || !pixels || stride < CACHE_X + CACHE_WIDTH) {
        sample_list_usage_trigger_draw(app, hdc);
        sample_list_draw(app, hdc);
        return;
    }

    if (g_cache.player != app->player || g_cache.background != app->background.pixels ||
        g_cache.font != app->fonts.sampleList) {
        g_cache.player = app->player;
        g_cache.background = app->background.pixels;
        g_cache.font = app->fonts.sampleList;
        g_cache.validRows = 0;
    }

    uint32_t redraw = 0;
    for (int i = 0; i < SAMPLE_ROW_COUNT; ++i) {
        const uint32_t row = UINT32_C(1) << i;
        const int opacity = sample_list_usage_trigger_opacity(app->sampleHighlightAlpha[i]);
        if (!(g_cache.validRows & row) || g_cache.opacity[i] != opacity) {
            redraw |= row;
            g_cache.opacity[i] = opacity;
        }
    }

    const bool highlightsDrawn = sample_list_usage_trigger_draw_rows(app, hdc, redraw);
    for (int i = 0; i < SAMPLE_ROW_COUNT; ++i) {
        if (redraw & (UINT32_C(1) << i)) {
            draw_sample_row(app, hdc, i + 1);
        }
    }

    const bool captured = GdiFlush() && highlightsDrawn;
    for (int i = 0; i < SAMPLE_ROW_COUNT; ++i) {
        const bool changed = (redraw & (UINT32_C(1) << i)) != 0;
        if (changed && !captured) {
            continue;
        }
        uint32_t *frame = pixels + (size_t)(START_Y + i * ROW_STEP) * stride + CACHE_X;
        uint32_t *cached = g_cache.pixels + (size_t)i * rowPixels;
        uint32_t *destination = changed ? cached : frame;
        const uint32_t *source = changed ? frame : cached;
        const size_t destinationStride = changed ? (size_t)CACHE_WIDTH : (size_t)stride;
        const size_t sourceStride = changed ? (size_t)stride : (size_t)CACHE_WIDTH;
        for (int y = 0; y < ROW_HEIGHT; ++y) {
            memcpy(destination + (size_t)y * destinationStride,
                   source + (size_t)y * sourceStride, CACHE_WIDTH * sizeof(*pixels));
        }
    }
    g_cache.validRows = captured ? ALL_SAMPLE_ROWS : g_cache.validRows & ~redraw;
}

bool sample_list_mouse_down(AppState *app, int x, int y)
{
    int listX1;
    int listX2;
    int listY1;
    int listY2;
    int rowIndex;
    int volume = 0;
    int size = 0;
    wchar_t sampleName[64];
    wchar_t hexText[8];

    if (!app || !player_is_loaded(app)) {
        return false;
    }

    listX1 = 758;
    listX2 = 1349;
    listY1 = START_Y;
    listY2 = START_Y + ((31 - 1) * ROW_STEP) + ROW_HEIGHT;

    if (x < listX1 || x > listX2 || y < listY1 || y > listY2) {
        return false;
    }

    rowIndex = ((y - START_Y) / ROW_STEP) + 1;
    if (rowIndex < 1 || rowIndex > 31) {
        return false;
    }

    app->selectedSampleIndex = rowIndex;

    player_get_sample_info(app, rowIndex, sampleName, sizeof(sampleName) / sizeof(sampleName[0]), &volume, &size);
    swprintf(hexText, sizeof(hexText) / sizeof(hexText[0]), L"%02X", rowIndex);

    if (size <= 1) {
        app_set_status(app, L"Displaying sample # %ls (empty)", hexText);
    } else {
        app_set_status(app, L"Displaying sample # %ls", hexText);
    }

    return true;
}
