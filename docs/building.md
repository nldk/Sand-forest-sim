# Building

## Linux

```sh
cmake --preset linux          # configures into build-release/ (Release)
cmake --build --preset linux
./build-release/verticalForest
```

Requirements: CMake ≥ 3.20, a C++17 compiler, pthreads and the SDL2 development
package (`libsdl2-dev` on Debian/Ubuntu, `sdl2` on Arch). `main.cpp` includes
SDL headers directly, so the build needs SDL2 even though CMake only searches
for it with `QUIET`.

## Windows (cross-compiled from Linux)

```sh
cmake --preset windows        # configures into build-windows/
cmake --build --preset windows
```

This needs MinGW-w64 (`x86_64-w64-mingw32-g++` on `PATH`). The toolchain file is
`cmake/mingw-w64-x86_64.cmake`.

- SDL2 is not taken from the system. CMake downloads SDL's official MinGW
  development package (2.32.10, pinned by SHA-256).
- The GCC runtime is linked statically (`-static`), so the `.exe` runs on a
  machine without MinGW installed.
- `SDL2.dll` is copied next to `verticalForest.exe` after the build. Ship both.
- The binary is linked with `-mconsole`, so `verticalForest.exe train` can still
  print to the terminal.

## Compile-time switches (`src/debug.h`)

| Macro | Effect |
|---|---|
| `DEBUG` | Debug views and keys (L, M, R, F, D, P, mouse placement) and the moisture bookkeeping |
| `PERFORMANCEMONITORING` | Writes ticks/s and update time to the window title once per second |
| `INCLUDE_TRAINING` | Compiles the trainer and the `train` command, and makes `World` count living cells |

At the moment `debug.h` defines all three unconditionally, so every build has
all three, Release builds included. To turn one off, remove its `#define`.
`debug.h` must stay the first include in `cell.h`, because these macros add
member variables to classes.

## Build directories

The presets write to `build-release/` and `build-windows/`. Both are gitignored,
as are any other `build-*/` directories. Don't run CMake in the source tree.
