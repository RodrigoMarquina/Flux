# Decisions

A running log of the architectural decisions in FLUX: what was chosen, what was rejected, and why.
Newest decisions go at the bottom. A decision is only reversed by a new entry that says so — old
entries are never edited to look like they were always right.

---

## D1 — Voxel data is Structure of Arrays

*2026-10-30 · Phase 3*

Each chunk stores one contiguous array per field (`material[]`, `energy[]`, ...) instead of one
array of voxel structs.

**Why.** The CPU fetches memory in 64-byte cache lines. A simulation pass touches only a few fields.
With AoS, a 16-byte voxel where the heat pass needs 6 bytes wastes 62.5% of every line loaded. With
SoA, a line of `energy` holds 16 values, all of them used. Adding a new field to the voxel costs the
existing passes nothing, because they never load it.

SoA also removes struct padding. A struct of `uint8_t, uint32_t, uint8_t` is 12 bytes in memory
(8 if reordered) because the compiler aligns the 4-byte member to a multiple of 4. A single-type
array has no padding.

**Accepted cost.** An operation that needs every field of one voxel (a phase change) touches one
cache line per field instead of one in total. These events are rare; sweeps are constant.

**Rejected.** AoS — wins only for per-voxel operations that touch all fields, which are the rare
case here.

---

## D2 — The stored quantity is energy, not temperature

*2026-10-30 · Phase 3*

Each voxel stores its thermal energy. Temperature is derived from energy and material properties.

**Why.** During a phase change, energy goes in while temperature stays flat (latent heat). A voxel
at copper's melting point could be 0% or 99% melted; temperature alone cannot tell which, so storing
it loses information. Energy does not.

**Type: `uint32_t`, integer.** Floats have ~24 bits of precision; adding a small transfer to a large
value rounds it away, so the receiver gains less than the sender lost and energy disappears. That
breaks the conservation invariant (EnergyEconomy §9). Integers are exact.

Unsigned because thermal energy is measured from absolute zero and never goes below it. Signed
overflow is undefined behaviour; unsigned wraps, which is defined but still a bug if it happens.

**Unit.** Chosen relative to voxel size so the hottest plausible voxel uses a small fraction of the
range. Reference estimate: a 10 cm iron voxel (~7.9 kg) at 2000 K holds about 9 MJ. At 1 unit = 1 J
that is ~0.2% of `uint32_t`'s ~4.3 billion. Smaller voxels → smaller unit (1 cm voxels → 1 mJ).

**Rejected.** Storing temperature (loses latent heat). Float energy (breaks conservation).

---

## D3 — Energy transfer rule

*2026-10-30 · Phase 3*

1. Compute one integer flow per pair of neighbours.
2. Limit it to what the sender has.
3. Subtract it from one, add the same number to the other.

**Why.** Conservation is exact only if every transfer moves one integer from one place to another.
Computing each voxel's new value independently (e.g. averaging neighbours) drops division remainders
and leaks energy.

**Rejected.** Clamping at zero or at a maximum — clamping always creates or destroys energy. The
maximum is avoided by choosing the unit (D2), not by a cap.

**Known limitation.** Integer truncation means very small differences produce zero flow, so
neighbours never fully equalise. Accepted for now.

---

## D4 — Bonds are a bitmask, each voxel owns its positive directions

*2026-10-30 · Phase 3*

**Revised by D29:** one byte of health per bond replaces the bitmask. Ownership stays as described here.

`connections` is a `uint8_t` bitmask. Each voxel owns only its +x, +y, +z bonds; the −x bond of a
voxel is read from its −x neighbour's +x bit.

**Why.** Adjacency is free — it is geometry, implied by the grid index. What must be stored is
whether the bond between two adjacent voxels is intact, since two voxels can touch without being
bonded (after a fracture). Storing each bond once means it has exactly one owner: no two copies to
keep in sync, and no two threads writing the same bond.

A "part" (a rock, a tool) needs no object: it is a connected group of bonded voxels, and emerges.

**Rejected.** Storing both sides (redundant, can disagree, races across chunk boundaries). Pointers
or linked structures between voxels (each hop is a cache miss).

**Open.** Bonds on a chunk's positive edge point into the neighbouring chunk — who reads and writes
them when chunks run on separate threads.

---

## D5 — Derived, not stored

*2026-10-30 · Phase 3*

| Field | Derived from |
|---|---|
| `temperature` | energy + material properties |
| `state` | energy compared to the material's melting and boiling thresholds |
| `conductivity` | material table |

**Why.** One source of truth. A stored copy of a derived value can drift out of sync with the value
it came from. The material table is tiny, so it stays in the fastest cache and deriving is cheap.
Revisit `state` only if profiling shows the derivation is hot.

---

## D6 — Velocity is sparse, stored with the active list

*2026-10-30 · Phase 3*

**Revised by D26:** velocity is now a dense array.

Almost no voxels are moving at any moment. A 12-byte velocity vector in every voxel would be almost
entirely zeros, so velocity is stored only for active voxels, alongside the active list.

When a moving voxel stops, its kinetic energy becomes thermal energy — added to `energy` — so
motion and heat are conserved together. Kinetic energy itself is never stored.

**Rejected.** A hash map from voxel to velocity — O(1) on average, but hashing plus pointer chasing
means cache misses in a hot loop.

**Open.** Looking up a voxel's velocity by position (collisions).

---

## D7 — The active list is a flat array per chunk

*2026-10-30 · Phase 3*

Each chunk keeps a contiguous array of the indices of its active voxels. A chunk with an empty list
sleeps. A voxel is added when something disturbs it (e.g. receives energy) and removed when it
settles. A 1-bit membership flag per voxel prevents duplicates; it is cleared on removal, so the
cost scales with the active count, not the world size.

