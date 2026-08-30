#include "cell.h"

#include <algorithm>
#include <climits>
#include <cstdint>
#include <fstream>
#include <ostream>
#include <ratio>
#include <string>
#include "world.h"
#include "json.hpp"

void Cell::update(World* world, int x, int y){
    (void)world; (void)x; (void)y;
    return;
}

void Rock::update(World* world, int x, int y){
    (void)world; (void)x; (void)y;
    return;
}

void Seed::update(World* world, int x, int y){
    food--;
    if (food<0) {
        world->setCellAt(x, y, new DeadCell(genomes[kind].maxHealth));
        return;
    }
    if (y + 1 >= world->height) {
        return;
    }
    Kind cellkindUnder = world->getCellAt(x,y+1)->kind;
    switch (cellkindUnder) {
        case Kind::Air:{
            world->swap(x,y, x, y+1);
        };break;
        case Kind::Rock:{
            
            if (world->getMoistureAt(x,y+1) >= rootMoistureMinimum ) {
                world->setCellAt(x, y, new Stem(this->food, 0, 0, genomes));
                return;
            }
        };break;
        default: break;
    }
}
void Stem::update(World* world, int x, int y){
    food-= genomes[kind].upkeep;
    if (food<0) {
        world->setCellAt(x, y, new DeadCell(genomes[kind].maxHealth));
        return;
    }
    if (y + 1 >= world->height) {
        return;
    }
    tryGrow(world, x, y);
    transport(world, x, y);
}

// Every plant kind derives from PlantCell; anything else does not carry sap.
static PlantCell* asPlantCell(Cell* cell){
    switch (cell->kind) {
        case Kind::LeafTissue:
        case Kind::LeafNerve:
        case Kind::Stem:
        case Kind::Root:
            return static_cast<PlantCell*>(cell);
        default:
            return nullptr;
    }
}

void PlantCell::transport(World* world, int x, int y){
    static const int dx[4] = { 1, -1, 0,  0 };
    static const int dy[4] = { 0,  0, 1, -1 };
    // Throughput is a per-tick budget for the whole cell, not per neighbour --
    // otherwise a cell with four neighbours would move four times as much sap.
    int waterBudget = genomes[kind].waterThroughput;
    int foodBudget  = genomes[kind].foodThroughput;

    // Sap moves down its OWN concentration gradient, from fuller to emptier,
    // the way disperseMoisture equalises soil. orderClass only biases which
    // direction is favoured: water is pushed harder toward higher rank (up,
    // to the leaves) and food toward lower (down, to the roots).
    //
    // Rank alone used to decide the transfer, which made the top and bottom of
    // the plant infinite sinks: every cell handed sap onward regardless of
    // whether the neighbour held 2 units or 65000, so the endpoints filled and
    // everything between them sat at a fixed level forever.
    auto flow = [&](int mine, int theirs, int reserve, int bias, int budget){
        int spare = mine - reserve;
        if (spare <= 0 || budget <= 0) {
            return 0;
        }
        int gap = mine - theirs;
        if (gap <= 0) {
            return 0;               // neighbour is no emptier; nothing to give
        }
        int give = gap / plantFlowDivisor;
        if (bias > 0) {
            give = gap / 2;         // favoured direction moves twice as much
        } else if (bias < 0) {
            give = gap / 8;         // against the grain, a trickle
        }
        if (give <= 0) {
            give = 1;
        }
        return std::min({ give, spare, budget, gap / 2 });
    };

    for (int d = 0; d < 4; d++) {
        if (waterBudget <= 0 && foodBudget <= 0) {
            return;
        }
        int nx = x + dx[d];
        int ny = y + dy[d];
        if (nx < 0 || nx >= world->width || ny < 0 || ny >= world->height) {
            continue;
        }
        PlantCell* neighbour = asPlantCell(world->getCellAt(nx, ny));
        if (neighbour == nullptr) {
            continue;
        }
        int rank = 0;
        if (neighbour->orderClass > orderClass) {
            rank = 1;
        } else if (neighbour->orderClass < orderClass) {
            rank = -1;
        }

        // Water: favoured toward higher rank.
        int giveWater = flow(water, neighbour->water, plantWaterReserve, rank, waterBudget);
        giveWater = std::min(giveWater, plantStoreCap - neighbour->water);
        if (giveWater > 0) {
            neighbour->water += giveWater;
            water -= giveWater;
            waterBudget -= giveWater;
        }

        // Food: favoured toward lower rank, so the bias is inverted.
        int giveFood = flow(food, neighbour->food, plantFoodReserve, -rank, foodBudget);
        giveFood = std::min(giveFood, plantStoreCap - neighbour->food);
        if (giveFood > 0) {
            neighbour->food += giveFood;
            food -= giveFood;
            foodBudget -= giveFood;
        }
    }
}

