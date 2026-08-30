#include "world.h"
#include "cell.h"
#include "json.hpp"
#include <algorithm>
#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <string>
#include "json.hpp"

World::World(int width, int height){
    this->height = height;
    this->width = width;
    this->size = width * height ;
    this->cells = (Cell**) malloc(this->size * sizeof(Cell*));
    memset(this->cells, 0, this->size * sizeof(Cell*));
    this->screen = static_cast<uint32_t*>(malloc(size * sizeof(uint32_t)));
    this->light = static_cast<uint16_t*>(malloc(size * sizeof(uint16_t)));
    this->moisture = static_cast<uint16_t*>(malloc(size * sizeof(uint16_t)));
    this->moistureDelta = static_cast<int32_t*>(malloc(size * sizeof(int32_t)));
    memset(this->light, 0, this->size * sizeof(uint16_t));
    memset(this->moisture , 0, this->size * sizeof(uint16_t));
    rng = rng::Random();
    botemRock = 20;
}

void World::setCellAt(int x, int y, Cell* cell,bool freeCell){
    if (freeCell) {
       delete getCellAt(x,y);
    }
    this->cells[x + y * width] = cell;
}


void World::createWorld(){
    // Reset the fields too: the trainer reuses one World for many runs, and
    // leftover moisture or tick state would leak from one run into the next.
    memset(this->light, 0, this->size * sizeof(uint16_t));
    memset(this->moisture, 0, this->size * sizeof(uint16_t));
    this->currentTick = 0;
    this->raining = false;
    this->rainTick = 0;
    this->lastRainingStateSwitch = 0;
    this->durationUntilRainStateSwitch = 0;
    for (int y = 0; y<height - botemRock && y < this->height;y++){
        for(int x = 0; x < this->width; x++){
            Cell* cell = new Cell(Kind::Air);
            setCellAt(x, y, cell);
        }
    }
    for (int y = height - botemRock; y < this->height; y++) {
        for(int x = 0; x < this->width; x++){
            Rock* rock = new Rock(10,100,10);
            setCellAt(x, y, rock);
        }
    }
}



