# Branch Predictor Simulator

A trace-driven simulator for conditional branch predictors, with six classic predictors and a **TAGE-SC-L-style predictor** (`mine`). Every predictor fits in a hardware budget of **64 Kbit**. The simulator replays branch traces and reports accuracy and **MPKI** (mispredictions per 1,000 instructions).

> **What is mine.** The simulator harness (`src/`, `tools/`, the `Makefile`) and the two baselines (`always_taken`, `last_outcome`) were provided as a framework. I designed and implemented the five predictors `onebit`, `twobit`, `gshare`, `tournament` and `mine`, and ran the evaluation.

## Results

Average accuracy and MPKI under the 64 Kbit budget. *Synthetic* is the six synthetic traces. *lu_cb* and *lu_ncb* are six real LU-decomposition traces each, 5M branches per trace.

| Predictor | Storage (bits) | Synthetic acc. / MPKI | lu_cb MPKI | lu_ncb MPKI |
|---|---:|---|---:|---:|
| 1-bit | 65,536 | 64.96% / 70.09 | 23.82 | 1.985 |
| 2-bit (bimodal) | 65,536 | 76.04% / 47.93 | 11.94 | 1.107 |
| gshare | 32,784 | 83.02% / 33.96 | 0.967 | 0.989 |
| tournament | 63,504 | 86.67% / 26.67 | 0.857 | 0.944 |
| **mine (TAGE-SC-L)** | **64,057** | **89.90% / 20.21** | **0.059** | **0.064** |

On the real traces `mine` makes about **14× fewer mispredictions** than the best classic predictor.

### How close to the limit?

The synthetic traces are built from branches with known behaviour, some of it random (`biased` branches are taken with probability *p*; `random` ones are coin flips). So each trace has a hard accuracy ceiling, even with unlimited storage:

| Trace | `mine` | Best possible | Note |
|---|---:|---:|---|
| loops | 99.98% | 100% | |
| alternate | 95.71% | 95.82% | |
| biased | 93.76% | 94.02% | |
| correlated | 86.62% | 86.67% | |
| mixed | 93.62% | 94.13% | |
| large | 69.68% | 93.35% | 20,000 static branches in 65,536 bits. Spending the whole budget on 2-bit counters gives 73.9% |

On five of the six traces `mine` is within 0.51 percentage points of the ceiling. `large` is a capacity test: about 3 bits per branch is not enough to remember them all, so no 64 Kbit predictor gets close to the unlimited-storage ceiling there.

### Version history

The first version of `mine` (the L-TAGE design in [`docs/report.pdf`](docs/report.pdf)) used 4 tagged tables with histories up to 256 and a 4-way loop predictor: 89.66% synthetic, 0.097 / 0.082 MPKI on lu_cb / lu_ncb. The current version cuts real-trace mispredictions by **39% (lu_cb) and 22% (lu_ncb)** and adds 0.9 points on `mixed`. The changes, each chosen by a parameter sweep:

- **Longer history.** 9 tables with history up to 1,000 branches instead of 4 up to 256. This was the largest single gain on the real traces.
- **Smarter TAGE.** Two allocations per misprediction, 2-bit useful counters that age when allocation keeps failing, an adaptive "use alternate on new entry" counter, and path history in the index.
- **Bigger loop predictor.** Eight ways instead of four. In `mixed`, most missed loop exits had no loop entry at all, because 98 loop-like branches were competing for 128 entries.
- **Statistical corrector.** A per-branch bias that overrides TAGE when its counter is unsure.

The same pass fixed indexing in `onebit` and `twobit`. They indexed with `pc & mask`, but synthetic PCs are 4-byte aligned, so `twobit` used only 7,467 of its 32,768 counters on `large`. Hashing with `pc ^ (pc >> 2)` raised its `large` accuracy from 64.1% to 73.9%.

## Predictors

| File | Design |
|---|---|
| `always_taken.cpp` | Baseline that always predicts taken (0 bits) |
| `last_outcome.cpp` | Baseline that repeats the previous branch's outcome (1 bit) |
| `onebit.cpp` | 2¹⁶ last-outcome bits indexed by a PC hash |
| `twobit.cpp` | 2¹⁵ two-bit saturating counters indexed by a PC hash |
| `gshare.cpp` | 2¹⁴ two-bit counters indexed by PC ⊕ 16-bit global history, folded to 14 bits |
| `tournament.cpp` | Local and global predictors, with two-bit chooser counters picking between them |
| `mine.cpp` | TAGE-SC-L: a bimodal base, 9 tagged tables with geometric histories 2 … 1000, a 256-entry loop predictor and a statistical corrector |