void Root::update(World* world, int x, int y){
    food-= genomes[kind].upkeep;
    if (food<0) {
        world->setCellAt(x, y, new DeadCell(genomes[kind].maxHealth,Kind::Rock));
        return;
    }
    int i = x + y * world->width;
    int uptake = std::min<int>({ static_cast<int>(world->moisture[i]),
                            static_cast<int>(genomes[kind].waterThroughput),
                            plantStoreCap - water });
    if (uptake > 0) {
        world->moisture[i] -= uptake;
        water += uptake;
    }
    tryGrow(world, x, y);
    transport(world, x, y);
}

void LeafTissue::update(World* world, int x, int y){
    uint32_t convertion = std::min(std::min(water,lightConvertionRate),INT_MAX - food) * (static_cast<double>(world->getLightAt(x, y)) / UINT16_MAX);
    water -= convertion;
    food += convertion;
    food-= genomes[kind].upkeep;
    if (food<0) {
        world->setCellAt(x, y, new DeadCell(genomes[kind].maxHealth));
        return;
    }
    transport(world, x, y);
}

void LeafNerve::update(World* world, int x, int y){
    food-= genomes[kind].upkeep;
    if (food<0) {
        world->setCellAt(x, y, new DeadCell(genomes[kind].maxHealth));
        return;
    }
    tryGrow(world, x, y);
    transport(world, x, y);
}

void Water::update(World* world, int x, int y){
    if (y + 1 >= world->height) {
        return;
    }
    if (world->getCellAt(x,y+1)->kind == Kind::Air) {
        world->swap(x,y, x, y+1);
        return;
    }
    if (world->getCellAt(x,y+1)->kind == Kind::Water) {
        Water* below = static_cast<Water*>(world->getCellAt(x,y+1));
        int transfer = std::min<int>(moistureProps[static_cast<int>(Kind::Water)].capacity - below->water, this->water);
        below->water += transfer;
        this->water -= transfer;
    }
    if (x + 1 < world->width) {
        if (world->getCellAt(x + 1,y + 1)->kind == Kind::Air) {
            world->swap(x,y, x + 1, y + 1);
            return;
        }
    }
    if (x - 1 >= 0) {
        if (world->getCellAt(x - 1,y + 1)->kind == Kind::Air) {
            world->swap(x,y, x - 1, y + 1);
            return;
        }
    }
    world->absorb(x, y + 1, this);
    if (y - 1 > 0) {
        if (world->getCellAt(x, y -1)->kind == Kind::Air) {
            world->evaporate(x, y, this, x, y - 1);
        }
    }
    if (water == 0) {
        world->setCellAt(x, y, new Cell(Kind::Air));
    }
}

#define FOOD_THROUGHTPUT_WEIGHT 3
#define WATER_THROUGHTPUT_WEIGHT 2
#define MAX_HEALTH_WEIGHT 5
#define FOOD_GROTH_THRESHHOLD_WEIGHT 2
#define UPKEEP_WEIGTH 5
#define LIGHT_GROW_THRESHOLD_WEIGHT 1
#define LIGHT_CONVERTIONRATE_WEIGHT 10

#define BUILD_COST_DIVISOR 512

