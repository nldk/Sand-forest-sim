# verticalForest — profiling findings and optimisation tasks

Handoff for an agent with repo access. All numbers below come from a `perf record -g -F 999`
capture of the **release build** (`build-release/verticalForest`), exported via
`perf script -F +pid`. A separate debug-build capture is referenced for comparison.

- Release capture: 64,174 samples, 224.2 G cycles, 65.66 s wall, ~3.4 GHz sustained.
- **Single-threaded**: 99.98% of cycles in one thread. Rendering, SDL, GL, Wayland and
  the driver together account for ~0.2%. This program is entirely simulation-bound.

Distinguish carefully below between **measured** (from the profile) and **hypothesis**
(needs source inspection to confirm). Do not act on a hypothesis without checking it first.

---

## 0. Blocker: the release build has no frame pointers

**Measured.** In the release capture, 17.7% of cycles have *no call stack at all* and
61.8% are depth-1. Only 0.9% of cycles have a stack deeper than three frames. The debug
capture unwound cleanly to `_start` on every sample.

Cause: release is compiled without `-fno-omit-frame-pointer`, so `perf --call-graph=fp`
has nothing to walk.

Consequence: **leaf/self attribution is still correct** (the sampled IP is always right),
but all inclusive/caller attribution in the release profile is unusable, and 17.7% of
runtime is unattributed to anything.

**Task:** add `-fno-omit-frame-pointer` to the release flags (keep `-O2`/`-O3` and `-g`).
Cost is one general-purpose register and no measurable runtime. This is a prerequisite for
every measurement task below.

```cmake
# CMakeLists.txt, release config
add_compile_options(-fno-omit-frame-pointer)
```

---

## 1. Self-time breakdown (release vs debug)

| Symbol | debug self | release self |
|---|---|---|
| `World::disperseMoisture()` | 41.8% (+21.1% in its lambda) | **60.5%** |
| *(unattributed, no stack)* | — | 17.7% |
| `World::update()` | 14.5% | 11.9% |
| `Rock::update(World*,int,int)` | 0.09% | **6.0%** |
| `Water::update(World*,int,int)` | 0.94% | 1.4% |
| `World::computeLight()` | 10.3% | 0.54% |
| `World::getCellAt(int,int)` | 9.2% | *inlined away* |
| everything else | — | <0.3% each |

### Already solved — do not spend time here

`getCellAt` and the `disperseMoisture` lambda both inlined completely at `-O2`.
`computeLight` fell from 10.3% to 0.54% — a ~20x drop — meaning it was almost entirely
call overhead and bounds checks the optimizer could see through. **There is nothing left
to win in `computeLight` or `getCellAt`.** Any advice to hand-inline or hoist these is
stale; it applied to the debug build only.

---

## 2. `World::disperseMoisture()` — 60% of runtime

**Measured.** Self time 60.5%, concentrated far more tightly than a normal function body:

| offset | % of total runtime |
|---|---|
| `+0x348` | 14.08% |
| `+0x3bc` | 9.20% |
| `+0x350` | 8.85% |
| `+0x3af` | 5.38% |
| `+0x3b4` | 2.46% |
| `+0x355` | 2.10% |
| `+0x34c` | 1.35% |
| `+0x95` / `+0x98` | 4.88% combined |

So ~43.4% of *total program runtime* sits in roughly 20 bytes of machine code at
`+0x348`–`+0x3bc`, plus a smaller cluster at `+0x95`. Function spans `0xa`–`0x488`.
This is one inner loop and it is the whole program.

**First action is a measurement, not an edit.** Two very different causes produce this
shape, and they have opposite fixes:

```
perf stat -d -r 5 ./build-release/verticalForest --ticks 10000
perf annotate --stdio 'World::disperseMoisture()'
```

- **Low IPC (<1.0) with high L1-dcache miss rate** → memory-bound. Fix is data layout:
  pull moisture into its own contiguous `float` (or `uint16_t`) grid so the loop streams
  linearly instead of striding across whole `Cell` objects and dragging in fields it never
  reads. Double-buffer it (read from grid A, write to grid B, swap) rather than updating
  in place.
- **Reasonable IPC** → arithmetic or branch-bound. `perf annotate` will name the exact
  instructions at `+0x348`–`+0x3bc`. Look for an integer/FP division, a `sqrt`, or a
  data-dependent branch the predictor can't learn. Division in an inner loop is usually
  replaceable with a reciprocal multiply or a shift if the divisor is a constant or a
  power of two.

**Deferred:** once the loop is understood, this is the obvious parallelisation target.
Moisture dispersal over a grid usually splits into horizontal row bands with a
double-buffer and no locking. The program currently uses one core. Do not attempt this
before the single-thread loop is fixed — parallelising a memory-bound loop mostly
multiplies the memory traffic.

