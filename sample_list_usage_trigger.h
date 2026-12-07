#ifndef SAMPLE_LIST_USAGE_TRIGGER_H
#define SAMPLE_LIST_USAGE_TRIGGER_H

#include "app.h"
#include <stdint.h>

void sample_list_usage_trigger_update(AppState *app, double dt);
void sample_list_usage_trigger_draw(AppState *app, HDC hdc);
int sample_list_usage_trigger_opacity(float alpha);
bool sample_list_usage_trigger_draw_rows(AppState *app, HDC hdc, uint32_t rows);

#endif
