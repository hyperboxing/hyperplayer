#ifndef ACTION_BUTTONS_H
#define ACTION_BUTTONS_H

#include "app.h"
#include <stdbool.h>

bool action_buttons_mouse_down(AppState *app, int x, int y);
void action_buttons_draw_export(const AppState *app, HDC hdc, bool exportActive);

#endif
