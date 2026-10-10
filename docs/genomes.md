# Genomes

A `GenomeSet` holds one `Genome` per `Kind`. Only the plant kinds and `Seed`
mean anything. The `Rock`, `Water` and `Air` rows exist so that `genomes[kind]`
works for every kind.

## Fields

| Field | Used by | Meaning |
|---|---|---|
| `lightGrowThreshold` | the kind being built | Light level that decides which kind gets built into air (see [plants](plants.md#growth-rules)) |
| `foodGrothThreshold` | the grower | Minimum food before the cell tries to grow at all |
| `buildCost` | the kind being built | Food a grower pays to build this kind. **Recomputed from the formula below**, so the value in the file is ignored |
| `maxHealth` | dead cell | Decay delay is `maxHealth × 1000` ticks |
| `upkeep` | every plant cell | Food burned per tick |
| `waterThroughput` | transport, root uptake | Most water moved per tick |
| `foodThroughput` | transport | Most food moved per tick |
| `lightConvertionRate` | LeafTissue | Most water converted to food per tick at full light |
| `foodReserve` | Root | Food a root keeps for itself when it grows |

The field names (including the spelling `Groth` and `Convertion`) are also the
JSON keys, so renaming one breaks existing genome files.

## JSON format

```json
{
  "LeafTissue": { "lightGrowThreshold": 40000, "foodGrothThreshold": 300, "buildCost": 100,
                  "maxHealth": 5, "upkeep": 1, "waterThroughput": 100, "foodThroughput": 100,
                  "lightConvertionRate": 50, "foodReserve": 200 },
  "LeafNerve":  { ... },
  "Stem":       { ... },
  "Root":       { ... },
  "Seed":       { ... }
}
```

All five top-level keys and all nine fields are required. A missing one throws
when the file is loaded. Extra keys are ignored. `genomes.json` (the founder
genome) and `genome-tuned.json` in the repo root are examples.

- **Load:** `verticalForest --genome genomes.json`
- **Save:** `GenomeSet::saveToFile("name")` writes `name-N.json`, where N counts
  up within the process. Each game run writes its starting genome to
  `genomes-0.json`.

## Copying and mutation

`Genome(const Genome*, bool mutate)` copies a genome. Every plant cell and seed
is built this way:

- `PlantCell` copies its parent's set **without** mutation.
- `Seed` copies **with** mutation, so every seed gives rise to a slightly
  different plant.

When mutating, a field is nudged by a random amount in `[-span, +span)`:

| Field | Span | Only mutated when the value is above |
|---|---|---|
| `foodThroughput`, `waterThroughput`, `maxHealth`, `foodGrothThreshold`, `lightGrowThreshold`, `lightConvertionRate` | 20 | 20 |
| `upkeep` | 5 | 5 |
| `foodReserve` | never mutated | |

The threshold keeps a nudge from wrapping a small unsigned value around below
zero.

## Build cost

Every copy recomputes `buildCost` from the other fields:

```
buildCost = ( lightConvertionRate × 10
            + (65535 − upkeep)    × 5
            + lightGrowThreshold  × 1
            + foodThroughput      × 3
            + waterThroughput     × 2
            + maxHealth           × 5 ) / 512
```

The weights are the `*_WEIGHT` macros in `cell.cpp`. More capable tissue (higher
throughput, conversion or health, lower upkeep) costs more to build. The upkeep
term dominates: it alone adds about 640 to the cost of every kind.