Genome::Genome(const Genome* genome, bool mutate = false){
    if (mutate){
    static thread_local rng::Random rng;

        auto nudge = [](uint32_t base, uint32_t span){
            return base + static_cast<uint32_t>(static_cast<int32_t>(rng.below(span * 2)) - static_cast<int32_t>(span));
        };
        if (genome->foodThroughput > 20) {
            foodThroughput = nudge(genome->foodThroughput, 20);
        }else {
            foodThroughput = genome->foodThroughput;
        }
        if (genome->waterThroughput > 20) {
            waterThroughput = nudge(genome->waterThroughput, 20);
        }else {
            waterThroughput = genome->waterThroughput;
        }
        if (genome->maxHealth > 20) {
            maxHealth = nudge(genome->maxHealth, 20);
        }else {
            maxHealth = genome->maxHealth;
        }
        if (genome->foodGrothThreshold > 20) {
            foodGrothThreshold = nudge(genome->foodGrothThreshold, 20);
        }else {
            foodGrothThreshold = genome->foodGrothThreshold;
        }
        if (genome->lightGrowThreshold > 20) {
            lightGrowThreshold = static_cast<uint16_t>(nudge(genome->lightGrowThreshold, 20));
        }else {
            lightGrowThreshold = genome->lightGrowThreshold;
        }
        if (genome->lightConvertionRate > 20) {
            lightConvertionRate = static_cast<uint16_t>(nudge(genome->lightConvertionRate, 20));
        }else {
            lightConvertionRate = genome->lightConvertionRate;
        }
        if (genome->upkeep > 5) {
            upkeep = static_cast<uint16_t>(nudge(genome->upkeep, 5));
        }else {
            upkeep = genome->upkeep;
        }
    }else {
        upkeep = genome->upkeep;
        lightConvertionRate = genome->lightConvertionRate;
        lightGrowThreshold = genome->lightGrowThreshold;
        foodGrothThreshold = genome->foodGrothThreshold;
        foodThroughput = genome->foodThroughput;
        maxHealth = genome->maxHealth;
        waterThroughput = genome->waterThroughput;
    }
    
    foodReserve = genome->foodReserve;
    buildCost = (lightConvertionRate * LIGHT_CONVERTIONRATE_WEIGHT + (UINT16_MAX - upkeep) * UPKEEP_WEIGTH + lightGrowThreshold * LIGHT_GROW_THRESHOLD_WEIGHT  + foodThroughput * FOOD_THROUGHTPUT_WEIGHT + waterThroughput * WATER_THROUGHTPUT_WEIGHT + maxHealth * MAX_HEALTH_WEIGHT) / BUILD_COST_DIVISOR;
}

std::ostream& operator<<(std::ostream& os, const Genome& g){
    return os << "Genome{lightGrow=" << g.lightGrowThreshold
              << " foodGrow="  << g.foodGrothThreshold
              << " reserve="   << g.foodReserve
              << " cost="      << g.buildCost
              << " hp="        << g.maxHealth
              << " upkeep="    << g.upkeep
              << " waterTp="   << g.waterThroughput
              << " foodTp="    << g.foodThroughput
              << " conv="      << g.lightConvertionRate
              << "}";
}

GenomeSet::GenomeSet(const GenomeSet& other, bool mutate){
    for (int i = 0; i < amountOfKinds; i++) {
        genomes[i] = Genome(&other.genomes[i], mutate);
    }
}

bool Stem::tryGrow(World* world, int x, int y){
    const Genome& me = genomes[kind];
    if (food < (int)me.foodGrothThreshold) return false;

    static const int dx[4] = { 0, 0, -1, 1 };
    static const int dy[4] = { -1, 1, 0, 0 };
    struct Cand { int nx, ny, order; Kind k; };
    Cand cand[4]; int n = 0;

    for (int d = 0; d < 4; d++) {
        int nx = x + dx[d], ny = y + dy[d];
        if (nx < 0 || nx >= world->width || ny < 0 || ny >= world->height) {
            continue;
        }
        int order = this->orderClass + (dy[d] < 0 ? 1 : dy[d] > 0 ? -1 : 0);
        Kind there = world->getCellAt(nx, ny)->kind;
        Kind k;
        if (there == Kind::Air) {
            k = world->getLightAt(nx, ny) >= genomes[Kind::LeafNerve].lightGrowThreshold ? Kind::LeafNerve : Kind::Stem;
        }else if (there == Kind::Rock && world->getMoistureAt(nx, ny) >= rootMoistureMinimum) {
                k = Kind::Root;
        }else {
            continue;
        }
        if (food - static_cast<int>(me.upkeep) < static_cast<int>(genomes[k].buildCost)) {
            continue;
        }
        if (k == Kind::LeafTissue) {
            if (isAllowedToGrow(world, nx, ny, k, 4)) {
                cand[n++] = {nx ,ny, order, k};
                continue;
            }
        }
        if (isAllowedToGrow(world, nx, ny, k, 3)) {
            cand[n++] = {nx ,ny, order, k};
        }

    }
    if (n == 0) {
        return false;
    }
    const Cand& c = cand[world->rng.below(static_cast<uint32_t>(n))];
    Cell* build;
    switch (c.k) {
        case Kind::LeafNerve: {build = new LeafNerve(c.order,genomes);};break;
        case Kind::Root: {build = new Root(c.order,genomes);};break;
        case Kind::Stem: {build = new Stem(c.order,genomes);};break;
        default:return false;
    }
    food -= static_cast<int>(genomes[c.k].buildCost);
    world->setCellAt(c.nx, c.ny, build);
    return true;
}

