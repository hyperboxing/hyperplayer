#include "mp4_export.h"

#include "player.h"
#include "ui.h"

#include <commdlg.h>
#include <stdint.h>
#include <stdlib.h>
#include <wchar.h>

enum {
    VIDEO_WIDTH = UI_OFFLINE_WIDTH,
    VIDEO_HEIGHT = UI_OFFLINE_HEIGHT,
    VIDEO_FPS = 30,
    VIDEO_BYTES = VIDEO_WIDTH * VIDEO_HEIGHT * 4,
    HOLD_FRAMES = 2 * VIDEO_FPS,
    AUDIO_PER_FRAME = PLAYER_SAMPLE_RATE / VIDEO_FPS,
    AUDIO_CHUNK = AUDIO_PER_FRAME * 4,
    EXPORT_PATH_CAPACITY = 32768
};

_Static_assert(PLAYER_SAMPLE_RATE % VIDEO_FPS == 0, "Audio frames must align with video frames");

enum { EXPORT_WORKING, EXPORT_CANCELLED, EXPORT_COMMITTING };

typedef struct Mp4Export {
    AppState renderApp;
    PlayerTrack *track;
    HANDLE worker;
    HANDLE cancel;
    volatile LONG progress;
    volatile LONG commitState;
    bool completed;
    wchar_t error[256];
    wchar_t destination[EXPORT_PATH_CAPACITY];
    wchar_t audioPath[EXPORT_PATH_CAPACITY];
    wchar_t videoPath[EXPORT_PATH_CAPACITY];
} Mp4Export;

typedef struct VideoEncoder {
    HANDLE process;
    HANDLE pipe;
    HANDLE writeEvent;
} VideoEncoder;

static bool is_cancelled(const Mp4Export *job)
{
    return WaitForSingleObject(job->cancel, 0) == WAIT_OBJECT_0;
}

static HANDLE reserve_temp_file(const Mp4Export *job, wchar_t *path, const wchar_t *extension)
{
    static volatile LONG sequence;
    const wchar_t *fileName = wcsrchr(job->destination, L'\\');
    if (fileName == NULL) {
        SetLastError(ERROR_INVALID_NAME);
        return INVALID_HANDLE_VALUE;
    }

    size_t dirLength = (size_t)(fileName + 1 - job->destination);
    if (dirLength + 64 > EXPORT_PATH_CAPACITY) {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return INVALID_HANDLE_VALUE;
    }

    wmemcpy(path, job->destination, dirLength);
    HANDLE file;
    DWORD error;
    do {
        swprintf(path + dirLength, EXPORT_PATH_CAPACITY - dirLength,
                 L".hyperplayer-%08lX-%08lX-%ls.tmp",
                 GetCurrentProcessId(), (DWORD)InterlockedIncrement(&sequence), extension);
        file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        error = file == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    } while (error == ERROR_FILE_EXISTS);

    if (file == INVALID_HANDLE_VALUE) {
        path[0] = L'\0';
        SetLastError(error);
    }
    return file;
}

static bool write_pcm(HANDLE file, const int16_t *pcm, int frames)
{
    DWORD bytes = (DWORD)(frames * 2 * sizeof(*pcm));
    DWORD written = 0;
    return WriteFile(file, pcm, bytes, &written, NULL) && written == bytes;
}

