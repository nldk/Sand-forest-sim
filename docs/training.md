# Training

```sh
./build-release/verticalForest train
./build-release/verticalForest --genome trained.json
```

This requires `INCLUDE_TRAINING` (on by default, see [building](building.md)).

## How it works

`Trainer::train()` is a simple hill climber. Each run is split into cycles:

1. **Spawn.** `PARALLEL_WORLDS` (10) worlds each run on their own thread. Each
   world gets a fresh ground (`createWorld(height - 20)`) and one seed made from
   the current best genome. The `Seed` constructor mutates it, so every world
   tests a different variant.
2. **Run.** A world runs until no living cells are left or until
   `MAX_TRAIN_TICKS` (100 000) ticks have passed.
3. **Score.** The world's fitness is computed as described below.
4. **Select.** If the best world in this cycle beats the best score so far, its
   mutated genome becomes the new parent and is saved to `trained.json` right
   away. A run you interrupt still leaves its best result behind.

This repeats for `TRAIN_CYCLES` (500) cycles. The constants are at the top of
`trainer.cpp` and in `trainer.h`.

## Fitness

```
score = ticksSurvived × 1000 / peakLivingCells     (0 if peakLivingCells < 10)
```

- The score rewards how long the plant lives **per cell**, measured at its
  largest size. A plant that grows big and then dies back is still scored at
  its peak.
- `× 1000` (`FITNESS_SCALE`) keeps precision, because the division is integer.
- `MIN_PLANT_CELLS` (10) excludes the trivial winner: a seed that never grows
  survives on its starting food alone and would beat every real plant.

Living cells are seeds and the four plant kinds. `World::update` counts them at
the start of each tick.

## Starting genome

The trainer doesn't start from `genomes.json`. It starts from a set of extreme
values in `Trainer::train()`: most thresholds and costs at 65535 and most
throughputs at 0. Mutation works from there. To start from a different genome,
change those lines.

## Output

On a terminal you get a live progress bar showing the cycle, finished worlds,
total ticks and best score. With output redirected to a file, it prints one
line per cycle instead. At the end it prints the best genome. The best genome
is saved in `trained.json`.

## Determinism

Each world has its own `rng::Random`. Mutation uses a `thread_local` RNG. The
lateral moisture pass is order-independent so that the score doesn't depend on
sweep direction.