**Rejected.** A single global list (active voxels scattered across memory). Node-based containers
(linked lists, maps) — good Big-O, poor cache behaviour.

**Open.** Eviction and priority policy when the list exceeds budget (EnergyEconomy §10).

---

## D8 — Voxels are 1 cm; energy unit is 10 µJ

*2026-11-01 · Phase 3*

A voxel is a 1 cm cube. Energy stays `uint32_t`, with 1 unit = 10 µJ (max ≈ 43 kJ per voxel).

**Why 1 cm.** Phase 6 needs a stone tool shaped by physics. A hand axe cannot be knapped out of
1 m voxels. The current renderer's 1 m voxels were a placeholder.

**Why 10 µJ.** The unit must cover both extremes in the same field:

| Case | Energy | Units |
|---|---|---|
| 1 cm iron at 2000 K (~7.9 g) | ~9 kJ | ~900 million — ~4.7× headroom below the `uint32_t` max |
| 1 cm air, 1 K change (~1.2 mg) | ~1.2 mJ | ~120 — ~0.01 K resolution |

At 1 mJ, a 1 K change in air would be about one unit — too coarse to diffuse smoothly. At 1 µJ, hot
iron overflows `uint32_t`.

**Accepted cost.** At 1 cm, 1 m³ is a million voxels (6 MB at 6 bytes each). This is what the active
list and sleeping chunks exist for.

**Rejected.** `uint64_t` energy — no range worries, but half as many values per cache line in the
hottest sweep. Not needed yet.

**Open.** Vaporised iron (~70 kJ per voxel) exceeds the range. Revisit when designing the planetary
core. Sums of energy across a chunk or the world are always `uint64_t`.

---

## D9 — CPU derives temperature, GPU derives colour

*2026-11-01 · Phase 3*

Each face instance carries the voxel's temperature as a `float`. The CPU converts energy to
temperature; the shader converts temperature to a glow colour.

**Why.** Glow depends on temperature, not energy — the same energy is a very different temperature
in stone than in air, because the conversion depends on the material. Converting energy in the
shader would mean a second copy of the energy → temperature rule, which would eventually disagree
with the simulation's (D5). Physics stays in one place, on the CPU. Appearance — temperature to
colour — is the same for every material (no glow below ~800 K, then dark red → orange → yellow →
white), so it belongs in the shader, and can change without touching simulation code.

`float` rather than an integer because integer values passed from the vertex to the fragment
shader must be `flat` in GLSL; a float interpolates normally.

**Rejected.** Raw energy to the GPU (duplicates the physics). Colour computed on the CPU (appearance
mixed into simulation code; any visual change means CPU changes).

---

## D10 — Fixed simulation timestep, decoupled from frame rate

*2026-11-02 · Phase 3*

The simulation advances in fixed ticks of constant `dt`. Each frame measures the real time that
passed since the previous frame, adds it to an accumulator, and runs as many ticks as that time
covers — zero, one, or several — then draws once.

**Why.** The tick, not the frame, is the simulation's unit of time. With a variable `dt` the physics
depends on frame rate: results differ between machines and runs, and one slow frame produces one
huge, possibly unstable step. With a fixed `dt` the physics is identical everywhere and its
stability (D3: explicit diffusion) is known in advance.

**Overload.** If ticks take longer to compute than the time they represent, the accumulator would
grow forever and each frame would run more ticks than the last (the "spiral of death"). Ticks per
frame are capped; time beyond the cap is dropped. The world then runs slower than real time.
That is deliberate — it is *computation is the boundary of reality* (EnergyEconomy §10) made
literal: when the world costs more than the machine can pay, time itself slows.

**Energy check** runs after every tick, not every frame, so a conservation failure names the tick
that caused it.

**Rejected.** Variable `dt` from frame time. One tick per frame (ties simulation speed to FPS).

---

## D11 — Heat crosses chunk boundaries; ticks are two-phase at world level

*2026-11-02 · Phase 3*

D4's ownership rule extends across chunks: a voxel on a chunk's positive edge owns the pair with
the voxel at coordinate 0 of the next chunk in that direction. Each chunk keeps a persistent delta
array. A tick is: compute pass over **all** chunks, then apply pass over **all** chunks.

**Why.** Chunks are a memory layout, not a physical boundary. Skipping cross-chunk pairs made every
chunk a perfect insulator. Two phases at world level are required for the same reason as within a
chunk (D3): if one chunk applied its changes before the next computed, boundary flows would read
already-updated energies and heat would drift in the order chunks are processed.

Neighbour chunks are found by index, never by pointer — a pointer into a `std::vector` dangles
when the vector reallocates.

**Accepted cost.** A chunk's compute pass writes into a neighbour's delta array. Safe while
single-threaded; a data race once chunks run on separate threads.

**Open.** Threading the compute pass (see D4). Halo/ghost layers are the likely answer.

---

## D12 — Per-tick temperature cache

*2026-11-03 · Phase 3*

Each chunk keeps a `float temperatures[]` array, filled from energy at the start of every tick. A
tick is now three phases over all chunks: update temperatures → compute flows → apply flows.

**Why.** Each voxel's temperature was derived up to four times per tick (once as itself, up to three
times as a neighbour), each a division. Measured in a Release build, 27 000 voxels, averaged over
~16 s:

| | Temperatures + compute per tick |
|---|---|
| Before | ~0.34 ms |
| After | ~0.27 ms (~20% faster) |

Printed temperatures were identical to the uncached run; energy total unchanged.

