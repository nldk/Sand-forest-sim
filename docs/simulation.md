# Simulation

## The world

`World` is a grid of `Cell*` with three parallel per-cell fields:

| Field | Type | Meaning |
|---|---|---|
| `cells` | `Cell*` | The occupant: air, rock, water, a plant cell, a seed or a dead cell |
| `light` | `uint16_t` | Light reaching this cell, 0–65535, recomputed every tick |
| `moisture` | `uint16_t` | Water held in this cell, capped by its kind's capacity |

The grid is `SCREEN_WIDTH / 8` × `SCREEN_HEIGHT / 8`, which is 240 × 135. Row 0
is the top. `createWorld(airY)` fills rows `0..airY-1` with air and the rest with
rock. The game uses `airY = height - 5`, so the ground is 5 rows deep. The
trainer uses `height - 20`.

Coordinates are flattened as `x + y * width`. Use `getCellAt` and `setCellAt`.
`setCellAt` deletes the cell it replaces by default. `swap` moves two cells
without deleting either.

> A cell that calls `setCellAt` on its own position deletes itself. Return
> straight after that call and don't touch any members (see `DeadCell::update`).

## Tick order

`World::update()` runs, in this order:

1. `rain()`: may spawn water drops in the top row, and flips the rain state on schedule
2. `computeLight()`: recomputes the whole light field
3. `disperseMoisture()`: moves soil moisture by gravity, then sideways
4. The cell update: each cell's `update(world, x, y)` runs, sweeping
   **bottom-to-top, left-to-right**

The bottom-up sweep keeps falling cells (seeds, water) at one row per tick. A
cell that moves down lands in a row the sweep has already passed, so it doesn't
update twice in the same tick. A cell kind that moves **up** would update twice
and would also be counted twice by the trainer.

## Light

Each column starts at 65535 at the top. Going down, every cell dims the light
for the cells below it:

| Cell | Effect on light below |
|---|---|
| Air | −1 |
| Leaf tissue | ×0.70 |
| Leaf nerve | ×0.65 |
| Water | ×0.75 |
| Anything else | blocks it (0) |

Light only travels straight down. Nothing scatters sideways.

## Rain

- Rain switches on and off on its own. Each state lasts a random 1000–4999 ticks.
- While it rains, every other tick spawns 1 to `width / 20` drops (`Water(5000)`)
  at random x in the top row.
- `desert` turns rain off. `flood` (debug only) spawns a full row of
  `Water(1000)` every tick.

### Water cells

Every tick a water drop does the first of these that applies:

1. Falls into air directly below.
2. Pours water into a water cell below, up to its capacity, then keeps going.
3. Slides diagonally down-right, then down-left, into air.
4. Soaks into the cell below (`absorb`). At most `permeability * 8` units soak in
   per tick, and never more than that cell has room for. Saturated ground makes
   water pool.
5. Evaporates into air above it (`evaporate`). Up to `waterEvaporation` (50)
   units per tick, scaled by the light at the drop.
6. Turns into air once it is empty.

## Moisture

Each cell kind has three moisture properties (`moistureProps` in `world.h`). The
table rows **must stay in `Kind` declaration order**.

| Kind | Capacity | Permeability (/255) | Retention |
|---|---|---|---|
| LeafTissue | 2000 | 100 | 800 |
| LeafNerve | 2000 | 120 | 800 |
| Stem | 4000 | 80 | 1500 |
| Root | 4000 | 200 | 2000 |
| Seed | 1000 | 20 | 400 |
| Rock | 20000 | 60 | 8000 |
| Water | 65535 | 255 | 0 |
| Air | 200 | 255 | 150 |
| DeadCell | 2000 | 100 | 100 |

- **Capacity** is the most moisture the cell can hold.
- **Permeability** is how easily moisture flows *into* the cell.
- **Retention** is moisture the cell keeps against gravity. Only the amount
  above it drains, so topsoil stays damp instead of everything sinking to the
  bottom.

`disperseMoisture()` runs two phases:

1. **Gravity, top-down.** Moisture above retention flows into the cell below,
   scaled by that cell's permeability and limited by its free room. Because the
   sweep runs top-down, rain can drain through a whole column in a single tick.
2. **Lateral equalisation.** This runs `moistureSpreadPasses` times (default 2).
   Each horizontal pair moves part of the difference between them
   (`gap / moistureSpreadDivisor`, scaled by permeability, never more than
   `gap / 2`). Transfers go into the `moistureDelta` buffer first and are
   applied afterwards, so the result doesn't depend on sweep direction. The
   transfers also take inflow already scheduled for this tick into account, so
   nothing gets clamped away and lost.

Roots draw water from `moisture[]` at their own position. A seed only sprouts on
rock with moisture ≥ `rootMoistureMinimum` (10000), and roots only grow into
rock that meets the same threshold.

## Rendering

`World::render` writes one ARGB pixel per cell into `screen`, and `PixelWindow`
scales it to the window at a whole-number zoom. The L key shows the light field
in greyscale. The M key tints each cell by how full its moisture is relative to
its capacity.

## Known quirks

- `Water::update` checks `y - 1 > 0`, so a drop in row 1 never tries to
  evaporate.
