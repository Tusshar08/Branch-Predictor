#include "predictor.h"

class TournamentPredictor : public BranchPredictor {
  static constexpr unsigned LOCAL_BITS = 11, LOCAL_HIST = 11, GLOBAL_BITS = 14, HIST_BITS = 16, CHOICE_BITS = 11;
  Table localHist_{1ull << LOCAL_BITS, LOCAL_HIST, 0, Unsigned, "local history"};
  Table local_{1ull << LOCAL_HIST, 2, 2, Unsigned, "local counters"};
  Table global_{1ull << GLOBAL_BITS, 2, 2, Unsigned, "global counters"};
  Table choice_{1ull << CHOICE_BITS, 2, 2, Unsigned, "chooser"};
  Register hist_{HIST_BITS, 0, Unsigned, "global history"};

  static constexpr uint64_t mask(unsigned b) { return (1ull << b) - 1; }
  static void train(Table& t, uint64_t i, bool up) { if (up) t.inc(i); else t.dec(i); }
  static uint64_t pcIdx(uint64_t pc, unsigned b) { return (pc ^ (pc >> 2) ^ (pc >> (b + 2))) & mask(b); }
  uint64_t localIdx(uint64_t pc) const { return localHist_.get(pcIdx(pc, LOCAL_BITS)); }
  uint64_t globalIdx(uint64_t pc) const {
    uint64_t h = hist_.get();
    return (pc ^ (pc >> 2) ^ h ^ (h >> GLOBAL_BITS)) & mask(GLOBAL_BITS);
  }

 public:
  bool predict(uint64_t pc) override {
    bool l = local_.get(localIdx(pc)) >= 2, g = global_.get(globalIdx(pc)) >= 2;
    return choice_.get(pcIdx(pc, CHOICE_BITS)) >= 2 ? g : l;
  }
  void update(uint64_t pc, bool taken) override {
    uint64_t li = localIdx(pc), gi = globalIdx(pc), h = pcIdx(pc, LOCAL_BITS);
    bool l = local_.get(li) >= 2, g = global_.get(gi) >= 2;
    if (l != g) train(choice_, pcIdx(pc, CHOICE_BITS), g == taken);
    train(local_, li, taken);
    train(global_, gi, taken);
    localHist_.set(h, ((localHist_.get(h) << 1) | taken) & mask(LOCAL_HIST));
    hist_.shiftIn(taken);
  }
};

REGISTER_PREDICTOR("tournament", TournamentPredictor);
