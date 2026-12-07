**Hyperplayer**

[Download Hyperplayer v1.2 for Windows with FFmpeg included](https://github.com/hyperboxing/hyperplayer/releases/download/v1.2/hyperplayer_v1.2_win64.zip)

NOW WITH MP4 EXPORT!

Extract the ZIP and run `hyperplayer_v1.2.exe`. Keep the included `ffmpeg.exe` beside it to use MP4 Export.

Hyperplayer is a Windows desktop Amiga-MOD player written in C, built around a tracker-style interface inspired by the Amiga ProTracker 2.3.
I made this mainly to use as a base for videocapping playback for demoparty competitions and YouTube videos. I would consider it to be a "Amiga MOD compo player".
It loads and plays module files, shows live playback state, displays pattern data, exposes sample information, and renders multiple synchronized visualizers in the same UI. The app initializes a default hyperplayer.ini on first start, opens a configurable default folder, and is designed around a fixed 1920×1080 interface layout. If the file hyperplayer.ini is missing, it will create it on start with all the default settings.

**THANKS!**

Thanks to LokasNT and Fluke73 (RetroGamingMusic) for beta-testing, coming up with new ideas, changes, fixes and such!

**What it does**

Hyperplayer is focused on .MOD playback and browsing. The built-in file browser shows folders plus MOD files, lets you move through drives and directories, and loads a selected module directly into the player. Once a file is loaded, the browser is hidden so the visualizer panel takes over that area instead, but can be opened again by clicking on the "File Browser" text.
The File Browser is listing all "*.mod" files aswell as files starting with "mod." as per the Amiga standard.
During playback, Hyperplayer uses one ProTracker 2.3D Clone-derived replay state for audio, effects, timing, song position, pattern/order/row data, sample triggers, and channel state. Audio is rendered at 44.1 kHz through the Windows waveOut API.

**Main features**

Tracker-style playback view
Hyperplayer renders a 4-channel pattern view with live row highlighting. The first row of each pattern can use a separate color, the current play row is highlighted in white during playback, and the pattern view is designed to stay visually stable around the play position instead of jumping around aggressively.

**Sample list and sample waveform preview**

The player shows all 31 sample slots with number, name, volume, and size. Clicking a sample locks the sample display to that slot. If no sample is selected, the sample waveform view automatically cycles through non-empty samples every 2 seconds.

**Live sample activity highlighting**

The sample list includes animated background highlights that react to currently active samples detected from playback state.

**Multiple synchronized visualizers**

Hyperplayer includes several real-time visual components:
 * Radial tunnel/ring visualizer with starfield and glow effects
 * Spectrum analyzer
 * VU meter
 * 4-channel quadrascope
 * Sample waveform view
 * Live pattern display
 * Configurable look and behavior

A large part of the visual behavior is controlled through hyperplayer.ini, including stereo separation, pattern colors, quadrascope color, VU meter colors and transparency, sample waveform color, spectrum analyzer settings, sample highlight fade behavior, and many radial visualizer parameters. If the INI is deleted, the app recreates it with defaults on startup.

**Controls**

**Space:** play / pause
**Right Ctrl:** restart playback from the current pattern/order position and play
**S:** stop
**Left Arrow:** previous pattern/order
**Right Arrow:** next pattern/order
**Up Arrow:** load and play previous MOD in the current folder
**Down Arrow:** load and play next MOD in the current folder
**Escape:** quit the application

**How to use it**

On first launch, the app creates hyperplayer.ini if it does not already exist.
The browser opens in the folder defined by DEFAULTDIR. If DEFAULTDIR=. then it starts in the same directory as the executable.
Browse to a folder containing .MOD files.
Click a module to load it.
Press Space or use the on-screen Play button to start playback.
While playing, use the pattern view, sample list, waveform display, spectrum analyzer, quadrascope, VU meter, and radial visualizer to inspect the module in real time.

**Automatic normalization and MP4 export**

Each load scans up to ten minutes of decoded audio in the background. Playback waits for a fixed gain that targets −18 LUFS with a −1 dBFS sample-peak ceiling based on the scan. A silent module uses unity gain.

Click **MP4 Export** and choose a destination. The export uses the current module's normalization gain and renders one playthrough from the beginning with the tracker UI and visualizers at 1920 × 1080 and 30 FPS. The video starts with two seconds of the loaded display and ends with two seconds of the stopped display. Live controls remain available during export. Closing the player cancels an active export.

[Bundled FFmpeg source and build instructions](https://github.com/hyperboxing/hyperplayer/releases/download/v1.2/hyperplayer_v1.2_ffmpeg_source.zip)

A source-only build can use the Windows x64 FFmpeg Essentials build. Copy `bin\ffmpeg.exe` from that archive beside the player. [FFmpeg 9.1 Essentials downloads](https://github.com/GyanD/codexffmpeg/releases/tag/9.1)

**What it uses**

Hyperplayer is built with plain Win32 C and uses:
 * ProTracker 2.3D Clone-derived MOD loading, replay, effect processing, Paula emulation, and mixing
 * Windows waveOut for audio output
 * WIC for loading PNG image assets from memory
 * Embedded resources for the background image, ProTracker font, and mouse cursor PNG
 * COM for WIC-related initialization
 * Double-buffered drawing to reduce flicker during UI updates

**Configuration**

Hyperplayer reads settings from hyperplayer.ini. Current configuration sections include:
SYSTEM
AUDIO
SAMPLELIST
PATTERN
QUADRASCOPE
VUMETER
SAMPLEVIEW
SPECTRUMANALYZER
VISUALIZER

This makes it possible to change the startup folder, stereo image, text colors, waveform colors, VU colors, analyzer layout, sample highlight behavior, and the behavior of the radial tunnel visualizer without recompiling.

Run `compile.bat` to build with the local w64devkit GCC toolchain. The build includes the C sources in `pt2play` and does not require an external playback DLL. You will have to change the local toolchain paths if w64devkit is installed elsewhere.

The ProTracker-derived sources are distributed under the BSD 3-clause license in `pt2play/LICENSE.txt`.

**http://www.hyperunknown.net**

![Hyperplayer screenshot](screenshots/hyperplayer-screenshot.png)