**Not a violation of D5.** The cache is scratch data, like the delta array: rebuilt from energy every
tick and never written back. Energy remains the only source of truth. D5 forbids a *persistent*
derived copy that can drift.

**`float`, not `double`.** A `double` cache (8 bytes) would be larger than the voxel itself (6 bytes)
and double the memory the tick reads. Float precision at 300 K is ~0.00003 K — far finer than any
flow needs — and conservation is unaffected because flows remain integers.

`fillFaceRenderList` still derives temperature directly: it runs after the apply phase, when the
cache is one tick stale.

**Context.** At 1 cm voxels, 1 m³ is ~10⁶ voxels → ~10 ms per tick at this rate, most of a 16.7 ms
budget for heat alone. Per-voxel speedups like this are worth tens of percent; the active list is
worth orders of magnitude.

---

## D13 — Voxels sleep below a temperature threshold; no snapping to equilibrium

*2026-11-03 · Phase 3*

A voxel stays on the active list only while the temperature difference with at least one neighbour
is above a sleep threshold (provisionally 0.1 K). Below it, the voxel is not computed. Any small
differences that remain stay frozen in place, and the voxel resumes from them if something
disturbs it again.

**Why.** Diffusion has a long tail. For stone, α = k / (ρc) ≈ 9 × 10⁻⁷ m²/s, and the time to even
out a distance L is ~L²/α: ~2 minutes across 1 cm, ~3 hours across a 10 cm chunk. If "active" meant
"any heat still moving", a warm region would cost compute for hours, mostly on differences no player
can see. A threshold makes "only simulate what matters" a measurable rule. Sleeping moves no energy,
so conservation holds for free.

D3's integer truncation already stops flow below ~0.03 K for stone at the current `dt`. The
threshold makes that cutoff a deliberate choice instead of a rounding accident.

**Rejected.** Snapping a settled region to its average temperature. Energy can be redistributed
exactly, but heat would cross the whole region in one tick, faster than conduction allows. A large
snapped region becomes a heat teleporter.

**Open.** The threshold value (and whether it depends on the material). How voxels wake up: see D14
and D15.

---

## D14 — Active list mechanics: two lists, two flags, six directions

*2026-11-03 · Phase 3*

Each chunk keeps `active` (indices computed this tick) and `nextActive` (indices to compute next
tick), each with its own per-voxel membership flag. The compute pass iterates only `active`:

- **+x, +y, +z:** computed as before (D4: the voxel owns these pairs).
- **−x, −y, −z:** computed only if the neighbour is not in `active`. An active neighbour computes
  the pair itself; a sleeping one never would. Every pair is still computed exactly once.
- **Pair ΔT below the threshold (D13):** skipped entirely — no transfer.
- **Otherwise:** flow computed, both voxels added to `nextActive` (in their own chunks).

Apply iterates only `nextActive`: since sub-threshold pairs transfer nothing, every voxel with a
non-zero delta is in it. After apply, the lists and flags swap and the new `nextActive` is cleared
by iterating it (cost scales with the active count, D7).

**Why two lists.** Appending to a `std::vector` while iterating it can reallocate it, leaving the
loop's reference pointing at freed memory — undefined behaviour.

**Why two flags.** A voxel can be in `active` but not yet in `nextActive`; one flag cannot hold
both answers.

**Why not in apply.** Flows must all be computed from one snapshot of temperatures (D11).

**Accepted cost.** Negative directions must cross into the previous chunk, adding a second boundary
case. The neighbour's `active` flag is read in the hot loop.

---

## D15 — Changing a voxel's energy wakes it; the temperature cache refreshes only active voxels

*2026-11-04 · Phase 3*

Revises D12, which rebuilt the whole cache every tick.

- **At chunk creation:** every voxel's cached temperature is computed once, from its energy.
- **Each tick:** only the voxels in `active` are refreshed. After the swap, `active` is exactly the
  set whose energy changed in the previous tick's apply; every other voxel's energy, and therefore its
  cached temperature, is unchanged.
- **Rule:** anything that changes a voxel's energy outside the tick (the hot spot today; player
  tools and fire later) must also wake it. Otherwise its cached temperature goes stale.

Both paths call one helper, so the energy → temperature rule exists in exactly one place.

**Why the full fill is required.** `resize` fills the cache with 0.0 K. Without the fill, sleeping
voxels read as 0 K: their neighbours push heat into them, wake them, and the error spreads outward as
a wave. Energy stays conserved throughout. Only the reference temperatures catch it (observed: hot
voxel 968.275 K instead of 968.503 K after 1 s, 324 active voxels instead of 19).

**Measured** — Release, 27 000 voxels, one hot voxel at 1000 K, ~17 s:

| | Per tick |
|---|---|
| D12 (every voxel, every tick) | ~0.27 ms |
| Active list (19 → 85 active voxels) | ~0.003 → 0.007 ms (~40–90× faster) |

Every printed temperature over 15 s matched the all-voxel run (hot 968.503 → 666.944 K, neighbour
307.112 → 351.317 K), and the energy total did not change. Cost now grows with the number of active
voxels, not with the size of the world.

---

## D16 — No global world state; warnings are errors in spirit

*2026-11-04 · Phase 3*

**The world is owned by `main`.** `generateWorld()` returns the chunk vector, and every function that
reads or changes the world receives it as a parameter. There is no `extern` world.

**Why.** A global can be modified from any file that includes its header, and no function signature
shows it. Once the simulation is threaded, every hidden global is a potential data race. Returning
the vector costs nothing: the compiler constructs it directly in the caller (copy elision) or moves
it. Chunks are moved into the vector with `std::move`, after a `reserve`, so their arrays are never
copied.