void World::render(PixelWindow* window){
    #ifdef DEBUG
    if (this->debugLight) {
        for (int y = 0; y < this->height; y++) {
            for (int x = 0; x < this->width; x++) {
                uint32_t v = getLightAt(x,y) >> 8; // 16-bit field -> 8-bit grey
                this->screen[x + y * this->width] = 0xFF000000 | (v << 16) | (v << 8) | v;
            }
        }
        window->draw(this->screen, this->width, this->height);
        return;
    }
    if (this->debugMoisture) {
        uint32_t maxM = 0;
        for (int i = 0; i < this->size; i++) {
            if (this->moisture[i] > maxM) maxM = this->moisture[i];
        }
        this->debugMoistureMax = maxM;
        for (int y = 0; y < this->height; y++) {
            for (int x = 0; x < this->width; x++) {
                int i = x + y * this->width;
                int kind = static_cast<int>(this->cells[i]->kind);
                int fill;
                if (kind == static_cast<int>(Kind::Water)) {
                    // A drop carries its water in Water::water, NOT in moisture[] --
                    // a drop's own field slot is always 0. Scaling by the field drew
                    // the wettest thing in the world as near-black. A Water cell is
                    // liquid water by definition, so it renders saturated.
                    fill = 255;
                } else {
                    int cap = moistureProps[kind].capacity;
                    fill = cap ? this->moisture[i] * 255 / cap : 0;
                    if (fill > 255) fill = 255;
                }
                // Dim floor + the rest scaled by how full this kind is.
                int level = moistureTintFloor + fill * (255 - moistureTintFloor) / 255;
                uint32_t tint = moistureTint[kind];
                uint32_t r = (((tint >> 16) & 0xFF) * level) / 255;
                uint32_t g = (((tint >>  8) & 0xFF) * level) / 255;
                uint32_t b = (((tint      ) & 0xFF) * level) / 255;
                this->screen[i] = 0xFF000000 | (r << 16) | (g << 8) | b;
            }
        }
        window->draw(this->screen, this->width, this->height);
        return;
    }
    #endif
    for (int y = 0; y < this->height; y++) {
        for (int x =0; x < this->width; x++) {
            switch (getCellAt(x,y)->kind) {
                case Kind::Air:{
                    this->screen[x + y * this->width] = 0xFF0095FF; //sky blue
                };break;
                case Kind::Rock:{
                    this->screen[x + y * this->width] = 0xFF666668; //grey
                };break;
                case Kind::Water:{
                    this->screen[x + y * this->width] = 0xFF1E5AA8; //deep blue
                };break;
                case Kind::Seed:{
                    this->screen[x + y * this->width] = 0xFF3B2412; //dark husk brown
                };break;
                case Kind::Stem:{
                    this->screen[x + y * this->width] = 0xFF8B5A2B; //bark brown
                };break;
                case Kind::Root:{
                    this->screen[x + y * this->width] = 0xFFC49A6C; //pale tan
                };break;
                case Kind::LeafTissue:{
                    this->screen[x + y * this->width] = 0xFF4C9A2A; //leaf green
                };break;
                case Kind::LeafNerve:{
                    this->screen[x + y * this->width] = 0xFF2E6B1F; //vein green
                };break;
                case Kind::DeadCell:{
                    this->screen[x + y *this->width] = 0x00000000;
                };break;
                default:{
                    this->screen[x + y * this->width] = 0xFFFF00FF; //magenta: unhandled kind
                };break;
            }
        }
    }
    window->draw(this->screen, this->width, this->height);
}
void World::computeLight(){
    for (int x = 0; x < width; x++) {
        uint16_t lightLevel = UINT16_MAX;
        for (int y = 0; y < height; y++) {
            light[x + y * width] = lightLevel;
            Cell* cell = getCellAt(x,y);
            switch (cell->kind) {
                case Kind::Air:{
                    if (lightLevel > 0) {
                        lightLevel--;
                    }
                };break;
                case Kind::LeafTissue:{
                    if (lightLevel > 0) {
                        lightLevel *= 0.70;
                    }
                };break;
                case Kind::LeafNerve:{
                    if (lightLevel > 1) {
                        lightLevel *= 0.65;
                    }else {
                        lightLevel = 0;
                    }
                };break;
                case Kind::Water:{
                    if (lightLevel > 0) {
                        lightLevel = lightLevel * 3 / 4;
                    }
                };break;
                default:{
                    lightLevel = 0;
                };break;
            }
        }
    }
}



uint16_t World::getLightAt(int x, int y){
    return this->light[x + y * width];
}
void World::swap(int x1, int y1, int x2, int y2){
    Cell* cell1 = getCellAt(x1, y1);
    setCellAt(x1, y1, getCellAt(x2, y2),false);
    setCellAt(x2, y2, cell1,false);
}
void World::update(){
    rain();
    computeLight();
    disperseMoisture();
    #ifdef INCLUDE_TRAINING
        containsLivingCells = false;
        livingCellCount = 0;
    #endif
    for (int y = this->height - 1; y >= 0; y--) {
        for (int x = 0;x < width; x++) {
            #ifdef INCLUDE_TRAINING
                // Deliberately BEFORE update(), so every cell is observed at its
                // start-of-tick position and seen exactly once. The count relies
                // on that: of the kinds below only Seed moves, and only downward
                // into a row this bottom-to-top sweep has already passed. A cell
                // kind that ever moves UPWARD would be counted twice here.
                switch (cells[x +y * width]->kind) {
                    case Kind::LeafNerve:
                    case Kind::LeafTissue:
                    case Kind::Stem:
                    case Kind::Root:
                    case Kind::Seed:
                        containsLivingCells = true;
                        livingCellCount++;
                        break;
                    default: break;
                }
            #endif
            cells[x +y * width]->update(this,x,y);
        }
    }
    currentTick++;
}


uint16_t World::getMoistureAt(int x, int y){
    if (x < 0 || x >= width || y < 0 || y >= height) {
        return 0;
    }
    return moisture[x + y * width];
}
void World::evaporate(int x, int y, Cell* cell, int tox, int toy){
    if (x < 0 || x >= width || y < 0 || y >= height || tox < 0 || tox >= width || toy < 0 || toy >= height) {
        return;
    }
    switch (cell->kind) {
        case Kind::Water:{
            Water* water = static_cast<Water*>(cell);
            uint64_t maxEvaporation = (getLightAt(x, y) / UINT16_MAX)  * waterEvaporation;
            uint16_t evaporation = std::min<uint16_t>(maxEvaporation , moistureProps[static_cast<int>(getCellAt(tox, toy)->kind)].capacity - water->water);
            water->water -= evaporation;
            moisture[tox + toy * width] += evaporation; 
            water->water -= std::min<uint16_t>(water->water, maxEvaporation);
            

#ifdef DEBUG
            // Water leaving for the sky, tracked so the books balance and a real
            // leak stands out. Debug-only: nothing in the sim reads it back.
            evaporatedTotal += evaporation;
#endif
        };break;
        default: break;
    }
}

