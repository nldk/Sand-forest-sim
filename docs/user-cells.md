# User cells (work in progress)

> **Status:** not built yet. `src/userCells.cpp` is not in `add_executable` in
> `CMakeLists.txt`, and nothing calls the executors yet. This page describes the
> design as it currently stands in `src/userCells.h`.

The goal is to let users write the growth logic of plant cells themselves, in a
shared library (or later in Python), instead of using the built-in rules.

## Contract

A plugin exports one function per plant cell type. Each function receives the
cell's 3 × 3 neighbourhood and returns what to build:

```cpp
struct CellInfos {
    Kind     kind[9];      // 3x3 neighbourhood around the cell
    uint16_t moistute[9];  // soil moisture per neighbour
    uint16_t light[9];     // light per neighbour
};

struct BuildCell {
    uint8_t x, y;          // where to build, within the 3x3
    Kind    kind;          // what to build
};

BuildCell root(CellInfos);
BuildCell stem(CellInfos);
BuildCell leafTisue(CellInfos);
BuildCell leafNerve(CellInfos);
```

The symbol names come from `FunctionSymbols` and are spelled exactly as above,
including `leafTisue`. A plugin doesn't have to export all four. `DllExecutor`
skips the ones it can't find.

Still undecided: the index order of the 9 entries (row-major from the top-left
is the obvious choice), and how "build nothing" is expressed.

## Writing a plugin (planned)

```cpp
// myplant.cpp
#include "userCells.h"

extern "C" BuildCell stem(CellInfos info) {
    // grow straight up if there is air
    if (info.kind[1] == Kind::Air) return { 1, 0, Kind::Stem };
    return { 1, 1, Kind::Stem };   // own position
}
```

```sh
g++ -std=c++17 -shared -fPIC -Isrc myplant.cpp -o libmyplant.so
```

The functions must be `extern "C"`. Otherwise C++ name mangling hides them from
`dlsym`.

## Executors

| Class | Status |
|---|---|
| `DllExecutor` | `setup(path)` opens the library with `dlopen` and collects the exported functions |
| `PythonExecutor` | Empty stub |

## Open issues before this can be enabled

- Add `src/userCells.cpp` to the build and link `${CMAKE_DL_LIBS}`. On Windows,
  `dlopen` needs a `LoadLibrary` equivalent.
- `FunctionSymbols` is defined in the header without `inline`. That is a
  multiple-definition link error as soon as more than one `.cpp` includes it.
- `Executor`'s members are private and `update` has no definition. The class
  needs `public:` and pure virtual (`= 0`) methods.
- Nothing yet connects plant cells to an executor.