**Zero-warning build.** The `Flux` target compiles with `-Wall -Wextra -Wshadow`. The build must stay
warning-free: once a few warnings are tolerated, new ones go unnoticed. The first run found a
shadowed global, an ignored `VkResult`, an unused parameter, and three signed/unsigned comparisons.
`-Wconversion` was added on 2026-11-05 and is part of the same rule. Its one real finding: plain
`cos`/`sin` were the C `double` versions, widening every `float` argument and narrowing the result.

**Rejected.** Renaming the shadowing parameter (silences the warning, keeps the global). Filling a
vector passed by reference (a second call silently appends to the existing world).

---

## D17 — Accept frozen temperature hills from the sleep threshold, for now

*2026-11-05 · Phase 3*

The sleep threshold (D13) limits the temperature difference between neighbours, not across a region.
A smooth slope of under 0.1 K per voxel can therefore freeze in place until something disturbs it.

**Measured** — Release, 27 000 voxels, one voxel starting at 1000 K, 30× time scale:

| | Result |
|---|---|
| Peak active voxels | ~1 440 at ~850–910 s simulated (~5% of the world) |
| All voxels asleep | between 1 605 s and 1 634 s simulated |
| Hot voxel at rest | 302.197 K, ~1.25 K above the world average of ~300.95 K |
| Tick cost at peak / at rest | ~0.06 ms / ~0.00024 ms (all-voxel sweep: ~0.27 ms) |
| Total energy | unchanged in every print |

**Why accept it.** Energy stays exact, the difference is invisible, and any disturbance wakes the
region and lets it continue settling. Physics only has to be reliable and believable.

**Known limitation.** A frozen hill can rise by up to 0.1 K per voxel, so a 50-voxel slope could hold
about 5 K. That could matter once melting exists: a voxel could freeze a few kelvin below its melting
point. Revisit in Phase 4.

**Accepted cost.** An active voxel costs roughly 40 ns per tick against ~10 ns per voxel in the plain
sweep (six directions, flag checks, coordinate divisions, out-of-order memory access). On this
estimate, the active list stops paying off at about 25% of the world awake.

---

## D18 — The active list stays: measured break-even is ~32% of the world awake

*2026-11-05 · Phase 3*

Replaces D17's 25% estimate with a measurement. Release, 27 000 voxels, one full chunk starting at
1000 K, 30× time scale. Tick cost covers the temperature and compute phases, the same phases as the
~0.27 ms all-voxel sweep (D12).

| Active voxels | Share of world | Tick cost | Per active voxel |
|---|---|---|---|
| 3 048 | 11% | 0.078 ms | ~26 ns |
| 6 826 | 25% | 0.211 ms | ~31 ns |
| ~8 500 | ~32% | ~0.27 ms | ~32 ns |
| 14 554 | 54% | 0.505 ms | ~35 ns |
| 17 250 | 64% | 0.623 ms | ~36 ns |

Total energy held at 1 906 000 000 000 in every print.

**Decision.** Keep the active list and continue to gravity. Cost grew steadily with the active count,
with no sudden jumps. Above ~32% awake the list loses to a plain sweep, and it would cost about 1 ms
with every voxel awake (extrapolated, not reached in this run). Such events should be brief; a
mostly sleeping world is the normal case.

**Not covered by this number.** The timer excludes apply and the rest of the loop. Two costs still
scale with the world, not with activity: `getChunkEnergy` scans every voxel every tick (D10), and
`fillFaceRenderList` rebuilds every chunk every frame. At 1 m³ these would dominate, so the
active list alone does not make a large world cheap.

**FPS.** It fell from ~1 400 to ~270 in this run, mostly because of the 30× time scale: ~1 350 ticks
per second × ~0.6 ms ≈ 0.84 s of timed work per real second, and simulated time slowed to ~22 s per
print (D10). At 1× the same load is about 37 ms per second.

---

## D19 — Granular is not a state

*2026-11-05 · Phase 3*

States are solid, liquid and gas, all derived from energy (D5). "Granular" is not a state: it is solid
material with few or no bonds. A rock is many bonded voxels, gravel is small bonded clusters, and a
sand voxel has no bonds at all.

**Why.** Looseness is already described by `connections`. A separate state would be a second source
of truth that could disagree with the bonds. It also could not be derived from energy like the other
states.

**Limit.** Real sand grains are far smaller than a 1 cm voxel, so a sand voxel stands for a bulk of
grains, and cluster size can only describe particles down to one voxel.

**Open.** Unbonded voxels must slide to form piles rather than stack in columns.

---

## D20 — Bonded voxels move as one piece

*2026-11-05 · Phase 3*

A group of bonded voxels moves as a single piece. It does not fall voxel by voxel.

**Why.** Phase 6 needs a stone tool that falls, stays whole and can be picked up. Voxels moving
independently would pull a bonded rock apart.

**Accepted cost.** The voxels of a piece must be found by following its bonds. This only needs to
happen when something changes, such as a bond breaking, not every tick.

**Open.** How a piece's voxels are found cheaply. How a moving piece is stored is answered by D23, and
rotation by D22.

---

## D21 — Sand and gravel are interpretations, not definitions

*2026-11-05 · Phase 3*

Corrects D19, which described a sand voxel as standing for a bulk of grains.

FLUX has no sand or gravel material and no rule that defines them. Any material can be loose: copper
broken into single voxels or small clusters is copper sand. "Sand" is what a player calls the result
of a material and its bonds.

**Why.** Emergent, not scripted: looseness comes from `connections`, so every material gets it with
no extra rules.

**Limit.** The smallest possible piece is still one voxel.

---

## D22 — Rotation is planned, but not in the first version

*2026-11-05 · Phase 3*