void World::disperseMoisture(){
    // Pass 1: gravity, swept TOP-DOWN on purpose. This is the opposite of the
    // cell sweep in update(), and for the opposite reason: a falling seed must
    // move one cell per tick or it teleports, but rain should reach the soil
    // the same tick it falls rather than taking `height` ticks to cross the sky.
    // Sweeping downward lets a parcel cascade the whole column in one pass.
    for (int y = 0; y < height - 1; y++) {
        for (int x = 0; x < width; x++) {
            int here = x + y * width;
            if (moisture[here] == 0) continue;
            // Only the surplus above this cell's retention can drain away.
            const MoistureProps& ph = moistureProps[static_cast<int>(cells[here]->kind)];
            int mobile = static_cast<int>(moisture[here]) - ph.retention;
            if (mobile <= 0) continue;
            int below = x + (y + 1) * width;
            const MoistureProps& p = moistureProps[static_cast<int>(cells[below]->kind)];
            int room = static_cast<int>(p.capacity) - moisture[below];
            if (room <= 0) continue;
            int flow = mobile * p.permeability / 255;
            if (flow == 0) flow = 1;              // always at least a trickle, so nothing stalls
            flow = std::min(flow, mobile);
            flow = std::min(flow, room);
            moisture[here] -= flow;
            moisture[below] += flow;
        }
    }

    // Pass 2: lateral equalisation. Transfers are accumulated into a delta
    // buffer and applied afterwards, so a left-to-right sweep does not bias
    // the result -- the learner's reward signal must not depend on sweep order.
    // Move a share of the gap between one neighbouring pair, into the delta buffer.
    auto equalise = [&](int ia, int ib){
        int diff = static_cast<int>(moisture[ia]) - static_cast<int>(moisture[ib]);
        if (diff == 0) return;
        int src = diff > 0 ? ia : ib;
        int dst = diff > 0 ? ib : ia;
        int gap = diff > 0 ? diff : -diff;
        const MoistureProps& p = moistureProps[static_cast<int>(cells[dst]->kind)];
        // Subtract inflow already scheduled this tick: two neighbours can each
        // see room independently, and their combined delta would then exceed
        // capacity and be clamped away -- silently destroying water.
        int room = static_cast<int>(p.capacity) - moisture[dst] - moistureDelta[dst];
        if (room <= 0) return;
        int div = moistureSpreadDivisor < 2 ? 2 : moistureSpreadDivisor;
        int flow = gap / div * p.permeability / 255;
        if (flow == 0) flow = 1;
        flow = std::min(flow, gap / 2);       // never overshoot equilibrium and oscillate
        if (moistureSpreadMaxFlow > 0) {
            flow = std::min(flow, static_cast<int>(moistureSpreadMaxFlow));
        }
        flow = std::min(flow, room);
        flow = std::min(flow, static_cast<int>(moisture[src]) + moistureDelta[src]);
        if (flow <= 0) return;
        moistureDelta[src] -= flow;
        moistureDelta[dst] += flow;
    };

    int passes = moistureSpreadPasses < 1 ? 1 : moistureSpreadPasses;
    for (int pass = 0; pass < passes; pass++) {
        memset(moistureDelta, 0, size * sizeof(int32_t));
        for (int y = 0; y < height; y++) {
            for (int x = 0; x + 1 < width; x++) {
                equalise(x + y * width, (x + 1) + y * width);
            }
        }
        for (int i = 0; i < size; i++) {
            int v = static_cast<int>(moisture[i]) + moistureDelta[i];
            if (v < 0) v = 0;
            int cap = moistureProps[static_cast<int>(cells[i]->kind)].capacity;
            if (v > cap) v = cap;                 // safety net; the sweeps respect room
            moisture[i] = static_cast<uint16_t>(v);
        }
    }
}

