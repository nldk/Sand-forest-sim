#include "debug.h"
#ifdef INCLUDE_TRAINING
#include "trainer.h"
#include "cell.h"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <thread>
#include <unistd.h>
#include <iostream>
#define TRAIN_CYCLES 500
#define MAX_TRAIN_TICKS 100000
#define PROGRESS_BAR_WIDTH 40
// Redraw every N ticks. Frequent enough that the bar still moves through a world
// that survives to MAX_TRAIN_TICKS, rare enough that the write never shows up in
// a profile of the innermost training loop.
#define PROGRESS_TICK_INTERVAL 512
// How often the main thread wakes to redraw while the worlds run. Worlds no
// longer report to the bar themselves -- they only publish counters.
#define PROGRESS_POLL_MS 100

// Fitness is survival per cell: how long the plant stayed alive divided by the
// most cells it ever occupied. Scaled by FITNESS_SCALE because the division is
// integer -- without headroom, plants a few percent apart would tie at the same
// whole number and selection would pick arbitrarily between them.
#define FITNESS_SCALE 1000
// A run scores zero unless the plant reached at least this many cells. Survival
// per cell is maximised by a plant that grows as little as possible: a seed that
// germinates into nothing lives ~5000 ticks (its starting food) at one cell,
// which beats any real plant by an order of magnitude. This floor rules that
// degenerate winner out without capping how large a plant may get.
#define MIN_PLANT_CELLS 10
// Where the best genome so far is written. Saved on every improvement rather
// than only at the end, so a run that is interrupted still leaves its best
// result behind. Distinct from the founder file runGame() writes.
#define TRAINED_GENOME_PATH "trained.json"

// Overwriting one line with \r only makes sense on a terminal. Redirected to a
// file it would produce a single enormous line, so there we stay quiet and let
// train() print a plain line per cycle instead.
static bool progressIsInteractive(){
    static const bool interactive = isatty(fileno(stdout));
    return interactive;
}

// `fraction` is progress over the WHOLE run, 0..1. Worlds run concurrently now,
// so there is no single "current world" to name -- how many have finished and
// how many ticks have been simulated in total say more.
static void drawProgress(double fraction, int cycle, int worldsDone, uint64_t ticks, uint64_t best){
    if (!progressIsInteractive()) {
        return;
    }
    if (fraction < 0.0) fraction = 0.0;
    if (fraction > 1.0) fraction = 1.0;
    const int filled = static_cast<int>(fraction * PROGRESS_BAR_WIDTH);
    putchar('\r');
    putchar('[');
    for (int i = 0; i < PROGRESS_BAR_WIDTH; i++) {
        putchar(i < filled ? '#' : '-');
    }
    // The trailing spaces blank out any leftover from a longer previous line.
    printf("] %3d%%  cycle %2d/%d  worlds %3d/%d  ticks %9llu  best %llu    ",
           static_cast<int>(fraction * 100.0),
           cycle + 1, TRAIN_CYCLES,
           worldsDone, PARALLEL_WORLDS,
           static_cast<unsigned long long>(ticks),
           static_cast<unsigned long long>(best));
    fflush(stdout);
}

