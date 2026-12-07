#ifndef SAMPLE_LIST_H
#define SAMPLE_LIST_H

#include "app.h"
#include <stdbool.h>
#include <stdint.h>

void sample_list_draw(AppState *app, HDC hdc);
void sample_list_draw_offline(AppState *app, HDC hdc, uint32_t *pixels, int stride);
void sample_list_release(void);
bool sample_list_mouse_down(AppState *app, int x, int y);

#endif
