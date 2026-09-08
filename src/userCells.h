#pragma once
#include "cell.h"
#include <cstdint>
#include <string>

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

class PythonExecutor{
    
};