#include "userCells.h"
#include <dlfcn.h>
bool DllExecutor::setup(std::string path){
    dll = dlopen(path.c_str(),RTLD_NOW);
    if (!dll) {
        std::fprintf(stderr, "%s\n", dlerror()); return false;
    }
    dlerror();
    using build_t = BuildCell (*)(CellInfos);
    for (auto symbol : FunctionSymbols){
        dlerror();
        std::function<BuildCell(CellInfos)> f = reinterpret_cast<build_t>(dlsym(dll, symbol));
        if (dlerror()) {
            continue;
        }
        functions.insert({symbol,f});
    }
    return true;
}