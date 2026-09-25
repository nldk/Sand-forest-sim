#pragma once
#include "cell.h"
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>

std::vector FunctionSymbols = {"root","stem","leafTisue","leafNerve"};

enum class ExecutorLanguage{
    Python
};
struct CellInfos{
    Kind kind[9];
    uint16_t moistute[9];
    uint16_t light[9];
};
struct BuildCell{
    uint8_t x,y;
    Kind kind;
};
class Executor{
    ExecutorLanguage language;
    virtual bool setup(std::string path);
    virtual BuildCell update(CellInfos cellinfos);
};

class PythonExecutor : Executor{
    
};

class DllExecutor : Executor{
    std::unordered_map<std::string, std::function<BuildCell(CellInfos)>> functions;
    void* dll = nullptr;
    bool setup(std::string path) override;

};