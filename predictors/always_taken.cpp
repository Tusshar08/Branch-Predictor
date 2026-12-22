#include "predictor.h"

class AlwaysTaken : public BranchPredictor {
 public:
  bool predict(uint64_t) override { return true; }
  void update(uint64_t, bool) override {}
};

REGISTER_PREDICTOR("always_taken", AlwaysTaken);
