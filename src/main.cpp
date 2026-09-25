#include <chrono>
#include <cstdint>
#include <cstdio>

#include <SDL2/SDL_events.h>
#include <SDL2/SDL_mouse.h>
#include <cstring>
#include <fstream>
#include <string>
#include <iostream>
#include <sys/types.h>

#include "PixelWindow.hpp"
#include "cell.h"
#include "trainer.h"
#include "userCells.h"
#include "world.h"


void runGame(const GenomeSet* genomesIn, bool startPaused = false){
    uint16_t ticksPerSecond = 160;

    PixelWindow window = PixelWindow("Vertical Forest", SCREEN_WIDTH, SCREEN_HEIGHT, PixelWindow::Fit::IntegerScale, false);
    World world = World(SCREEN_WIDTH / 8, SCREEN_HEIGHT / 8);
    GenomeSet genomes;
    if (!genomesIn) {
        genomes[Kind::LeafTissue] = Genome(40000,  300, 100,   5, 2, 100, 100, 200);
        genomes[Kind::LeafTissue].lightConvertionRate = 50;
        genomes[Kind::LeafNerve]  = Genome(12000,  300, 100,  50, 2, 1000, 1000, 200);
        genomes[Kind::Stem]       = Genome( 80,  300, 100, 500, 1, 5000, 5000, 200);
        genomes[Kind::Root]       = Genome(    0,  300,  40,  20, 1, 2000, 2000, 200);
        genomes[Kind::Seed]       = Genome(    0,    0,  50,   3, 1,   0,   0, 200);

        genomes[Kind::Rock]  = Genome();
        genomes[Kind::Water] = Genome();
        genomes[Kind::Air]   = Genome();
    }else {
        genomes = *genomesIn;
    }
    genomes.saveToFile("genomes");
    world.createWorld(world.height - 5);
    world.setCellAt(world.width / 2,0, new Seed(50, genomes));
    //world.setCellAt(world.width - 50,0, new Seed(50, genomes));
    int refreshRate = 60;
    SDL_DisplayMode mode;
    if (SDL_GetWindowDisplayMode(window.sdlWindow(), &mode) == 0 && mode.refresh_rate > 0) {
        refreshRate = mode.refresh_rate;
    }

    double tickAccum = 0.0;
    const int maxTicksPerFrame = 2560;
    bool pause = startPaused;

    #ifdef PERFORMANCEMONITORING
    auto lastReport = std::chrono::steady_clock::now();
    uint64_t lastReportTick = 0;
    double updateMsAccum = 0.0;
    #endif

    while (window.isOpen()) {
        window.pumpEvents([&world, &window, &ticksPerSecond, &pause, &genomes](const SDL_Event& e){
            if (e.type == SDL_KEYDOWN && (e.key.keysym.sym == SDLK_EQUALS || e.key.keysym.sym == SDLK_KP_PLUS)) {
                ticksPerSecond = (ticksPerSecond >= 32768) ? 65535 : ticksPerSecond * 2;
            }
            if (e.type == SDL_KEYDOWN && (e.key.keysym.sym == SDLK_MINUS || e.key.keysym.sym == SDLK_KP_MINUS)) {
                ticksPerSecond = (ticksPerSecond <= 1) ? 1 : ticksPerSecond / 2;
            }
            #ifdef DEBUG
            if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_l) {
                world.debugLight = !world.debugLight; // L toggles the light field view
                world.debugMoisture = false;
            }
            if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_m) {
                world.debugMoisture = !world.debugMoisture; // M toggles the moisture view
                world.debugLight = false;
            }
            if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_r) {
                world.raining = !world.raining; // R toggles the rain
                world.lastRainingStateSwitch = world.currentTick;
                world.durationUntilRainStateSwitch = world.rng.below(4000) + 1000;
            }
            if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_f) {
                world.flood = !world.flood; // F toggles flood
            }
            if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_d) {
                world.desert = !world.desert; // D toggles desert wich stops rain
            }
            if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_p) {
                pause = !pause; // P Pauses
            }
            if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
                int bx, by;
                if (window.windowToBuffer(e.button.x, e.button.y, world.width, world.height, bx, by)) {
                    world.setCellAt(bx, by, new Water(100));
                }
            }
            if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_RIGHT) {
                int bx, by;
                if (window.windowToBuffer(e.button.x, e.button.y, world.width, world.height, bx, by)) {
                    world.setCellAt(bx, by, new Seed(50, genomes));
                }
            }
            #endif
        });
        double ticksPerFrame = double(ticksPerSecond) / refreshRate;
        tickAccum += ticksPerFrame;
        int ticksThisFrame = static_cast<int>(tickAccum);
        if (ticksThisFrame > maxTicksPerFrame) {
            ticksThisFrame = maxTicksPerFrame;
            tickAccum = 0.0;
        } else {
            tickAccum -= ticksThisFrame;
        }

        #ifdef PERFORMANCEMONITORING
        auto t0 = std::chrono::steady_clock::now();
        #endif
        for (int i = 0; i < ticksThisFrame; i++) {
            if (!pause) {
                world.update();
            }
        }
        #ifdef PERFORMANCEMONITORING
        auto t1 = std::chrono::steady_clock::now();
        updateMsAccum += std::chrono::duration<double, std::milli>(t1 - t0).count();
        #endif

        world.render(&window);

        #ifdef PERFORMANCEMONITORING
        auto now = std::chrono::steady_clock::now();
        if (now - lastReport >= std::chrono::seconds(1)) {
            uint64_t ticks = world.currentTick - lastReportTick;
            double elapsed = std::chrono::duration<double>(now - lastReport).count();
            char title[256];
            #ifdef DEBUG
            if (world.debugMoisture) {
                snprintf(title, sizeof title,
                         "Vertical Forest - %.1f tick/s - tick %llu - MOISTURE (wettest cell = %u)",
                         ticks / elapsed, (unsigned long long)world.currentTick,
                         world.debugMoistureMax);
            } else
            #endif
            {
                snprintf(title, sizeof title,
                         "Vertical Forest - %.1f tick/s (target %u) - %d Hz x%.2f - update %.3f ms - tick %llu",
                         ticks / elapsed, (unsigned)ticksPerSecond,
                         refreshRate, double(ticksPerSecond) / refreshRate,
                         ticks ? updateMsAccum / ticks : 0.0,
                         (unsigned long long)world.currentTick);
            }
            window.setTitle(title);
            lastReport = now;
            lastReportTick = world.currentTick;
            updateMsAccum = 0.0;
        }
        #endif

        //std::this_thread::sleep_for(std::chrono::milliseconds(128/2));
    }
}

int main(int argc, char *argv[]){


    if (argc > 1) {
        #ifdef INCLUDE_TRAINING
        if (!strcmp(argv[1], "train")) {
            Trainer trainer = Trainer();
            std::cout << "starting training\n";
            trainer.train();
            std::cout << "training finnished printing best genome with score: " << trainer.bestScore << "\n";
            for (int i = 0; i < amountOfKinds; i++) {
                std::cout << trainer.genomes[i] << "\n";
            }
        }else
        #endif
        if (!strcmp(argv[1], "--genome")) {
            if (argc > 2) {
                GenomeSet genomes = GenomeSet(argv[2]);
                runGame(&genomes, argc > 3 ? !strcmp(argv[3], "pause") : false);
            }else {
                std::cout << "--genome [file]" << argv[1];
            }
        }else {
            runGame(nullptr,!strcmp(argv[1], "pause"));
        }
    }else {
        runGame(nullptr);
    }
    return 0;
}