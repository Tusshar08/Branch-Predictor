#include "predictor.h"

class TwoBitPredictor : public BranchPredictor {
  static constexpr unsigned INDEX_BITS = 15;
  static constexpr uint64_t MASK = (1ull << INDEX_BITS) - 1;
  Table counters_{1ull << INDEX_BITS, 2, 2, Unsigned, "counters"};
  static uint64_t idx(uint64_t pc) { return (pc ^ (pc >> 2) ^ (pc >> (INDEX_BITS + 2))) & MASK; }

 public:
  bool predict(uint64_t pc) override { return counters_.get(idx(pc)) >= 2; }
  void update(uint64_t pc, bool taken) override {
    if (taken) counters_.inc(idx(pc)); else counters_.dec(idx(pc));
  }
};

REGISTER_PREDICTOR("twobit", TwoBitPredictor);
