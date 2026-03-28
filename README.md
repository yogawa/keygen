# Keygen Art Project v1.0

A compact, high-performance Win32 demoscene-style keygen interface written in pure C. This project demonstrates classic demoscene aesthetics including starfields, plasma effects, and MOD music playback within a tiny executable footprint.

![Project Preview](preview.png)

## ✨ Features

- **Ultra Compact**: Final binary is approximately **54 KB**.
- **Retro Graphics**:
  - Real-time Starfield and Plasma effects.
  - CRT-style scanlines.
  - Smooth horizontal scroller.
- **High-Quality Audio**: Integrated **HxCModPlayer** for 44.1kHz stereo MOD music playback.
- **Modern UI Touches**:
  - Neon glow and gradient interface.
  - Layered window transparency (dimmed when inactive).
  - Custom-drawn title bar with Minimize/Close controls.
  - "Always on Top" functionality.
- **Performance Optimized**:
  - Double-buffered GDI rendering for flicker-free animation.
  - Cached GDI objects (Zero allocations per frame).
  - High-resolution timer (1ms) for stable 30 FPS pacing.
- **Functional Tools**:
  - Serial generation simulation.
  - "Copy to Clipboard" feature with visual feedback.

## 🛠️ Requirements

- **OS**: Windows (XP or newer).
- **Compiler**: MinGW-w64 (GCC).
- **Tools**: `windres` (included in MinGW) for resource compilation.

## 🚀 How to Build

1. Ensure you have **MinGW-w64** installed and added to your system PATH.
2. Open a command prompt in the project directory.
3. Run the provided build script:
   ```bash
   compile.bat
   ```
4. The output `demo.exe` will be generated.

### Manual Compilation Command

If you prefer to run it manually:

```bash
windres resource.rc -o resource.o
gcc demo.c hxcmod.c resource.o -o demo.exe -lgdi32 -lwinmm -mwindows -Os -s
```

## 📂 Project Structure

- `demo.c`: Main application logic, rendering engine, and Win32 window management.
- `hxcmod.c / .h`: Lightweight MOD music player engine.
- `resource.rc / .h`: Resource script for embedding the icon and music file.
- `music.mod`: Background music file (ProTracker format).
- `compile.bat`: Quick-build automation script.

## 📜 Credits

- **HxCModPlayer**: Developed by Jean-François Del Nero.
- **Music**: Background MOD music.
- **Developer**: Yoga

---

_Created for Research and Artistic purposes._