The first version of moving pieces does not rotate. Rotation is still part of the architecture and
will be added later. A moving piece stores its voxels relative to one origin point, so the piece can
be moved, and later turned, without rewriting the position of every voxel.

**Why not now.** Falling, landing and picking up a piece do not need it, and it would make the first
version much harder to get right.

**Why it must be planned.** `EnergyEconomy.md` depends on water wheels and flywheels, which spin. Without
rotation, a piece hanging over a ledge also needs other rules to avoid staying there forever.

**Open.** How spinning machines work. How rotated voxels return to the grid is answered by D23.

---

## D23 — A moving piece is computed on paper; the grid holds only its footprint

*2026-11-05 · Phase 3*

**Status: working direction, not final.** To be tested by building, starting from single voxels.

While a rigid piece moves, its truth lives in a temporary record: position, velocity, angle, spin and
the data of its voxels. Each grid cell it covers holds only a marker naming the piece. When the piece
stops, its voxel data is written back to the grid and the record is deleted.

Voxels never rotate. They stay aligned cubes, and only their positions follow the piece, so a turning
piece appears as a stair-stepped shape. Each voxel's cell is calculated from the piece's original
shape, never from its previous cell, so rounding errors cannot build up.

**The rule that protects emergence.** Paper may only replace calculations whose answer it reproduces.
Anything it cannot represent, such as a bond breaking, melting or a piece splitting, goes back to
voxels, and voxel rules decide.

**Why.**
- Every voxel in a rigid piece has the same motion, so one set of numbers gives the same result as a
  million. This is compression, not approximation, and it follows from D20.
- Simulating each voxel would be less real. A push travels one cell per tick, 0.6 m/s, so a 1 m rock
  would take about 1.7 s to react at its far end. Matching stone at about 4,000 m/s would take about
  6,700 passes per tick.
- Two voxels rounding into one cell delete nothing, because their data is in the record.

**How it works.**
- A move checks the cells the piece would enter, nearest first. Air: the piece moves in. Solid: that
  is the contact point. Checking every entered cell also prevents tunnelling at any speed.
- Only cells the piece enters or leaves are written. Markers inside it stay the same.
- In a straight move, cells entered equal cells left, so air from the front moves to the cells behind.
- Contact away from the center of mass produces spin, so tipping needs no special rule.

**Accepted costs.**
- Cost grows with speed. A 1 m boulder needs about 20,000 writes per cell moved, and about 320,000 per
  tick at 16 cells per tick. That is very roughly 10 ms, estimated, not measured.
- Heat inside a piece pauses while it moves in the first version.
- A rigid piece cannot slowly bend.

**Open.** How the marker is stored, and what it adds to per-voxel state. Water and sand in a piece's
path. Air when rotation makes cells entered and left differ. Heat in long-lived moving pieces, which
could run the same rule in the record's own small grid. Whether single loose voxels use a record or
swap in the grid. How impacts crack a piece, which needs bonds.

---

## D24 — Single voxels fall by swapping, first in the tick

*2026-11-06 · Phase 3*

An active voxel swaps with the cell below it if it is strictly denser. The swap exchanges `materials`,
`energies` and `temperatures`. Falling runs first in the tick, before `updateTemperatures`.

**Density, not material names.** The rule never names stone or air, so any material follows it. Strictly
denser matters: with equal densities allowed, resting stone would swap with stone and never sleep.

**Why first.** `deltaArray` holds pending heat by cell from compute until apply. A voxel moved between
them would leave its heat behind on the wrong cell.

**Staying awake.** `nextActive` works as a vote: any system that needs a voxel next tick wakes it there.
A voxel with no votes sleeps, and `applyHeatFlow` does not need to know why.

**New cells join `active` in a second step.** The falling pass wakes the new cell in `nextActive`. After
the pass has finished for all chunks, every index in `nextActive` is also woken in `active`.
- Pushing into `active` during the pass is undefined behavior if it is the list being looped over, and
  could move a voxel more than once in a tick.
- Merging afterwards means the new cell gets its heat calculated that tick, so a falling voxel keeps
  exchanging heat. Falling and heat alternate, one tick each, which stands in for them happening at once.

**Verified.** A 1,000 K stone voxel falling 15 cells through air across a chunk boundary, Release build:
total energy stayed exactly 584,067,203,820 for 0.8 simulated seconds, and active voxels rose from 96 at
0.1 s to 222 at 0.8 s. Conservation alone cannot prove the heat is right, so this shows the fall
corrupts nothing, not that every value is correct.

The same test at three time scales, Release:

| `timeScale` | Ticks averaged per print | Active voxels | Tick cost | Per active voxel |
|---|---|---|---|---|
| 1.0 | ~60 | 234 to 400 | 0.021 to 0.033 ms | ~83 to 91 ns |
| 0.1 | ~6 | 187 to 222 | 0.033 to 0.055 ms | ~160 to 255 ns |
| 0.01 | 1 | 118 to 167 | 0.011 to 0.016 ms | ~90 to 97 ns |

- **Deterministic.** Runs at 0.1 and 0.01 both reach 96 active voxels at 0.1 simulated seconds, so the
  time scale does not change the simulation (D10).
- **Heat spreads faster in air.** 271 active at 2 s here, against 44 at 2 s for a hot voxel inside stone.
  Air diffuses about 25 times faster than stone, so air may become most of the active list.
- **Not explained.** Cost per voxel is about 2.5 to 3 times the 26 to 36 ns of the stress test (D18). Cold
  caches do not explain it: 0.01 should be the coldest run, yet it costs less than 0.1. Falling now adds
  work per active voxel, and these voxels are scattered, not packed into one chunk, but neither has been
  measured on its own. The 0.01 row comes from single ticks, so it is noisy.