---

## 3. Virtual dispatch over inert cells — ~18% of runtime

**Measured.** Two adjacent findings that are the same problem:

```
Rock::update(World*,int,int)   self=6.00%   offsets 0x0..0x0    distinct=1
World::update()               self=11.88%  offsets 0x42..0x81  distinct=14
   +0x65  2.95%
   +0x6d  5.94%
   +0x70  2.71%
```

Every single sample in `Rock::update` lands on **one instruction — the function entry**.
Compare `Water::update`, which shows 63 distinct offsets spread over `0x0..0x23f`, i.e. a
function actually executing a body. A do-nothing function compiles to a bare `ret`, so
there is exactly one instruction to sample.

**Interpretation:** on the `cycles` event the sampled IP skids forward to a retiring
instruction, so the pipeline cost of a mispredicted indirect branch is charged to the
*branch target*. `Rock::update+0x0` is where the vtable dispatch bill lands. The three
hot instructions in `World::update` are consistent with load `Cell*` → load vptr →
`call [rax]`: a pointer chase followed by an indirect branch whose target changes with
every cell type.

This was invisible in the debug build because `getCellAt` and un-inlined `computeLight`
were burning enough time around it to hide it. Note it is **not** a relative-share
artifact: absolute cycles for `Rock::update` went *up* roughly 15–38x depending on how the
two runs are normalised, not down.

**Task:** avoid making the call at all for cells with no behaviour.

- Store a small type tag (`uint8_t`) in a parallel array indexed the same way as the grid.
  Check the tag before touching the `Cell` object. Rock is presumably most of the terrain,
  so this deletes both the indirect branch *and* the cache line fetched per rock only to
  discover there is nothing to do.
- Better if the changing fraction per tick is small: maintain an active-cell list and
  iterate only that.
- If the grid is `std::vector<Cell*>` rather than `std::vector<Cell>`, that is an extra
  pointer chase per cell on top of everything above — worth flattening while in here.

**Verify the symbol label first (hypothesis).** If several cell types have empty `update`
overrides and the link uses identical code folding, they all fold to one `ret` and the
linker keeps a single symbol — meaning `Rock::update` may be absorbing dispatch cost for
*every* inert cell type, not just rock:

```
nm --defined-only -S build-release/verticalForest | grep -i update
readelf -p .comment build-release/verticalForest
```

A reported size of 1 for `Rock::update` confirms it. This doesn't change the fix, only
where the calls are coming from.

---

## 4. Heap churn — small, worth a look after the above

**Measured.** Now visible above the noise floor once the large costs shrank:
`Water::~Water()` 0.94% inclusive, `Cell::~Cell()` 0.21%, plus `operator new`,
`__libc_malloc`, `__libc_calloc`, `checked_request2size` at ~0.01% each.

**Hypothesis:** cells are heap-allocated and destroyed during the update loop rather than
mutated in place. Confirm with:

```
heaptrack ./build-release/verticalForest
heaptrack_gui heaptrack.verticalForest.*.zst
```

Look specifically at the *temporary allocations* count — allocations freed almost
immediately are the signature of per-tick churn. This interacts with task 3: a flat
`std::vector<Cell>` with type tags removes the allocations and the pointer chase together.

---

## 5. Benchmarking methodology

The two captures could not be compared by cycle totals because the runs had different
durations and different tick counts. For any before/after comparison, run a **fixed tick
count** and time that, rather than letting each run go for a wall-clock interval:

```
perf stat -r 5 ./build-release/verticalForest --ticks 10000
```

Add a headless/`--ticks N` mode if one doesn't exist — it makes every measurement below
reproducible and takes the window system out of the picture entirely.

For differential flame graphs across a change:

```
perf record -g -F 999 ./build-release/verticalForest --ticks 10000
perf script -F +pid > after.perf
# FlameGraph/stackcollapse-perf.pl on both, then:
FlameGraph/difffolded.pl before.folded after.folded | FlameGraph/flamegraph.pl > diff.svg
```

---

## Priority order

1. **Add `-fno-omit-frame-pointer` to release.** Prerequisite for everything else.
2. **Add a fixed-tick benchmark mode.** Prerequisite for verifying anything else.
3. **Run `perf stat -d` and `perf annotate` on `disperseMoisture`.** Decide memory-bound vs
   compute-bound before writing any code. This is 60% of runtime.
4. **Fix `disperseMoisture`** per whatever step 3 says.
5. **Remove virtual dispatch for inert cells** (~18%).
6. **`heaptrack` for allocation churn**, if steps 4–5 leave it visible.
7. **Parallelise `disperseMoisture`** — last, and only after it's single-thread-efficient.

Re-profile after each step. The profile shape changed substantially between debug and
release, and it will change again after step 4; do not carry these percentages forward as
if they're still valid.
