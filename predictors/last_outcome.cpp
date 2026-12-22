#include "predictor.h"

class LastOutcome : public BranchPredictor {
  static constexpr unsigned HIST_BITS = 1;
  Register last_{HIST_BITS, 1, Unsigned, "last outcome"};

 public:
  bool predict(uint64_t) override { return last_.get() == 1; }
  void update(uint64_t, bool taken) override { last_.shiftIn(taken); }
};

REGISTER_PREDICTOR("last_outcome", LastOutcome);