**Movement wakes what it changes.** Same idea as D15: a change wakes, being active does not. When a voxel
leaves a cell, nine neighbours of that cell are checked: the cell above, the four beside it and the four
diagonally above it. Each one denser than what is now in the empty cell is woken in `nextActive`, so air
is not woken for nothing. The diagonals matter because a voxel that only touches the empty cell at a corner
can step sideways and fall into it. A woken voxel that cannot move gets no vote and sleeps after one tick,
so the ripple ends by itself, and a tower collapses one voxel per tick with no rule for towers. Other
simulators either do this (Minecraft) or track dirty regions (Noita), which is the known next step if this
becomes expensive.

Tested with two stacked voxels at 300 K: the top one floats without the wake, and with it the pair lands
stacked. Total energy stayed exactly 583,980,767,640, faces returned to 5,410, and 2 voxels were active
during the fall.

**Sliding.** A voxel blocked below steps one cell sideways, then falls on the next tick. It only steps if
the side cell and the cell below that side are both less dense than it. Without the second check it would
wander across flat ground forever and never sleep. Every move stays a swap with a direct neighbour, so
nothing jumps through a corner. Sides are tried from `(tick + voxel index) % 4`, which avoids a permanent
direction bias and keeps runs repeatable. Tested with a two-voxel tower: the top voxel stepped aside and
landed beside the bottom one, seen on screen, because 5,410 faces and 0 active also fit a stacked pair.
Total energy stayed exactly 583,980,767,640. A 10-voxel tower collapsed into a low pile with no visible
lean, total energy exactly 584,498,878,200, everything asleep within the first simulated second.

**Why not "two touching blocks hold".** Rodrigo considered a rule where a voxel stays put if at least two
blocks touch it. It is simple, but a loose wall two voxels thick would stand at any height, and bonds are
meant to make that difference (D21). A material's stickiness could later change how steep its piles are,
once bonds exist.

**Cost.** A full chunk of 1,000 stone voxels, all awake, dropped 10 cells onto stone (Release, plugged in,
after D25). Everything was asleep within the first simulated second, total energy stayed exactly
648,615,060,000, and the tick averaged 0.039 ms over that second. The print is per second, so the cost
per voxel is unknown, but the whole collapse took about 2.3 ms of simulation in total, so no single tick
exceeded that. The budget is 16.7 ms. At rest the tick is about 0.001 ms. The pile leaned slightly to one
side. Likely causes, untested: voxels earlier in the list claim free cells first, and `(tick + index) % 4`
is regular for evenly spaced voxels. Accepted for now.

**Limits.** One cell per tick is 0.6 m/s, with no acceleration.

---

## D25 — A move reaches its neighbours on the next tick: vacated cells

*2026-11-07 · Phase 3*

Swaps happen immediately, so later voxels in the same pass saw cells emptied earlier in that pass. With a
whole tower awake, the list ran top to bottom and every voxel stepped aside in the first tick: how far a
change travelled in one tick depended on list order, not physics. Heat already avoids this by collecting
changes in `deltaArray`.

Each chunk now has a third `VoxelSet`, `vacated` (the type was renamed from `ActiveSet`, since not every
set means awake). A move marks its old cell. For the rest of the tick a vacated cell still counts as
occupied:
- **Below a voxel:** the support is moving away. The voxel waits; it does not slide.
- **Above a voxel:** the voxel still counts as covered, so it does not slide.
- **A side cell or the cell below it:** that direction is not free this tick.

No extra waking is needed: the voxel that left already woke all of these through `wakeDirections`. The set is
cleared for all chunks after the falling pass, in the same loop that merges `nextActive` into `active`,
because chunks read their neighbours' flags.

**Cost.** One byte per voxel per chunk, plus the list.

**Tested.** The 10-voxel tower, all awake: 2 active voxels on the first tick (the voxel that stepped aside,
and the one below it, uncovered), then one more voxel peeling off each tick, settled at 0.25 s. Total energy
exactly 584,498,878,200 throughout.

**Remaining order effect.** A voxel blocked by one below it that is about to fall later in the same pass
still counts as blocked. The top of a floating column that is all awake could step aside in mid-air.

---

## D26 — Velocity is a dense array that moves with the voxel

*2026-11-07 · Phase 3*

Revises D6. Velocity is one more per-voxel array in the chunk, next to `energies` and `temperatures`. A move
swaps it along with the other three, so it follows the voxel with no extra work.

**Why D6 changed.** D6 was decided before voxels could move. Moving voxels now change index every tick, often
across chunks. Sparse storage would mean finding each moving voxel's entry and moving it to the new index,
because `voxelFlags` only says 0 or 1. A dense array follows the voxel with one swap and finds any voxel's
velocity instantly, which D6 left open for collisions.

**Cost.** 4 bytes per voxel for a falling speed only, 12 for a full 3D vector, including voxels that never
move. A 1 m³ world is a million voxels, so 4 MB for falling speed. If memory becomes a problem, sparse
storage can come back once motion is understood.

**Still holds from D6.** Kinetic energy is never stored. How it is accounted for is the parked energy question.

---

## D27 — Falling accelerates: velocity plus progress through the cell

*2026-11-07 · Phase 3*

Each voxel has two dense `float`s (D26), swapped with the rest of its data: `velocities` (m/s, positive
down) and `progress` (fraction of a cell covered). Each tick a voxel with free space below adds gravity × dt
to its velocity and velocity × dt / cell size to its progress. It moves one cell per whole unit of progress,
one swap at a time through `moveVoxel`, stopping at the first blocked or vacated cell. A voxel still
building progress votes for itself so it does not sleep.