### `mine`: design

- **Base predictor.** 16,384 two-bit counters, used when no tagged table matches. It takes half the budget on purpose: with thousands of static branches, tagless per-branch capacity matters most.
- **Tagged tables.** Nine tables of 128 entries. Each hashes the PC with a different length of global history (2, 4, 9, 21, 45, 97, 211, 460, 1000), folded by XOR, plus 16 bits of path history. Each entry holds a 3-bit counter, a 2-bit useful counter and a tag: 9 bits for the four short-history tables, 11 bits for the five long ones. The longest matching table provides the prediction. If that entry is new, an adaptive counter decides whether to trust it or the next-longest match.
- **Allocation.** On a misprediction, up to two entries are allocated in longer-history tables whose useful counter is zero, with a pseudo-random skip from an LFSR so allocations spread out. When allocation keeps failing, every useful counter is halved so stale entries can be replaced.
- **Loop predictor.** A 32-set × 8-way cache of 37-bit entries: tag, trip count, current iteration, confidence and age. Once a loop's trip count is confirmed three times, it predicts the exit exactly, which TAGE could only do with very long history. A global chooser turns it off if it starts doing worse than TAGE.
- **Statistical corrector.** 512 six-bit signed counters indexed by PC and TAGE's prediction. When TAGE's counter is at its midpoint, a strong bias here overrides it.

| Component | Bits |
|---|---:|
| Base table (16,384 × 2) | 32,768 |
| Tagged tables (9 × 128 × (3 + 2) + tags) | 17,408 |
| Loop predictor (256 × 37, plus chooser) | 9,479 |
| Statistical corrector (512 × 6) | 3,072 |
| History buffer, path, folded histories, control registers | 1,330 |
| **Total** | **64,057** |

## Project structure

```
.
├── src/
│   ├── main.cpp        # Trace replay, accuracy / MPKI reporting, CLI
│   ├── predictor.h     # BranchPredictor interface and registration
│   └── storage.h       # Bit-accounted storage: Register, Table, caches
├── predictors/         # One file per predictor
├── tools/
│   ├── gen_trace.py    # Generates the synthetic traces
│   └── check_rules.py  # Static check that predictors only use counted storage
├── traces/
│   ├── *.trace.gz      # Synthetic: alternate, biased, correlated, large, loops, mixed
│   ├── lu_cb/          # Real LU traces (6 × 5M branches)
│   └── lu_ncb/
├── docs/
│   └── report.pdf      # Study of the first version: sweeps and ablations
└── Makefile
```

## Build and run

Requires `g++` with C++17 and `make`. Python 3 is needed for the tools.

```sh
make                                  # builds ./bpsim
./bpsim -l                            # list predictors and their storage
./bpsim -s mine                       # storage breakdown of one predictor
./bpsim -p mine traces/*.trace.gz     # run on the synthetic traces
./bpsim -p mine traces/lu_cb/*.gz     # run on real traces
make all-results                      # every predictor on every synthetic trace
make check                            # check storage rules
make traces                           # regenerate the synthetic traces
```

## Writing a predictor

A predictor is a class that inherits `BranchPredictor` (`src/predictor.h`), implements two methods and registers itself:

```cpp
class MyPredictor : public BranchPredictor {
  Table counters_{1ull << 14, 2, 1, Unsigned, "counters"};   // 16K entries × 2 bits, initial value 1
public:
  bool predict(uint64_t pc) override;              // called before the outcome is known
  void update(uint64_t pc, bool taken) override;   // called immediately after, with the real outcome
};
REGISTER_PREDICTOR("my_predictor", MyPredictor);
```

All state that persists between calls must use the bit-counted structures in `src/storage.h`, so that `bpsim` can measure storage exactly:

| Structure | Bits counted |
|---|---|
| `Register(bits)` | W |
| `Table(entries, bits)` | N × W |
| `DirectMappedCache(entries, tagBits, dataBits)` | N × (1 + T + D) |
| `SetAssocCache(sets, ways, tagBits, dataBits, LRU \| Manual)` | S × K × (1 + T + D + LRU bits) |

Fields are 1–64 bits wide, unsigned or two's-complement `Signed`, and `inc()` / `dec()` saturate. Out-of-range values or indices stop the run. Any other member state, statics, heap allocation or randomness is not allowed, and `tools/check_rules.py` flags it. Predictors must be deterministic and stay within 65,536 bits.

## Trace format

One line per executed conditional branch, `<pc in hex> <0|1>`, after a `# instructions: N` header that is used for MPKI. Traces may be gzipped.
