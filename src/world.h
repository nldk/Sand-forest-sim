#pragma once

// cell.h first -- it pulls in debug.h, so DEBUG is defined before the #ifdef
// blocks inside class World below.
#include "cell.h"
#include "PixelWindow.hpp"
#include <cstdint>
#define SCREEN_WIDTH 1920
#define SCREEN_HEIGHT 1080

// Moisture behaviour per cell kind. Rows MUST stay in Kind's declaration order:
// LeafTissue, LeafNerve, Stem, Root, Seed, Rock, Water, Air.
//   capacity     - how much moisture this kind can hold
//   permeability - how readily moisture crosses into it, out of 255
//   retention    - how much it holds against gravity ("field capacity"). Only
//                  moisture above this drains downward, so soil stays damp near
//                  the surface instead of everything pooling on bedrock.
struct MoistureProps { uint16_t capacity; uint8_t permeability; uint16_t retention; };
static const MoistureProps moistureProps[] = {
    {  2000,  100,   800 }, // LeafTissue
    {  2000, 120,   800 }, // LeafNerve
    {  4000,  80,  1500 }, // Stem
    {  4000, 200,  2000 }, // Root
    {  1000,  20,   400 }, // Seed
    { 20000,  60,  8000 }, // Rock  - the soil reservoir roots draw from
    { UINT16_MAX, 255, 0 }, // Water - liquid, holds nothing back
    {   200, 255,     150 }, // Air   - near-zero capacity, so rain falls straight through
};

#ifdef DEBUG
// Moisture-view tint per cell kind, same row order as moistureProps. Each kind is
// scaled against its OWN capacity, so a saturated air cell reads as bright as
// saturated rock despite holding 100x less -- one shared linear scale cannot show
// ranges that far apart. Dry cells keep a dim floor of their tint so "this kind
// cannot hold water" stays distinguishable from "this cell is bone dry".
static const uint32_t moistureTint[] = {
    0xFF6BE06B, // LeafTissue - green
    0xFF3FA83F, // LeafNerve  - darker green
    0xFFC08040, // Stem       - bark
    0xFFE0B070, // Root       - tan
    0xFFB08050, // Seed       - husk
    0xFF4090FF, // Rock       - soil blue
    0xFF80E0FF, // Water      - bright cyan
    0xFFC0D8E8, // Air        - pale sky
};
static const int moistureTintFloor = 40; // out of 255
#endif

class World{
    public:
    rng::Random rng;
    uint64_t currentTick = 0;
    int width = 0, height = 0;
    uint32_t* screen = nullptr;
    uint16_t* light = nullptr;
    uint16_t* moisture = nullptr;
    int32_t* moistureDelta = nullptr; // scratch for disperseMoisture's lateral pass
    bool raining = false;
    uint64_t lastRainingStateSwitch = 0;
    uint32_t durationUntilRainStateSwitch = 0;
    uint16_t rainTick = 0;
    Cell** cells = nullptr;
    int size = 0;
    #ifdef INCLUDE_TRAINING
    bool containsLivingCells = 0;
    // Plant cells alive at the start of this tick. See the counting loop in
    // update() for why "start of this tick" is the only thing it can mean.
    uint32_t livingCellCount = 0;
    #endif
    #ifdef DEBUG
    bool debugLight = false;    // render the light field as greyscale instead of cells
    bool debugMoisture = false; // render the moisture field as blue instead of cells
    bool debugRain = false;
    bool flood = false;
    uint32_t debugMoistureMax = 0; // wettest cell of the last moisture render, for the title bar
    #endif
    uint16_t waterEvaporation = 20;
    uint8_t moistureSpreadDivisor = 2;
    uint8_t moistureSpreadPasses = 2;
    uint16_t moistureSpreadMaxFlow = 0;
#ifdef DEBUG
    uint64_t evaporatedTotal = 0; // running total of water lost to the sky
#endif
    bool desert = false;
    World(int width, int height);
    World() = default;
    // World owns raw malloc'd buffers and frees them in ~World(), so the
    // compiler-generated shallow copy double-frees. Nothing needs a copy;
    // moving is enough, and deleting the copy makes the mistake a build error.
    World(const World&) = delete;
    World& operator=(const World&) = delete;
    World(World&& other) noexcept;
    World& operator=(World&& other) noexcept;
    void createWorld(int airY);
    inline Cell* getCellAt(int x, int y){
    return this->cells[x + y * width];
    }
    uint16_t getLightAt(int x, int y);
    uint16_t getMoistureAt(int x, int y);
    void setCellAt(int x, int y, Cell* cell,bool freeCell = true);
    void swap(int x1, int y1, int x2, int y2);
    void render(PixelWindow * window);
    void update();
    void evaporate(int x, int y, Cell* cell, int tox, int toy);
    void absorb(int x, int y, Water* drop);
    void computeLight();
    void rain();
    void disperseMoisture();
    void freeWorld();
    ~World();
};