static bool stage_audio(Mp4Export *job, float gain, uint64_t *songSamples)
{
    HANDLE file = reserve_temp_file(job, job->audioPath, L"audio");
    if (file == INVALID_HANDLE_VALUE) {
        swprintf(job->error, ARRAYSIZE(job->error),
                 L"Could not create the temporary export audio file (Windows error %lu).", GetLastError());
        return false;
    }

    AppState *app = &job->renderApp;
    const int16_t silence[AUDIO_PER_FRAME * 2] = {0};
    int16_t pcm[AUDIO_CHUNK * 2];
    bool ok = false;
    if (!player_offline_init(app, job->track, gain) || !player_offline_start(app)) {
        wcscpy(job->error, L"Could not prepare the MOD for export.");
        goto cleanup;
    }

    for (int i = 0; i < HOLD_FRAMES; ++i) {
        if (is_cancelled(job) || !write_pcm(file, silence, AUDIO_PER_FRAME))
            goto cleanup;
    }
    while (!player_offline_finished(app) && !is_cancelled(job)) {
        int frames = player_offline_render(app, pcm, AUDIO_CHUNK);
        if (frames < 0 || (frames == 0 && !player_offline_finished(app))) {
            wcscpy(job->error, L"Could not complete the MOD playthrough.");
            goto cleanup;
        }
        if (!write_pcm(file, pcm, frames))
            goto cleanup;
        *songSamples += (unsigned int)frames;
    }
    for (int i = 0; i < HOLD_FRAMES; ++i) {
        if (is_cancelled(job) || !write_pcm(file, silence, AUDIO_PER_FRAME))
            goto cleanup;
    }
    ok = true;

cleanup:
    if (!ok && job->error[0] == L'\0')
        wcscpy(job->error, L"Could not write the temporary export audio file.");
    player_shutdown(app);
    CloseHandle(file);
    return ok;
}

static void encoder_close(VideoEncoder *encoder)
{
    if (encoder->pipe != NULL)
        CloseHandle(encoder->pipe);
    if (encoder->writeEvent != NULL)
        CloseHandle(encoder->writeEvent);
    if (encoder->process != NULL) {
        if (WaitForSingleObject(encoder->process, 0) == WAIT_TIMEOUT &&
            TerminateProcess(encoder->process, ERROR_CANCELLED)) {
            WaitForSingleObject(encoder->process, INFINITE);
        }
        CloseHandle(encoder->process);
    }
}

