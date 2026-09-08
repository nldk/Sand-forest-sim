#pragma once

// debug.h first: it defines DEBUG, and DEBUG gates member variables inside the
// class bodies below and in world.h. Anything testing it must see it already set.
#include "debug.h"

#include <cstdint>
#include <iosfwd>
#include <string>

#include "rng.hpp"

class World;
#define amountOfKinds 8
enum class Kind{
    LeafTissue,
    LeafNerve,
    Stem,
    Root,
    Seed,
    Rock,
    Water,
    Air,
    DeadCell,
};
struct Cell{
    public:
    Kind kind;
    Cell(Kind kind){
        this->kind = kind;
    }
    Cell() = default;
    virtual ~Cell() = default;
    virtual void update(World* world,int x, int y);
};
struct Genome{
    uint16_t lightGrowThreshold;
    uint32_t foodGrothThreshold;
    uint32_t buildCost;
    uint32_t maxHealth;
    uint16_t upkeep;
    uint32_t waterThroughput;
    uint32_t foodThroughput;
    uint16_t lightConvertionRate = 0;
    uint32_t foodReserve;
    Genome()=default;
    Genome(uint16_t lightGrowThreshold,uint32_t foodGrothThreshold,uint32_t buildCost, uint32_t maxHealth, uint16_t upkeep, uint32_t waterThroughput, uint32_t foodThroughput,uint32_t foodReserve, uint16_t lightConvertionRate = 0):lightGrowThreshold(lightGrowThreshold),foodGrothThreshold(foodGrothThreshold),buildCost(buildCost),maxHealth(maxHealth),upkeep(upkeep),waterThroughput(waterThroughput),foodThroughput(foodThroughput),lightConvertionRate(lightConvertionRate),foodReserve(foodReserve){};
    Genome(const Genome* genome, bool mutate);
    void loadFromFile(std::string path);
    void saveToFile(std::string path);
};

std::ostream& operator<<(std::ostream& os, const Genome& g);

class GenomeSet{
    Genome genomes[amountOfKinds];
    public:
    GenomeSet() = default;

    GenomeSet(const GenomeSet& other, bool mutate);
    GenomeSet(const std::string path);
    std::string saveToFile(std::string path);
    void loadFromFile(std::string path);

    Genome& operator[](Kind kind){ return genomes[static_cast<int>(kind)]; }
    const Genome& operator[](Kind kind) const { return genomes[static_cast<int>(kind)]; }
    Genome& operator[](int index){ return genomes[index]; }
    const Genome& operator[](int index) const { return genomes[index]; }

};



const int plantStoreCap = 65535;

const int plantFoodReserve = 20;
const int plantWaterReserve = 20;

const int plantFlowDivisor = 4;

const uint16_t rootMoistureMinimum = 10000;


struct PlantCell : Cell{
    public:
    long long orderClass = 0;
    int food = 0;
    int water = 0;
    int health;
    GenomeSet genomes;
    PlantCell(Kind kind, uint32_t orderClass, const GenomeSet& genomes)
        :orderClass(orderClass), genomes(genomes, false){
        this->kind = kind;
        
        this->health = static_cast<int>(this->genomes[kind].maxHealth);
    }

    void transport(World* world, int x, int y);
    bool isAllowedToGrow(World* world, int x, int y, Kind kind, uint8_t maxNabours);
};

struct LeafTissue : PlantCell{
    public:
    const int lightConvertionRate;
    LeafTissue(int lightConvertionRate, uint32_t orderClass, const GenomeSet& genomes)
        :PlantCell(Kind::LeafTissue, orderClass, genomes),
         lightConvertionRate(lightConvertionRate){}
    void update(World* world,int x ,int y) override;
};
struct LeafNerve : PlantCell{
    public:
    LeafNerve(uint32_t orderClass, const GenomeSet& genomes)
        :PlantCell(Kind::LeafNerve, orderClass, genomes){}
    void update(World* world,int x ,int y) override;
    bool tryGrow(World* world, int x, int y);
};
struct Stem : PlantCell{
    public:
    Stem(uint32_t orderClass, const GenomeSet& genomes)
        :PlantCell(Kind::Stem, orderClass, genomes){}

    Stem(int food, int water, uint32_t orderClass, const GenomeSet& genomes)
        :PlantCell(Kind::Stem, orderClass, genomes){
        this->food = food;
        this->water = water;
    }
    void update(World* world,int x ,int y) override;
    bool tryGrow(World* world, int x, int y);
};
struct Root : PlantCell{
    public:
    Root(uint32_t orderClass, const GenomeSet& genomes)
        :PlantCell(Kind::Root, orderClass, genomes){}
    void update(World* world,int x ,int y) override;
    bool tryGrow(World* world, int x, int y);
};
struct Seed : Cell{
    public:
    int food = 9000;
    int health = 3;
    const int buildCost;
    GenomeSet genomes;
    Seed(int buildCost, const GenomeSet& genomes)
        :buildCost(buildCost), genomes(genomes, true){
        this->kind = Kind::Seed;
    };
    void update(World* world,int x ,int y) override;
};
struct Rock : Cell{
    public:
    Rock(int food,int hardness,int water):food(food),hardness(hardness),water(water){
        this->kind = Kind::Rock;
    };
    int food;
    int hardness;
    int water;
    void update(World* world,int x ,int y) override;
};
struct Water : Cell{
    public:
    uint16_t water;
    Water(int water):water(water){
        this->kind = Kind::Water;
    };
    void update(World* world,int x ,int y) override;
};
struct DeadCell : Cell{
    uint32_t age = 0;
    uint32_t maxAge;
    Kind decayKind = Kind::Air;
    DeadCell() = default;
    DeadCell(uint32_t maxHealth,Kind decayKind = Kind::Air){
        maxAge = maxHealth*1000;
        kind = Kind::DeadCell;
        this->decayKind = decayKind;
    }
    void update(World* world, int x, int y) override;
};