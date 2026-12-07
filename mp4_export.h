#ifndef MP4_EXPORT_H
#define MP4_EXPORT_H

#include "app.h"

bool mp4_export_start(AppState *app, const wchar_t *destination);
void mp4_export_begin(AppState *app);
bool mp4_export_get_progress(const AppState *app, unsigned int *progress);
void mp4_export_update(AppState *app);
void mp4_export_shutdown(AppState *app);

#endif
