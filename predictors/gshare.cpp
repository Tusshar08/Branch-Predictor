#include "predictor.h"

class GsharePredictor : public BranchPredictor {
  static constexpr unsigned INDEX_BITS = 14, HIST_BITS = 16;
  static constexpr uint64_t MASK = (1ull << INDEX_BITS) - 1;
  Table counters_{1ull << INDEX_BITS, 2, 2, Unsigned, "counters"};
  Register hist_{HIST_BITS, 0, Unsigned, "history"};

  uint64_t idx(uint64_t pc) const {
    uint64_t h = hist_.get();
    return ((pc >> 2) ^ h ^ (h >> INDEX_BITS)) & MASK;
  }

 public:
  bool predict(uint64_t pc) override { return counters_.get(idx(pc)) >= 2; }
  void update(uint64_t pc, bool taken) override {
    if (taken) counters_.inc(idx(pc)); else counters_.dec(idx(pc));
    hist_.shiftIn(taken);
  }
};

REGISTER_PREDICTOR("gshare", GsharePredictor);
