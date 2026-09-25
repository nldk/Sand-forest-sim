cmake_minimum_required(VERSION 3.20)
project(VerticalForest VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)


add_executable(verticalForest src/main.cpp src/cell.cpp src/world.cpp src/PixelWindow.hpp src/cell.h src/world.h src/rng.hpp src/debug.h src/trainer.h src/trainer.cpp src/json.hpp)

find_package(Threads REQUIRED)
target_link_libraries(verticalForest PRIVATE Threads::Threads)

if(WIN32)
    # No system SDL2 when cross-compiling for Windows (or building on a bare
    # Windows box with MinGW), so fetch SDL's prebuilt MinGW development
    # package. It ships its own sdl2-config.cmake, which find_package below
    # picks up through the prefix path.
    include(FetchContent)
    FetchContent_Declare(sdl2_mingw
        URL      https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-devel-2.32.10-mingw.tar.gz
        URL_HASH SHA256=83a5d74012311edc3c0d40ea6faecbe57ad692aa033fa5dc273cc937e3938ff2
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(sdl2_mingw)
    set(SDL2_MINGW_PREFIX ${sdl2_mingw_SOURCE_DIR}/x86_64-w64-mingw32)
    list(APPEND CMAKE_PREFIX_PATH    ${SDL2_MINGW_PREFIX})
    list(APPEND CMAKE_FIND_ROOT_PATH ${SDL2_MINGW_PREFIX})
endif()

find_package(SDL2 QUIET)
if(SDL2_FOUND)
    if(WIN32)
        # SDL2main supplies WinMain and hands off to our main(). It MUST be
        # linked before SDL2: it is a static archive whose unresolved SDL_*
        # symbols are only searched in libraries that follow it.
        target_link_libraries(verticalForest PRIVATE SDL2::SDL2main)
        # The MinGW package exports only <prefix>/include/SDL2 on its targets;
        # the sources include <SDL2/SDL.h>, so the parent directory is needed too.
        target_include_directories(verticalForest PRIVATE ${SDL2_INCLUDE_DIRS})
    endif()
    target_link_libraries(verticalForest PRIVATE SDL2::SDL2)
    target_compile_definitions(verticalForest PRIVATE RF_SDL2)
endif()

if(WIN32 AND MINGW)
    # Bake the GCC runtime (libstdc++, libgcc, winpthread) into the .exe so it
    # runs on a machine without MinGW installed. SDL2 stays a DLL -- SDL's
    # MinGW package only provides it that way -- so copy it beside the .exe.
    # -mconsole: with SDL2main providing WinMain the linker would otherwise
    # pick the GUI subsystem, and "verticalForest.exe train" would print nothing.
    target_link_options(verticalForest PRIVATE -static -mconsole)
    add_custom_command(TARGET verticalForest POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${SDL2_MINGW_PREFIX}/bin/SDL2.dll
                $<TARGET_FILE_DIR:verticalForest>
        COMMENT "Copying SDL2.dll next to verticalForest.exe")
endif()