static bool encoder_open(VideoEncoder *encoder, Mp4Export *job, const wchar_t *executable)
{
    static volatile LONG sequence;
    static const wchar_t commandFormat[] =
        L"\"%ls\" -hide_banner -loglevel error -nostats -nostdin -xerror -y "
        L"-f rawvideo -pixel_format bgra -video_size %dx%d -framerate %d -i pipe:0 "
        L"-f s16le -ar %d -ac 2 -i \"%ls\" -map 0:v:0 -map 1:a:0 "
        L"-c:v libx264 -preset veryfast -crf 16 -pix_fmt yuv420p -threads:v 4 "
        L"-r %d -fps_mode cfr -video_track_timescale 48000 "
        L"-c:a aac -profile:a aac_low -b:a 320k -ac 2 -ar 48000 "
        L"-movie_timescale 48000 -movflags +faststart -f mp4 \"%ls\"";
    SECURITY_ATTRIBUTES inheritable = {sizeof(inheritable), NULL, TRUE};
    STARTUPINFOEXW startup = {0};
    PROCESS_INFORMATION process = {0};
    wchar_t pipeName[96];
    HANDLE childInput = INVALID_HANDLE_VALUE;
    HANDLE nullOutput = INVALID_HANDLE_VALUE;
    wchar_t *command = NULL;
    SIZE_T attributesSize = 0;
    bool attributesReady = false;
    bool opened = false;
    DWORD failure = ERROR_NOT_ENOUGH_MEMORY;

    HANDLE temporary = reserve_temp_file(job, job->videoPath, L"video");
    if (temporary == INVALID_HANDLE_VALUE) {
        swprintf(job->error, ARRAYSIZE(job->error),
                 L"Could not create a temporary MP4 beside the destination (Windows error %lu).", GetLastError());
        return false;
    }
    CloseHandle(temporary);

    swprintf(pipeName, ARRAYSIZE(pipeName), L"\\\\.\\pipe\\hyperplayer-mp4-%08lX-%08lX",
             GetCurrentProcessId(), (DWORD)InterlockedIncrement(&sequence));
    encoder->pipe = CreateNamedPipeW(pipeName,
        PIPE_ACCESS_OUTBOUND | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 1024 * 1024, 0, 0, NULL);
    if (encoder->pipe == INVALID_HANDLE_VALUE) {
        failure = GetLastError();
        encoder->pipe = NULL;
        goto cleanup;
    }
    childInput = CreateFileW(pipeName, GENERIC_READ, 0, &inheritable, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (childInput == INVALID_HANDLE_VALUE) {
        failure = GetLastError();
        goto cleanup;
    }
    nullOutput = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            &inheritable, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (nullOutput == INVALID_HANDLE_VALUE) {
        failure = GetLastError();
        goto cleanup;
    }
    encoder->writeEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (encoder->writeEvent == NULL) {
        failure = GetLastError();
        goto cleanup;
    }

    command = malloc(EXPORT_PATH_CAPACITY * sizeof(*command));
    if (command == NULL)
        goto cleanup;
    if (swprintf(command, EXPORT_PATH_CAPACITY, commandFormat, executable, VIDEO_WIDTH, VIDEO_HEIGHT,
                 VIDEO_FPS, PLAYER_SAMPLE_RATE, job->audioPath, VIDEO_FPS, job->videoPath) < 0) {
        failure = ERROR_FILENAME_EXCED_RANGE;
        goto cleanup;
    }

    InitializeProcThreadAttributeList(NULL, 1, 0, &attributesSize);
    startup.lpAttributeList = malloc(attributesSize);
    if (startup.lpAttributeList == NULL)
        goto cleanup;
    if (!InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &attributesSize)) {
        failure = GetLastError();
        goto cleanup;
    }
    attributesReady = true;
    HANDLE inherited[] = {childInput, nullOutput};
    if (!UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                   inherited, sizeof(inherited), NULL, NULL)) {
        failure = GetLastError();
        goto cleanup;
    }
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = childInput;
    startup.StartupInfo.hStdOutput = nullOutput;
    startup.StartupInfo.hStdError = nullOutput;
    if (is_cancelled(job))
        goto cleanup;
    if (!CreateProcessW(executable, command, NULL, NULL, TRUE,
                        EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW,
                        NULL, NULL, &startup.StartupInfo, &process)) {
        failure = GetLastError();
        goto cleanup;
    }
    encoder->process = process.hProcess;
    CloseHandle(process.hThread);
    opened = true;

cleanup:
    if (attributesReady)
        DeleteProcThreadAttributeList(startup.lpAttributeList);
    free(startup.lpAttributeList);
    free(command);
    if (nullOutput != INVALID_HANDLE_VALUE)
        CloseHandle(nullOutput);
    if (childInput != INVALID_HANDLE_VALUE)
        CloseHandle(childInput);
    if (!opened && !is_cancelled(job)) {
        swprintf(job->error, ARRAYSIZE(job->error),
                 L"Could not start FFmpeg (Windows error %lu).", failure);
    }
    return opened;
}

static bool encoder_write_frame(VideoEncoder *encoder, const Mp4Export *job, const void *pixels)
{
    if (is_cancelled(job))
        return false;

    OVERLAPPED operation = {0};
    operation.hEvent = encoder->writeEvent;
    ResetEvent(encoder->writeEvent);
    DWORD written = 0;
    if (!WriteFile(encoder->pipe, pixels, VIDEO_BYTES, NULL, &operation)) {
        if (GetLastError() != ERROR_IO_PENDING)
            return false;
        HANDLE waits[] = {encoder->writeEvent, job->cancel, encoder->process};
        if (WaitForMultipleObjects(ARRAYSIZE(waits), waits, FALSE, INFINITE) != WAIT_OBJECT_0) {
            CancelIoEx(encoder->pipe, &operation);
            GetOverlappedResult(encoder->pipe, &operation, &written, TRUE);
            return false;
        }
    }
    return GetOverlappedResult(encoder->pipe, &operation, &written, FALSE) && written == VIDEO_BYTES;
}

