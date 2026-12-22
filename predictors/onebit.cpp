#include "predictor.h"

class OneBitPredictor : public BranchPredictor {
  static constexpr unsigned INDEX_BITS = 16;
  static constexpr uint64_t MASK = (1ull << INDEX_BITS) - 1;
  Table last_{1ull << INDEX_BITS, 1, 1, Unsigned, "last outcome"};
  static uint64_t idx(uint64_t pc) { return (pc ^ (pc >> 2) ^ (pc >> (INDEX_BITS + 2))) & MASK; }

 public:
  bool predict(uint64_t pc) override { return last_.get(idx(pc)) == 1; }
  void update(uint64_t pc, bool taken) override { last_.set(idx(pc), taken); }
};

REGISTER_PREDICTOR("onebit", OneBitPredictor);