This is the same idea as the fixed-timestep accumulator (D10), applied to distance, and the same idea as
D23: the true position can lie between cells, the grid shows the cell. Simulation always uses the cell.

**Landing.** The blocked branch resets velocity and progress, one tick after the voxel stops moving, so
landing happens in one place. The bottom of the world also resets, because a voxel there never reaches
the blocked branch. A vacated cell during a fall is not a landing: the voxel keeps its speed and continues
next tick.

**Moves are one helper.** `moveVoxel(chunks, from, to)` swaps all five arrays, marks the old cell vacated,
votes for the new cell and wakes the neighbours of the old one. Sliding and every falling step use it.

**Tested.** One voxel falling 9 cells, predicted to land on tick 8 (real physics 8.1 ticks): 1 active at
0.1 s, 0 at 0.2 s. The 10-voxel tower settled by 0.4 s instead of 0.25 s, because a short drop from rest
now takes about 3 ticks instead of 1. Total energy exact in both.

**Not conserved yet.** Resetting the velocity destroys kinetic energy. The energy print does not show it,
because it counts neither kinetic energy nor height. This is the parked energy question.

---

## D28 — Motion energy is an integer ledger; the check counts heat, height and motion

*2026-11-07 · Phase 3*

The energy check is now heat + height + motion, and it is exact.
- **Height** is derived, never stored (EnergyEconomy): `heightEnergy(material, cells)` is `mgh` rounded to a
  whole unit, so the same material at the same height always gives the same integer. Height is measured in
  cells from the bottom of the world (`getCellHeight`). It is summed only for the printed check.
- **Motion** is a dense `int32_t` ledger per voxel, `kineticEnergies`, swapped with the other arrays.
  `moveVoxel` adds the height energy of both cells before the swap minus after it to the ledger of the voxel
  that moved. A sideways step gives 0. A fall gives the faller's drop minus the rise of what it displaced,
  so buoyancy is included.
- **Landing** (`landVoxel`) adds the ledger to `energies`, checked against `uint32_t`, and clears it, along
  with velocity and progress. It runs in the blocked branch and at the bottom of the world.

**Why a ledger, not ½mv².** Motion moves in whole ticks and cells, so the `float` velocity never matches the
height lost exactly: for one voxel falling 9 cells, ½mv² gives about 231 units against 238 from height. Heat
from ½mv² would create or destroy a few units on every landing, and the check could no longer tell that apart
from a real bug. The ledger is the source of truth for energy; velocity only describes motion. Same pattern as
D2: store the conserved quantity as an integer, derive the convenient one.

**Kinetic energy is stored after all.** D6 said it never would be. That held only while it was never counted.

**Tested.** The 10-voxel tower, Release: total energy exactly 584,499,953,040 in every print, through falling,
sliding and landing. Before the ledger, the same run lost 1,164 units, and the leaked amount matched the
final pile exactly (9 voxels at height 10 and 1 at height 11).

---

## D29 — A bond is one byte of health

*2026-11-08 · Phase 3*

Revises D4. Each voxel stores one `uint8_t` of health for each bond it owns, +x, +y and +z: 3 bytes per voxel.
0 means no bond; the maximum means undamaged. Ownership stays as in D4.

A bond's real strength is derived: health × the strength of the two materials × how much temperature weakens
it. Only the damage is remembered, because nothing else can recover it. Material and temperature are never
stored per bond.

**Why not the bitmask.** One value does both jobs, for 2 more bytes per voxel. With only "bonded or not", a hit
breaks a bond or does nothing. With health, repeated hits weaken bonds around an impact until a crack forms along
the weakest ones. Phase 6 needs that: knapping a stone tool should emerge, not be scripted. Weakening with
temperature also lets melting begin to emerge.

**No direct-hit rule.** An impact should put energy into the bonds at the contact point and spread outward,
weakening with distance. Close bonds break, farther ones lose some health. Not designed yet.

**Open.** The strength table, including pairs of different materials. How temperature weakens a bond. How
impact energy spreads and how it is split with heat (see Parked).

---

## D30 — Clusters are checked for support only when support may have changed

*2026-11-25 · Phase 3*

A cluster is a group of voxels joined by bonds with health above 0. One decision is made per cluster, never
per voxel.

**When.** Not every awake bonded voxel: heat keeps voxels awake for hours without changing support, and a check
per awake voxel would cost n² for a cluster of n. Instead, `moveVoxel` adds bonded voxels near an emptied cell to
a per-chunk `supportChanged` set. Bond breaking will add to it too. A pass after falling checks each entry.

**Once per cluster.** `findCluster` follows bonds with an explicit stack (no recursion, which could overflow for
large clusters) and marks voxels in a per-chunk `visited` set. Entries of `supportChanged` already visited are
skipped, so each cluster is searched once per tick. Both sets are cleared through their lists after the pass.

**Supported** means some voxel of the cluster has, directly below it, either the bottom of the world or something
at least as dense that is not part of the same cluster. Density makes floating emerge: wood on water is held, stone
is not. A hollow boat would need the cluster's average density, later. Membership uses the flag value: the cluster
being checked is marked 2 (`inCurrentCluster`) and reset to 1 afterwards, because `visited` alone cannot tell this
cluster from another cluster searched earlier in the same tick.

**Tested.** A floating bar of three bonded voxels, all three seeded: exactly one result, size 3, not supported.