static bool encoder_save(VideoEncoder *encoder, Mp4Export *job)
{
    CloseHandle(encoder->pipe);
    encoder->pipe = NULL;
    HANDLE waits[] = {job->cancel, encoder->process};
    DWORD exitCode = 0;
    DWORD result = WaitForMultipleObjects(ARRAYSIZE(waits), waits, FALSE, INFINITE);
    if (result != WAIT_OBJECT_0 + 1 || !GetExitCodeProcess(encoder->process, &exitCode)) {
        wcscpy(job->error, L"Could not wait for FFmpeg to finish.");
        return false;
    }
    if (exitCode != 0) {
        swprintf(job->error, ARRAYSIZE(job->error), L"FFmpeg could not encode the video (exit code %lu).", exitCode);
        return false;
    }
    if (is_cancelled(job) ||
        InterlockedCompareExchange(&job->commitState, EXPORT_COMMITTING, EXPORT_WORKING) != EXPORT_WORKING) {
        return false;
    }
    if (!MoveFileExW(job->videoPath, job->destination, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        swprintf(job->error, ARRAYSIZE(job->error), L"Could not save the MP4 (Windows error %lu).", GetLastError());
        return false;
    }
    job->videoPath[0] = L'\0';
    return true;
}

static bool render_video(Mp4Export *job, VideoEncoder *encoder, float gain, uint64_t songSamples)
{
    AppState *app = &job->renderApp;
    const uint64_t musicFrames = songSamples / AUDIO_PER_FRAME + (songSamples % AUDIO_PER_FRAME != 0);
    const uint64_t stopFrame = HOLD_FRAMES + musicFrames;
    const uint64_t frameCount = stopFrame + HOLD_FRAMES;
    int16_t audio[AUDIO_PER_FRAME * 2];
    BITMAPINFO bitmapInfo = {0};
    bitmapInfo.bmiHeader.biSize = sizeof(bitmapInfo.bmiHeader);
    bitmapInfo.bmiHeader.biWidth = VIDEO_WIDTH;
    bitmapInfo.bmiHeader.biHeight = -VIDEO_HEIGHT;
    bitmapInfo.bmiHeader.biPlanes = 1;
    bitmapInfo.bmiHeader.biBitCount = 32;
    bitmapInfo.bmiHeader.biCompression = BI_RGB;
    HDC dc = CreateCompatibleDC(NULL);
    void *pixels = NULL;
    HBITMAP bitmap = dc != NULL ? CreateDIBSection(dc, &bitmapInfo, DIB_RGB_COLORS, &pixels, NULL, 0) : NULL;
    HGDIOBJ oldBitmap = bitmap != NULL ? SelectObject(dc, bitmap) : NULL;
    bool rendered = false;
    if (oldBitmap == NULL || oldBitmap == HGDI_ERROR || !player_offline_init(app, job->track, gain)) {
        wcscpy(job->error, L"Could not prepare the offline player display.");
        goto cleanup;
    }

    for (uint64_t frame = 0; frame < frameCount; ++frame) {
        if (is_cancelled(job))
            goto cleanup;
        if (frame == HOLD_FRAMES && !player_offline_start(app)) {
            wcscpy(job->error, L"Could not start the offline MOD replay.");
            goto cleanup;
        }
        if (frame == stopFrame)
            player_offline_stop(app);

        app->lastUpdateTick = 1 + frame * 1000 / VIDEO_FPS;
        ui_update_visuals(app, frame == 0 ? 0.0 : 1.0 / VIDEO_FPS);
        ui_draw_offline(app, dc, pixels);
        GdiFlush();
        if (!encoder_write_frame(encoder, job, pixels)) {
            wcscpy(job->error, L"Could not send the video frames to FFmpeg.");
            goto cleanup;
        }

        if (frame >= HOLD_FRAMES && frame < stopFrame) {
            uint64_t remaining = songSamples - (frame - HOLD_FRAMES) * AUDIO_PER_FRAME;
            int requested = remaining < AUDIO_PER_FRAME ? (int)remaining : AUDIO_PER_FRAME;
            if (player_offline_render(app, audio, requested) != requested ||
                player_offline_finished(app) != (frame + 1 == stopFrame)) {
                wcscpy(job->error, L"The offline MOD replay duration changed while exporting.");
                goto cleanup;
            }
        }
        const LONG progress = (LONG)((double)(frame + 1) * 100.0 / (double)frameCount);
        InterlockedExchange(&job->progress, progress < 99 ? progress : 99);
    }
    rendered = true;

cleanup:
    ui_release_visuals();
    player_shutdown(app);
    if (oldBitmap != NULL && oldBitmap != HGDI_ERROR)
        SelectObject(dc, oldBitmap);
    if (bitmap != NULL)
        DeleteObject(bitmap);
    if (dc != NULL)
        DeleteDC(dc);
    return rendered;
}

static DWORD WINAPI export_worker(void *arg)
{
    Mp4Export *job = arg;
    VideoEncoder encoder = {0};
    wchar_t executable[EXPORT_PATH_CAPACITY];
    const wchar_t ffmpegName[] = L"ffmpeg.exe";
    uint64_t songSamples = 0;
    float gain = 1.0f;
    DWORD length = GetModuleFileNameW(NULL, executable, ARRAYSIZE(executable));
    wchar_t *fileName = length > 0 && length < ARRAYSIZE(executable) ? wcsrchr(executable, L'\\') : NULL;
    if (fileName == NULL || (size_t)(fileName + 1 - executable) + ARRAYSIZE(ffmpegName) > ARRAYSIZE(executable)) {
        wcscpy(job->error, L"Could not locate FFmpeg beside the player executable.");
        goto cleanup;
    }
    wcscpy(fileName + 1, ffmpegName);
    if (GetFileAttributesW(executable) == INVALID_FILE_ATTRIBUTES) {
        wcscpy(job->error, L"Place ffmpeg.exe beside the player executable to export MP4.");
        goto cleanup;
    }
    if (!player_track_wait_for_gain(job->track, job->cancel, &gain)) {
        wcscpy(job->error, L"Could not get the track's normalization gain.");
        goto cleanup;
    }
    if (!stage_audio(job, gain, &songSamples) || !encoder_open(&encoder, job, executable))
        goto cleanup;
    if (render_video(job, &encoder, gain, songSamples))
        job->completed = encoder_save(&encoder, job);

cleanup:
    encoder_close(&encoder);
    if (job->audioPath[0] != L'\0')
        DeleteFileW(job->audioPath);
    if (job->videoPath[0] != L'\0')
        DeleteFileW(job->videoPath);
    return 0;
}

static void free_job(Mp4Export *job)
{
    if (job->worker != NULL)
        CloseHandle(job->worker);
    if (job->cancel != NULL)
        CloseHandle(job->cancel);
    player_track_release(job->track);
    free(job);
}

bool mp4_export_start(AppState *app, const wchar_t *destination)
{
    if (app == NULL || app->mp4Export != NULL || destination == NULL || destination[0] == L'\0')
        return false;
    PlayerTrack *track = player_get_track(app);
    if (track == NULL)
        return false;
    Mp4Export *job = calloc(1, sizeof(*job));
    if (job == NULL) {
        player_track_release(track);
        return false;
    }
    job->track = track;
    DWORD pathLength = GetFullPathNameW(destination, ARRAYSIZE(job->destination), job->destination, NULL);
    if (pathLength == 0 || pathLength >= ARRAYSIZE(job->destination)) {
        free_job(job);
        return false;
    }

    job->renderApp = *app;
    job->renderApp.player = NULL;
    job->renderApp.mp4Export = NULL;
    job->renderApp.hwnd = NULL;
    job->renderApp.directory = (DirectoryListing){0};
    job->renderApp.selectedSampleIndex = 0;
    job->renderApp.sampleDisplayCurrentSlot = 0;
    job->renderApp.sampleDisplayTimer = 0.0;
    ZeroMemory(job->renderApp.sampleHighlightAlpha, sizeof(job->renderApp.sampleHighlightAlpha));
    job->renderApp.mouseX = -1;
    job->renderApp.mouseY = -1;
    job->renderApp.showFileBrowser = false;
    job->renderApp.offlineRendering = true;
    job->cancel = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (job->cancel != NULL)
        job->worker = CreateThread(NULL, 0, export_worker, job, 0, NULL);
    if (job->worker == NULL) {
        free_job(job);
        return false;
    }
    app->mp4Export = job;
    return true;
}

void mp4_export_begin(AppState *app)
{
    if (app == NULL || app->mp4Export != NULL || !player_is_loaded(app))
        return;

    wchar_t *path = calloc(EXPORT_PATH_CAPACITY, sizeof(*path));
    if (path == NULL) {
        MessageBoxW(app->hwnd, L"Could not prepare the MP4 Save As dialog.", L"MP4 Export", MB_OK | MB_ICONERROR);
        return;
    }
    const wchar_t *name = player_get_current_name(app);
    if (name != NULL && name[0] != L'\0') {
        size_t length = wcslen(name);
        if (length > 4 && _wcsicmp(name + length - 4, L".mod") == 0)
            length -= 4;
        else if (length > 4 && _wcsnicmp(name, L"mod.", 4) == 0) {
            name += 4;
            length -= 4;
        }
        swprintf(path, EXPORT_PATH_CAPACITY, L"%.*ls.mp4", (int)length, name);
    }

    OPENFILENAMEW dialog = {0};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = app->hwnd;
    dialog.lpstrFilter = L"MP4 video (*.mp4)\0*.mp4\0";
    dialog.nFilterIndex = 1;
    dialog.lpstrFile = path;
    dialog.nMaxFile = EXPORT_PATH_CAPACITY;
    dialog.lpstrDefExt = L"mp4";
    dialog.lpstrTitle = L"Save MP4 As";
    dialog.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_NOREADONLYRETURN;
    if (GetSaveFileNameW(&dialog)) {
        if (!mp4_export_start(app, path))
            MessageBoxW(app->hwnd, L"Could not start the MP4 export.", L"MP4 Export", MB_OK | MB_ICONERROR);
    } else if (CommDlgExtendedError() != 0) {
        MessageBoxW(app->hwnd, L"Could not open the MP4 Save As dialog.", L"MP4 Export", MB_OK | MB_ICONERROR);
    }
    free(path);
}

bool mp4_export_get_progress(const AppState *app, unsigned int *progress)
{
    if (app == NULL || app->mp4Export == NULL)
        return false;
    if (progress != NULL)
        *progress = (unsigned int)InterlockedCompareExchange(&app->mp4Export->progress, 0, 0);
    return true;
}

void mp4_export_update(AppState *app)
{
    Mp4Export *job = app != NULL ? app->mp4Export : NULL;
    if (job == NULL || WaitForSingleObject(job->worker, 0) != WAIT_OBJECT_0)
        return;

    bool complete = job->completed;
    wchar_t error[ARRAYSIZE(job->error)];
    wcscpy(error, job->error[0] == L'\0' ? L"MP4 export failed." : job->error);
    app->mp4Export = NULL;
    free_job(job);
    InvalidateRect(app->hwnd, NULL, FALSE);
    MessageBoxW(app->hwnd, complete ? L"MP4 export is complete." : error,
                L"MP4 Export", MB_OK | (complete ? MB_ICONINFORMATION : MB_ICONERROR));
}

void mp4_export_shutdown(AppState *app)
{
    Mp4Export *job = app != NULL ? app->mp4Export : NULL;
    if (job == NULL)
        return;
    if (InterlockedCompareExchange(&job->commitState, EXPORT_CANCELLED, EXPORT_WORKING) == EXPORT_WORKING)
        SetEvent(job->cancel);
    WaitForSingleObject(job->worker, INFINITE);
    app->mp4Export = NULL;
    free_job(job);
}