// Move water from a drop into the ground at (x,y), limited by what that cell
// can still hold. Transfers nothing when there is no room -- that is what makes
// water pool on saturated soil instead of vanishing.
void World::absorb(int x, int y, Water* drop){
    if (x < 0 || x >= width || y < 0 || y >= height) {
        return;
    }
    int i = x + y * width;
    const MoistureProps& p = moistureProps[static_cast<int>(cells[i]->kind)];
    int room = static_cast<int>(p.capacity) - moisture[i];
    if (room <= 0) {
        return;
    }
    int transfer = std::min<int>(drop->water, room);
    transfer = std::min<int>(transfer, p.permeability * 8); // soak in over a few ticks, not instantly
    if (transfer <= 0) {
        return;
    }
    moisture[i] += transfer;
    drop->water -= transfer;
}

void World::rain(){
    if (desert) {
        return;
    }
    #ifdef DEBUG
    if (flood) {
        for (int x = 0; x < width; x++) {
            setCellAt(rng.below(width), 0, new Water(1000)); 
        }
        return;
    }
    #endif

    if (raining && rainTick  % 2 == 0) {
        int amountOfRain = rng.below(width/20) + 1;
        for (int i = 0; i < amountOfRain; i++) {
            setCellAt(rng.below(width), 0, new Water(5000));
        }
    }
    if (currentTick >= lastRainingStateSwitch + durationUntilRainStateSwitch){
        raining = !raining;
        lastRainingStateSwitch = currentTick;
        durationUntilRainStateSwitch = rng.below(maxRainInterval - minRainInterval) + minRainInterval;
    }
    rainTick++;
}
// Safe to call twice, and safe on a default-constructed World: the trainer frees
// worlds explicitly and ~World() frees them again.
void World::freeWorld(){
    free(screen);         screen = nullptr;
    free(moisture);       moisture = nullptr;
    free(light);          light = nullptr;
    free(moistureDelta);  moistureDelta = nullptr;
    if (cells) {
        for (int i = 0; i < size; i++) {
            delete cells[i];
        }
        free(cells);
        cells = nullptr;
    }
    size = 0;
}

// Steal every buffer and leave `other` empty but destructible.
static void takeFrom(World& to, World& from){
    to.width = from.width;   to.height = from.height;   to.size = from.size;
    to.screen = from.screen; to.light = from.light;     to.moisture = from.moisture;
    to.moistureDelta = from.moistureDelta;              to.cells = from.cells;
    from.screen = nullptr;   from.light = nullptr;      from.moisture = nullptr;
    from.moistureDelta = nullptr;                       from.cells = nullptr;
    from.size = 0;
}

World::World(World&& other) noexcept { takeFrom(*this, other); }

World& World::operator=(World&& other) noexcept {
    if (this != &other) {
        freeWorld();
        takeFrom(*this, other);
    }
    return *this;
}
World::~World(){
    freeWorld();
}

void World::loadConfigFromFile(std::string path){
    std::ifstream f(path);
    if (!f) throw std::runtime_error("cannot open " + path);
    nlohmann::json j = nlohmann::json::parse(f,nullptr, true);
    if (!j.contains("width") && j.contains("height")) {
        height = j["height"];
        width = height;
    }else if(!j.contains("height") && j.contains("width")) {
        width = j["width"];
        height = width;
    }else if (j.contains("width") && j.contains("height")) {
        width = j["width"];
        height = j["height"];
    }else {
        throw std::runtime_error("invalid json " + path + " for a world. It specifies neither width nor height.");
    }
    minRainInterval = j.at("minimum rain interval");
    maxRainInterval = j.at("maximum rain interval");
    waterEvaporation = j.at("water evaporation speed");
    moistureSpreadDivisor = j.at("moistureSpeadDivisor");
    moistureSpreadPasses = j.at("moisture spread passes");
    moistureSpreadMaxFlow = j.at("moisture spread max flow");
    f.close();
}

void World::saveConfigToFile(std::string path){
    std::ofstream f(path);
    nlohmann::json j = nlohmann::json();
    j["width"] = width;
    j["height"] = height;
    j["minimum rain interval"] = minRainInterval;
    j["maximum rain interval"] = maxRainInterval;
    j["water evaporation speed"] = waterEvaporation;
    f.close();
}