bool LeafNerve::tryGrow(World* world, int x, int y){
    const Genome& me = genomes[kind];
    if (food < (int)me.foodGrothThreshold) return false;
    if (water < 500) {
        return false;
    }
    static const int dx[4] = { 0, 0, -1, 1 };
    static const int dy[4] = { -1, 1, 0, 0 };
    struct Cand { int nx, ny, order; Kind k; };
    Cand cand[4]; int n = 0;
    for (int d = 0; d < 4; d++) {
        int nx = x + dx[d], ny = y + dy[d];
        if (nx < 0 || nx >= world->width || ny < 0 || ny >= world->height) {
            continue;
        }
        int order = this->orderClass + (dy[d] < 0 ? 1 : dy[d] > 0 ? -1 : 0);
        Kind there = world->getCellAt(nx, ny)->kind;
        Kind k;
        if (there == Kind::Air) {
            if (world->getLightAt(nx, ny) >= genomes[Kind::LeafTissue].lightGrowThreshold) {
                if (isAllowedToGrow(world, nx, ny, Kind::LeafTissue, 2)) {
                    k = Kind::LeafTissue;
                    if (food - static_cast<int>(me.upkeep) < static_cast<int>(genomes[k].buildCost)) {
                        continue;
                    }
                    cand[n++] = {nx ,ny, order, k};
                    continue;
                }else {
                    if (isAllowedToGrow(world, nx, ny, Kind::LeafNerve, 3)) {
                    k = Kind::LeafNerve;
                    if (food - static_cast<int>(me.upkeep) < static_cast<int>(genomes[k].buildCost)) {
                        continue;
                    }
                    cand[n++] = {nx ,ny, order, k};
                    continue;
                    }
                }
            }else {
                if (isAllowedToGrow(world, nx, ny, Kind::LeafNerve, 3)) {
                    k = Kind::LeafNerve;
                    if (food - static_cast<int>(me.upkeep) < static_cast<int>(genomes[k].buildCost)) {
                        continue;
                    }
                    cand[n++] = {nx ,ny, order, k};
                    continue;
                }
            }
        }else {
            continue;
        }
        
    }
    if (n == 0) {
        return false;
    }
    Cand& c = cand[world->rng.below(static_cast<uint32_t>(n))];;
    for (int i = 0; i < n; i++ ) {
        if (cand[i].k == Kind::LeafTissue) {
            c = cand[i];
            break;
        }
    }
    Cell* build;
    switch (c.k) {
        case Kind::LeafTissue: {build = new LeafTissue(genomes[Kind::LeafTissue].lightConvertionRate, c.order, genomes);};break;
        case Kind::LeafNerve: {build = new LeafNerve(c.order,genomes);};break;
        default:return false;
    }
    food -= static_cast<int>(genomes[c.k].buildCost);
    world->setCellAt(c.nx, c.ny, build);
    return true;
}
bool PlantCell::isAllowedToGrow(World* world, int x, int y, Kind kind, uint8_t maxNabours){
    uint8_t nabours = 0;
    static const int nabourx[8] = { -1, -1,-1, 0,0,1,1,1};
    static const int naboury[8] = {1,0,-1,1,-1,1,0,-1};
    for (int d = 0; d<8;d++) {
        int nx = x + nabourx[d], ny = y + naboury[d];
        if (nx < 0 || nx >= world->width || ny < 0 || ny >= world->height) {
            continue;
        }
        if (world->getCellAt(nx, ny)->kind == kind) {
            nabours++;
        }
    }
    if (nabours >= maxNabours) {
        return false;
    }
    return true;
}
bool Root::tryGrow(World* world, int x, int y){
    const Genome& me = genomes[kind];
    if (food < (int)me.foodGrothThreshold) return false;

    static const int dx[4] = { 0, 0, -1, 1 };
    static const int dy[4] = { -1, 1, 0, 0 };
    struct Cand { int nx, ny, order; Kind k; };
    Cand cand[4]; int n = 0;


    for (int d = 0; d < 4; d++) {
        int nx = x + dx[d], ny = y + dy[d];
        if (nx < 0 || nx >= world->width || ny < 0 || ny >= world->height) {
            continue;
        }
        int order = this->orderClass + (dy[d] < 0 ? 1 : dy[d] > 0 ? -1 : 0);
        Kind there = world->getCellAt(nx, ny)->kind;
        Kind k;
        if (there == Kind::Air && world->getLightAt(nx, ny) >= genomes[Kind::Stem].lightGrowThreshold) {
            k = Kind::Stem;
        }else if (there == Kind::Rock && world->getMoistureAt(nx, ny) >= rootMoistureMinimum && water < INT_MAX / 3) {
                k = Kind::Root;
        }else {
            continue;
        }
        if (food  - static_cast<int>(me.foodReserve) - static_cast<int>(me.upkeep) < static_cast<int>(genomes[k].buildCost)) {
            continue;
        }
        if (isAllowedToGrow(world, nx, ny, k,3)) {
            cand[n++] = {nx ,ny, order, k};
        }
    }
    if (n == 0) {
        return false;
    }
    const Cand& c = cand[world->rng.below(static_cast<uint32_t>(n))];

    Cell* build;
    switch (c.k) {
        case Kind::Root: {build = new Root(c.order,genomes);};break;
        case Kind::Stem: {build = new Stem(c.order,genomes);};break;
        default:return false;
    }
    food -= static_cast<int>(genomes[c.k].buildCost);
    world->setCellAt(c.nx, c.ny, build);
    transport(world, x, y);
    return true;
}