**Falling, first version: through the grid.** The support pass runs first in each tick, before loose voxels, so
`vacated` is empty when it runs and its own moves are respected by loose voxels that tick. It takes the whole
`supportChanged` list into a local copy and empties the sets before processing, so anything added during the pass
belongs to the next tick (same idea as `active`/`nextActive`). Entries whose cell is no longer bonded are skipped.
An unsupported cluster moves down one cell per tick: its voxels are sorted by height, lowest first, and each moves
through `moveVoxel`, so every cell it enters is air or a cell a cluster-mate just left. Bonds are swapped with the
other arrays: this is only valid because a whole cluster moves together within one tick. The cluster then re-adds
one of its voxels to `supportChanged`. A supported cluster calls `landVoxel` on every voxel.

Chosen over lifting pieces out (D23) for now: everything except the moving step carries over to a lifted version,
and testing it first separates cluster bugs from lift-out bugs. It may also stay the method for small clusters.

**Tested.** The three-voxel bar falling 4 cells within one chunk: total energy exactly 584,046,603,573 throughout.
The same bar falling 14 cells from chunk 10 into chunk 13, Debug: exactly 584,046,604,368 throughout, no asserts.

**Acceleration.** Clusters use the same `advanceFall` as loose voxels (D27), with one shared speed: velocity and
progress are read from one voxel, advanced once, and written to every voxel together, so the copies cannot disagree.
A Debug-only assert checks that they still match. Each whole cell of progress is one step: if the cluster is now
supported it lands, otherwise every voxel moves down, each entry of the cluster list is updated to its new cell and
that cell is registered in `visited` through `wakeVoxel`. Writing the flag directly would leave it out of the list,
so it would never be cleared. Tested with the bar falling 14 cells from chunk 10: total energy exactly
584,046,604,368 throughout, active voxels 5 at 0.1 s and 0 at 0.2 s, consistent with a landing on tick 10.

**Later.** When clusters can join, the joined speed should be the momentum-weighted average.

**Not yet.** Balance (center of gravity) needs rotation (D22, D23).

---

## D31 — The projection matrix is derived by hand, for Vulkan depth

*2026-12-01 · Phase 2 (closed late)*

`buildPerspective` (`projection.cpp`) replaces `glm::perspective`. Derived from the frustum, not copied:
- Similar triangles give x' = x·d/z. A matrix cannot divide, so w carries the divisor and the GPU divides by it.
- d = 1/tan(θ/2) puts the edge of the field of view at ±1. x uses d/aspect so squares stay square.
- Depth row: copying z would give z/z = 1 for every point, so depth = A + B/z, solved for 0 at the near plane and
  1 at the far plane.
- The view from `glm::lookAt` looks along −z, so w = −z, A = f/(n − f), B = f·n/(n − f).

Verified entry by entry against `glm::perspective`: x, y and w match; depth differs as derived.

**Bug it fixed.** `glm::perspective` defaults to OpenGL depth (−1 to 1) unless told otherwise. Vulkan clips depth
below 0, so everything closer than about 0.2 units vanished instead of 0.1. The frustum's near plane now uses the
z row alone (0 ≤ z), matching Vulkan; the old w + z plane was OpenGL's.

**Also fixed.** Camera movement was per frame, so its speed followed the frame rate (about 8 units/s at 1,600 FPS,
under 1 on battery). It is now per second, scaled by real elapsed time, not simulated time.

**View matrix.** `buildView` replaces `glm::lookAt`, also derived by hand: subtract `eye`, then take dot products
with the camera's right, up and back axes, which become the matrix rows. Right is the normalized cross product of
the direction and world up, so it fails when looking straight up; the pitch clamp prevents that. Verified entry by
entry: all 16 match `glm::lookAt`.

**The two y flips are not a double flip.** World up is (0, −1, 0) because FLUX's `j` grows downward (gravity is
+y): this makes the camera agree with the world. The projection stores −d for y because Vulkan's screen y points
down: this makes the screen agree with Vulkan. Both are needed; removing the second turns the image upside down.
The Vulkan flip now lives inside `buildPerspective`.

---

## Current voxel layout

| Field | Type | Bytes | Status |
|---|---|---|---|
| `materials` | `uint8_t` | 1 | built |
| `energies` | `uint32_t` | 4 | built |
| `velocities` | `float` | 4 | built |
| `progress` | `float` | 4 | built |
| `kineticEnergies` | `int32_t` | 4 | built |
| bond health | `uint8_t` × 3 | 3 | not built |
| **Total** | | **20** | |

Per-tick and bookkeeping data is not included: `temperatures` (4), `deltaArray` (8), and one flag byte each
for `active`, `nextActive` and `vacated`.

## Parked

- **GPU compute.** Vulkan compute shaders could run part of the simulation. Heat diffusion suits it best:
  uniform, data-parallel, and it already collects changes before applying them. Falling suits it poorly:
  swaps depend on order and two voxels can want one cell. Multithreading on the CPU comes first.
- **Motion design questions.** To resume once a single voxel falls and lands:
  - Conflicts when two voxels or pieces want the same cell.
  - Energy accounting for moving pieces (D23). Single voxels are done (D28); a piece would carry one
    ledger for all its voxels.
  - Splitting landing heat between the faller and what it hits (D28 puts it all in the faller). Design it
    with bonds, since impacts will also need to break bonds.
  - How moving voxels stay in the active list, and where velocity data lives.
  - Whether D23 holds up, and its open items.
  - How a piece's voxels are found (D20) and the tipping rule.
  - Spinning machines (D22).
- **Electrical energy.** Current is driven by potential difference, a new kind of quantity, not more
  energy. Belongs to the Electrical Age.
- **Slow ticks for slow regions.** Instead of freezing a low-gradient region, tick it less often with
  a larger `dt`. Stone stays stable up to ~18 s per step. Could cost less and flatten frozen hills
  (D17), since larger steps also lower the difference at which flow rounds to zero. Not designed or
  tested yet.
