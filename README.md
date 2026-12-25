# Windows Dock Mod

A lightweight, native Win32/C++ desktop dock and top bar replacement for Windows.

## Features

- **Animated Application Dock**: Smooth hover magnification, auto-hide support, drag-to-reorder, and window toggling/restoring (including UWP/cloaked windows).
- **Top Bar & Popups**: Includes a top bar (`top_bar.h`) and calendar popup (`calendar_popup.h`).
- **Taskbar & INI Integration**: Loads pinned items from `dock.ini` (`ini_loader.h`) and integrates with Windows taskbar items (`taskbar_loader.h`).
- **Zero-STL Core**: Built directly on Win32 APIs (`windows.h`, `dwmapi.h`, `shellapi.h`) for a minimal footprint.

## Project Structure

- `main.cpp` — Main application entry point, window management, and dock event loop
- `renderer.h` — Dock rendering logic
- `top_bar.h` — Top bar UI and interactions
- `calendar_popup.h` — Calendar popup widget
- `dock_config.h` — Dock configuration constants and structures
- `ini_loader.h` — INI configuration loader
- `taskbar_loader.h` — Windows taskbar item loader
- `system_utils.h` — System and Win32 utility helpers
- `startup_tips.txt` — Startup tips text

## Building

Compile with a C++ compiler on Windows (e.g. MinGW `g++` or MSVC), linking against the required Win32 libraries (`dwmapi`, `shell32`, `user32`, `gdi32`, etc.):

```powershell
g++ -O2 -mwindows main.cpp -o main.exe -ldwmapi -lshell32 -luser32 -lgdi32
```