// The kinds that carry a genome, and the JSON key each is saved under. Save and
// load both walk this one list, so the file format cannot drift between them
// and does not depend on Kind's declaration order.
static const struct { Kind kind; const char* name; } plantKindNames[] = {
    { Kind::LeafTissue, "LeafTissue" },
    { Kind::LeafNerve,  "LeafNerve"  },
    { Kind::Stem,       "Stem"       },
    { Kind::Root,       "Root"       },
    { Kind::Seed,       "Seed"       },
};

void GenomeSet::loadFromFile(const std::string path){
    std::ifstream f(path);
    if (!f) throw std::runtime_error("cannot open " + path);
    nlohmann::json j = nlohmann::json::parse(f, nullptr, true);
    for (const auto& entry : plantKindNames) {
        const nlohmann::json& a = j.at(entry.name);
        Genome& g = genomes[static_cast<int>(entry.kind)];
        g.lightGrowThreshold  = a.at("lightGrowThreshold");
        g.foodGrothThreshold  = a.at("foodGrothThreshold");
        g.buildCost           = a.at("buildCost");
        g.maxHealth           = a.at("maxHealth");
        g.upkeep              = a.at("upkeep");
        g.waterThroughput     = a.at("waterThroughput");
        g.foodThroughput      = a.at("foodThroughput");
        g.lightConvertionRate = a.at("lightConvertionRate");
        g.foodReserve         = a.at("foodReserve");
    }
    genomes[static_cast<int>(Kind::Air)] = Genome();
    genomes[static_cast<int>(Kind::Rock)] = Genome();
    genomes[static_cast<int>(Kind::Water)] = Genome();
}

// Writes to exactly `path`, overwriting. Callers that want a history of files
// pick distinct names themselves.
void GenomeSet::saveToFile(std::string path){
    static int id = 0;
    std::ofstream o(path+"-"+std::to_string(id)+".json");
    if (!o) throw std::runtime_error("cannot open " + path);
    nlohmann::json j;
    for (const auto& entry : plantKindNames) {
        const Genome& g = genomes[static_cast<int>(entry.kind)];
        nlohmann::json& a = j[entry.name];
        a["lightGrowThreshold"]  = g.lightGrowThreshold;
        a["foodGrothThreshold"]  = g.foodGrothThreshold;
        a["buildCost"]           = g.buildCost;
        a["maxHealth"]           = g.maxHealth;
        a["upkeep"]              = g.upkeep;
        a["waterThroughput"]     = g.waterThroughput;
        a["foodThroughput"]      = g.foodThroughput;
        a["lightConvertionRate"] = g.lightConvertionRate;
        a["foodReserve"]         = g.foodReserve;
    }
    o << j.dump(2) << '\n';
}
GenomeSet::GenomeSet(std::string path){
    loadFromFile(path);
}

void DeadCell::update(World* world, int x, int y){
    age++;
    if (age >= maxAge){
        if (decayKind == Kind::Water) {
            world->setCellAt(x,y, new Water(maxAge));
        }else{
            world->setCellAt(x,y, new Cell(decayKind));
        }
    }
}