Trainer::Trainer(){
    for (int i = 0; i < PARALLEL_WORLDS;i++) {
        worlds[i] = World(SCREEN_WIDTH / 8, SCREEN_HEIGHT / 8);
    }
}
void Trainer::train(){
    genomes[Kind::LeafTissue] = Genome(0,  UINT16_MAX, UINT16_MAX,   UINT16_MAX, UINT16_MAX, 0, 0, 0);
    genomes[Kind::LeafTissue].lightConvertionRate = 50;
    genomes[Kind::LeafNerve]  = Genome(UINT16_MAX,  UINT16_MAX, UINT16_MAX,  UINT16_MAX, UINT16_MAX, 0, 0, 0);
    genomes[Kind::Stem]       = Genome( UINT16_MAX,  UINT16_MAX, UINT16_MAX, UINT16_MAX, UINT16_MAX, 0, 0, 0);
    genomes[Kind::Root]       = Genome(    0,  UINT16_MAX,  UINT16_MAX,  0, UINT16_MAX, 0, 0, 0);
    genomes[Kind::Seed]       = Genome(    0,    UINT16_MAX,  UINT16_MAX,   0, UINT16_MAX,   0,   0, 0);
    // Not plant tissue -- these rows exist only so indexing by Kind stays valid.
    genomes[Kind::Rock]  = Genome();
    genomes[Kind::Water] = Genome();
    genomes[Kind::Air]   = Genome();
    for (int i = 0; i < TRAIN_CYCLES; i++) {
        // Each thread writes only its own row, and nothing reads a row until
        // after the join, so no synchronisation is needed on this.
        GenomeSet worldGenomes[PARALLEL_WORLDS];
        for (int w = 0; w < PARALLEL_WORLDS; w++) {
            scores[w].store(0, std::memory_order_relaxed);
            tickProgress[w].store(0, std::memory_order_relaxed);
            worldFinished[w].store(false, std::memory_order_relaxed);
        }

        // A thread per world. The worlds share nothing -- separate cells,
        // buffers, RNG and score slot -- so the only thing to get right is that
        // each thread touches only its own index. `genomes` is read by all of
        // them, but it is only written between cycles, with every thread joined.
        std::thread runners[PARALLEL_WORLDS];
        for (int w = 0; w < PARALLEL_WORLDS; w++) {
            runners[w] = std::thread(&Trainer::runWorld, this, w, &worldGenomes[w]);
        }

        // Draw from this thread alone while they work, so the bar needs no lock.
        for (;;) {
            int done = 0;
            uint64_t ticks = 0;
            double cycleFraction = 0.0;
            uint64_t liveBest = bestScore;
            for (int w = 0; w < PARALLEL_WORLDS; w++) {
                const uint64_t tick = tickProgress[w].load(std::memory_order_relaxed);
                ticks += tick;
                if (worldFinished[w].load(std::memory_order_acquire)) {
                    done++;
                    cycleFraction += 1.0;
                    const uint64_t score = scores[w].load(std::memory_order_relaxed);
                    if (score > liveBest) {
                        liveBest = score;
                    }
                } else {
                    // A world that dies early jumps straight to 1.0 when it
                    // finishes; until then this is the best guess available.
                    cycleFraction += static_cast<double>(tick) / MAX_TRAIN_TICKS;
                }
            }
            drawProgress((i + cycleFraction / PARALLEL_WORLDS) / TRAIN_CYCLES,
                         i, done, ticks, liveBest);
            if (done == PARALLEL_WORLDS) {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(PROGRESS_POLL_MS));
        }
        for (int w = 0; w < PARALLEL_WORLDS; w++) {
            runners[w].join();
        }

        uint64_t maxScore = 0;
        int index = 0;
        for (int s = 0; s < PARALLEL_WORLDS; s++) {
            const uint64_t score = scores[s].load(std::memory_order_relaxed);
            if (score > maxScore) {
                maxScore = score;
                index = s;
            }
        }
        if (maxScore > bestScore) {
            bestScore = maxScore;
            bestTicks = worldTicks[index].load(std::memory_order_relaxed);
            bestPeakCells = worldPeak[index].load(std::memory_order_relaxed);
            genomes = worldGenomes[index];
            genomes.saveToFile(TRAINED_GENOME_PATH);
        }
        if (!progressIsInteractive()) {
            std::cout << "cycle " << (i + 1) << "/" << TRAIN_CYCLES
                      << "  cycle best " << maxScore
                      << "  overall best " << bestScore
                      << " (" << bestTicks << " ticks, " << bestPeakCells << " cells)"
                      << std::endl;
        }
        // No early break: bestScore is a ratio now, not a tick count, so there is
        // no saturation point to stop at the way MAX_TRAIN_TICKS used to provide.
    }
    if (progressIsInteractive()) {
        putchar('\n');
        fflush(stdout);
    }
    if (bestScore > 0) {
        std::cout << "best genome saved to " << TRAINED_GENOME_PATH << "\n";
    } else {
        std::cout << "no world scored above 0, nothing saved\n";
    }
}

void Trainer::runWorld(int index, GenomeSet* outGenomes){
    World& world = worlds[index];
    world.createWorld(world.height - 20);

    Seed* seed = new Seed(50, genomes);
    world.setCellAt(world.width / 2, 0, seed);
    *outGenomes = seed->genomes;

    // Peak rather than final size: a plant that fills the world and then dies
    // back to a stump was still ginormous while it did it.
    uint32_t peakCells = 0;
    world.update();
    if (world.livingCellCount > peakCells) {
        peakCells = world.livingCellCount;
    }
    while(world.containsLivingCells && world.currentTick < MAX_TRAIN_TICKS){
        world.update();
        if (world.livingCellCount > peakCells) {
            peakCells = world.livingCellCount;
        }
        if ((world.currentTick % PROGRESS_TICK_INTERVAL) == 0) {
            tickProgress[index].store(world.currentTick, std::memory_order_relaxed);
        }
    }
    // The floor doubles as the divide-by-zero guard: peakCells is only used
    // below once it is known to be at least MIN_PLANT_CELLS.
    const uint64_t score = peakCells >= MIN_PLANT_CELLS
        ? world.currentTick * FITNESS_SCALE / peakCells
        : 0;
    tickProgress[index].store(world.currentTick, std::memory_order_relaxed);
    worldTicks[index].store(world.currentTick, std::memory_order_relaxed);
    worldPeak[index].store(peakCells, std::memory_order_relaxed);
    scores[index].store(score, std::memory_order_relaxed);
    // Release: the score above must be visible to the drawing thread before the
    // flag it keys off is.
    worldFinished[index].store(true, std::memory_order_release);
    // No freeWorld() here: createWorld replaces every cell on the next
    // run, and freeing leaves cells == nullptr for it to write through.
}

bool Trainer::containsLife(int index){
    for (int y = 0; y < worlds[index].height; y++) {
        for (int x = 0; x < worlds[index].width; x++) {
            switch (worlds[index].getCellAt(x, y)->kind) {
                case Kind::LeafNerve:return true;break;
                case Kind::LeafTissue:return true;break;
                case Kind::Stem:return true;break;
                case Kind::Root:return true;break;
                case Kind::Seed:return true;break;
                default: break;
            }
        }
    }
    return false;
}
#endif