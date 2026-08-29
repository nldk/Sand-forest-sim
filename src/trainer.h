#pragma once

#include "debug.h"

#ifdef INCLUDE_TRAINING

#include "cell.h"
#include "world.h"
#include <atomic>
#include <cstdint>

#define PARALLEL_WORLDS 10
class Trainer{
    World worlds[PARALLEL_WORLDS];
    // Every array below is indexed by world, and each world is touched by
    // exactly one thread, so the only cross-thread traffic is the progress bar
    // on the main thread reading them while the run is still going. Atomic to
    // make that read well-defined, not to synchronise anything.
    std::atomic<uint64_t> scores[PARALLEL_WORLDS];
    // The raw numbers behind each score. Kept so the winner can be reported as
    // "survived T ticks at P cells" -- a bare ratio says nothing on its own.
    std::atomic<uint64_t> worldTicks[PARALLEL_WORLDS];
    std::atomic<uint32_t> worldPeak[PARALLEL_WORLDS];
    std::atomic<uint64_t> tickProgress[PARALLEL_WORLDS];
    std::atomic<bool> worldFinished[PARALLEL_WORLDS];
    bool containsLife(int index);
    // The body of one world run. `outGenomes` receives the mutated genome the
    // run was scored on -- it has to be captured up front, since the seed that
    // carries it is gone by the time the run ends.
    void runWorld(int index, GenomeSet* outGenomes);
    public:
        uint64_t bestScore = 0;
        uint64_t bestTicks = 0;
        uint32_t bestPeakCells = 0;
        GenomeSet genomes;
        Trainer();
        void train();
};
#endif