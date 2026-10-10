# Plant cells

## Cell types

```
Cell                        kind only. Air is a plain Cell(Kind::Air)
├── Rock                    static, holds soil moisture
├── Water                   a falling drop
├── DeadCell                decays into Air (or Rock) after a delay
├── Seed                    falls, then sprouts into a Stem
└── PlantCell               has food, water, health, orderClass, GenomeSet
    ├── Root
    ├── Stem
    ├── LeafNerve
    └── LeafTissue
```

Each `PlantCell` carries its **own copy** of the plant's `GenomeSet`, with one
`Genome` per kind. A cell looks up its own parameters with `genomes[kind]`, and
looks up the parameters of a kind it might build with `genomes[otherKind]`.

## Life cycle

1. **Seed.** It starts in the top row with 9000 food and loses 1 food per tick.
   It falls through air. If it lands on rock with moisture ≥ 10000, it becomes a
   `Stem` that keeps the seed's remaining food and has `orderClass` 0. If the
   food runs out first, it dies.
2. **Growth.** Stems, roots and leaf nerves try to grow every tick (see below).
3. **Death.** A plant cell's `food` drops by its genome's `upkeep` every tick.
   When food goes negative, the cell becomes a `DeadCell`.
4. **Decay.** A `DeadCell` waits `maxHealth × 1000` ticks, then turns into air.
   A dead root turns into rock instead, so the ground stays intact.

`health` is set to `maxHealth`, but nothing reduces it yet. Right now `maxHealth`
only sets how long a dead cell takes to decay.

## What each cell does per tick

| Cell | Upkeep | Special | Grows | Transports |
|---|---|---|---|---|
| Root | yes | Takes up to `waterThroughput` moisture from the soil at its own position | yes | yes |
| Stem | yes | | yes | yes |
| LeafNerve | yes | | yes, only when its water is ≥ 500 | yes |
| LeafTissue | yes | Photosynthesis: turns water into food | no | yes |

**Photosynthesis.** Each tick a leaf tissue cell converts
`min(water, lightConvertionRate) × light / 65535` units of water into the same
amount of food.

## Growth rules

A cell can only grow when `food ≥ foodGrothThreshold` (its own genome). It
checks its four direct neighbours and lists the ones it could build into:

| Grower | Target is Air | Target is wet Rock (≥ 10000) |
|---|---|---|
| Stem | `LeafNerve` if light ≥ LeafNerve's `lightGrowThreshold`, else `Stem` | `Root` |
| Root | `Stem` if light ≥ Stem's `lightGrowThreshold` | `Root` |
| LeafNerve | `LeafTissue` if light ≤ LeafTissue's `lightGrowThreshold`, else `LeafNerve` | — |

A candidate is skipped when:

- the grower can't pay for it: it needs `food − upkeep ≥ buildCost` of the new
  kind. A root also keeps its own `foodReserve` back.
- crowding: the target already has 3 or more cells of the same kind among its 8
  neighbours (4 for leaf tissue). See `PlantCell::isAllowedToGrow`.

One candidate is picked at random, its `buildCost` is taken from the grower's
food, and the new cell is placed.

## orderClass and sap transport

Every plant cell has an `orderClass`. A cell grown upward gets the parent's
value + 1, a cell grown downward gets − 1, and a cell grown sideways gets the
same value. So `orderClass` is roughly the height in the plant, measured from
where the seed sprouted.

In `PlantCell::transport` each cell sends water and food to its four direct
plant neighbours. Sap moves **down its own gradient**, from the fuller cell to
the emptier one. `orderClass` only sets how strongly it moves in each direction:

| Direction | Share of the gap that moves |
|---|---|
| Favoured (water → higher order, food → lower order) | gap / 2 |
| Same order | gap / 4 |
| Against the bias | gap / 8 |

Each transfer is also limited by:

- the cell's per-tick `waterThroughput` / `foodThroughput`, which is a budget
  for the whole cell, not per neighbour
- `gap / 2`, so the two cells never overshoot past equal
- the reserves the cell keeps for itself (`plantWaterReserve`,
  `plantFoodReserve`, both 20)
- the receiving cell's room under `plantStoreCap` (65535)

In practice water rises from the roots to the leaves and food sinks from the
leaves to the roots, but no cell acts as a bottomless sink.
