#include "predictor.h"

class MyPredictor : public BranchPredictor {
  static constexpr int NT = 9;
  static constexpr unsigned HIST[NT] = {2, 4, 9, 21, 45, 97, 211, 460, 1000};
  static constexpr unsigned LOGT = 7;
  static constexpr unsigned NSHORT = 4, TAG_S = 9, TAG_L = 11;
  static constexpr unsigned CTR = 3, UBITS = 2;
  static constexpr unsigned LOGB = 14;
  static constexpr unsigned BUF_BITS = 10, PATH_BITS = 16;
  static constexpr int MAX_ALLOC = 2;
  static constexpr unsigned TICK_BITS = 8;
  static constexpr unsigned SET_BITS = 5, WAYS = 8, LTAG_BITS = 10, COUNT_BITS = 10;
  static constexpr unsigned SCB = 9, SCW = 6;
  static constexpr int64_t SC_THR = 8;

  static constexpr uint64_t ROWS = 1ull << LOGT, BUF = 1ull << BUF_BITS;
  static constexpr uint64_t LOOPS = (1ull << SET_BITS) * WAYS;
  static constexpr int64_t HALF = 1 << (CTR - 1);
  static constexpr int64_t COUNT_MAX = (1ll << COUNT_BITS) - 1, CONF_MAX = 3, AGE_INIT = 7, MIN_TRIP = 2;

  Table base_{1ull << LOGB, 2, 2, Unsigned, "base counters"};

  Table ctr_{NT * ROWS, CTR, HALF - 1, Unsigned, "tagged counters"};
  Table u_{NT * ROWS, UBITS, 0, Unsigned, "useful"};
  Table tagS_{NSHORT * ROWS, TAG_S, 0, Unsigned, "tags (short history)"};
  Table tagL_{(NT - NSHORT) * ROWS, TAG_L, 0, Unsigned, "tags (long history)"};
  Register useAlt_{4, 8, Unsigned, "use-alt-on-new"};
  Register tick_{TICK_BITS, 0, Unsigned, "useful reset tick"};
  Register lfsr_{16, 1, Unsigned, "allocation lfsr"};

  Table hist_{BUF, 1, 0, Unsigned, "global history"};
  Register head_{BUF_BITS, 0, Unsigned, "history head"};
  Register path_{PATH_BITS, 0, Unsigned, "path history"};
  Table idxF_{NT, LOGT, 0, Unsigned, "index folds"};
  Table t1F_{NT, TAG_L, 0, Unsigned, "tag folds 1"};
  Table t2F_{NT, TAG_L - 1, 0, Unsigned, "tag folds 2"};

  Table valid_{LOOPS, 1, 0, Unsigned, "loop valid"};
  Table ltag_{LOOPS, LTAG_BITS, 0, Unsigned, "loop tag"};
  Table trip_{LOOPS, COUNT_BITS, 0, Unsigned, "loop trip"};
  Table iter_{LOOPS, COUNT_BITS, 0, Unsigned, "loop iter"};
  Table conf_{LOOPS, 2, 0, Unsigned, "loop conf"};
  Table age_{LOOPS, 3, 0, Unsigned, "loop age"};
  Table dir_{LOOPS, 1, 0, Unsigned, "loop dir"};
  Register withLoop_{7, 0, Signed, "loop chooser"};

  Table sc_{1ull << SCB, SCW, 0, Signed, "corrector"};

  static constexpr uint64_t mask(unsigned b) { return (1ull << b) - 1; }
  static void train(Table& t, uint64_t i, bool up) { if (up) t.inc(i); else t.dec(i); }
  static constexpr unsigned tagW(int i) { return unsigned(i) < NSHORT ? TAG_S : TAG_L; }

  static uint64_t baseIdx(uint64_t pc) { return (pc ^ (pc >> 2) ^ (pc >> (LOGB + 2))) & mask(LOGB); }

  uint64_t pathFold(int i) const {
    unsigned n = HIST[i] < PATH_BITS ? HIST[i] : PATH_BITS;
    uint64_t p = uint64_t(path_.get()) & mask(n);
    return (p ^ (p >> LOGT) ^ (p >> (2 * LOGT))) & mask(LOGT);
  }
  uint64_t rowOf(uint64_t pc, int i) const {
    uint64_t m = pc ^ (pc >> 2);
    return (m ^ (m >> (LOGT + 1 + i)) ^ uint64_t(idxF_.get(i)) ^ pathFold(i)) & (ROWS - 1);
  }
  uint64_t tagOf(uint64_t pc, int i) const {
    uint64_t t = (pc >> 2) ^ (pc >> 11) ^ uint64_t(t1F_.get(i)) ^ (uint64_t(t2F_.get(i)) << 1);
    return t & mask(tagW(i));
  }
  uint64_t tagAt(int i, uint64_t r) const {
    return unsigned(i) < NSHORT ? tagS_.get(i * ROWS + r) : tagL_.get((i - NSHORT) * ROWS + r);
  }
  void setTag(int i, uint64_t r, uint64_t t) {
    if (unsigned(i) < NSHORT) tagS_.set(i * ROWS + r, t); else tagL_.set((i - NSHORT) * ROWS + r, t);
  }

  bool tage(uint64_t pc, uint64_t (&e)[NT], int& prov, int& alt, bool& pp, bool& ap, bool& fresh,
            bool& weak) const {
    prov = alt = -1;
    for (int i = NT - 1; i >= 0; --i) {
      uint64_t r = rowOf(pc, i);
      e[i] = i * ROWS + r;
      if (tagAt(i, r) == tagOf(pc, i)) { if (prov < 0) prov = i; else if (alt < 0) alt = i; }
    }
    int64_t b = base_.get(baseIdx(pc));
    ap = alt >= 0 ? ctr_.get(e[alt]) >= HALF : b >= 2;
    if (prov < 0) { weak = b == 1 || b == 2; fresh = false; return pp = b >= 2; }
    int64_t c = ctr_.get(e[prov]);
    pp = c >= HALF;
    weak = c == HALF || c == HALF - 1;
    fresh = weak && u_.get(e[prov]) == 0;
    return (fresh && useAlt_.get() >= 8) ? ap : pp;
  }

  uint64_t scIdx(uint64_t pc, bool tp) const {
    return (((pc ^ (pc >> 2) ^ (pc >> (SCB + 1))) << 1) | uint64_t(tp)) & mask(SCB);
  }
  bool corrected(uint64_t pc, bool tp, bool weak, int64_t& sum) const {
    sum = 2 * sc_.get(scIdx(pc, tp)) + 1;
    if (!weak) return tp;
    return sum >= SC_THR ? true : sum <= -SC_THR ? false : tp;
  }

  static uint64_t setOf(uint64_t pc) {
    return (pc ^ (pc >> 2) ^ (pc >> (SET_BITS + 2)) ^ (pc >> (2 * SET_BITS + 3))) & mask(SET_BITS);
  }
  static uint64_t ltagOf(uint64_t pc) { return ((pc >> (SET_BITS + 2)) ^ (pc >> 1)) & mask(LTAG_BITS); }

  bool loop(uint64_t pc, int& e, bool& sure) const {
    e = -1;
    for (unsigned w = 0; w < WAYS && e < 0; ++w) {
      uint64_t i = setOf(pc) * WAYS + w;
      if (valid_.get(i) == 1 && uint64_t(ltag_.get(i)) == ltagOf(pc)) e = int(i);
    }
    sure = e >= 0 && conf_.get(e) == CONF_MAX && trip_.get(e) > 0;
    if (e < 0) return false;
    bool d = dir_.get(e) == 1;
    return iter_.get(e) + 1 == trip_.get(e) ? !d : d;
  }

  void clear(uint64_t i) { valid_.set(i, 0); age_.set(i, 0); conf_.set(i, 0); trip_.set(i, 0); iter_.set(i, 0); }

  void trainLoop(uint64_t pc, bool taken, bool wrong) {
    int e;
    bool sure, lp = loop(pc, e, sure);
    if (e >= 0) {
      uint64_t i = e;
      if (sure) {
        if (lp != taken) return clear(i);
        age_.inc(i);
      }
      int64_t n = iter_.get(i) + 1;
      if (n > COUNT_MAX) return clear(i);
      iter_.set(i, n);
      if (taken != (dir_.get(i) == 1)) {
        if (n == trip_.get(i)) {
          conf_.inc(i);
          age_.inc(i);
          if (trip_.get(i) < MIN_TRIP) return clear(i);
        } else {
          trip_.set(i, trip_.get(i) == 0 ? n : 0);
          conf_.set(i, 0);
        }
        iter_.set(i, 0);
      }
    } else if (wrong) {
      uint64_t s = setOf(pc) * WAYS;
      for (uint64_t i = s; i < s + WAYS; ++i)
        if (valid_.get(i) == 0 || age_.get(i) == 0) {
          valid_.set(i, 1); ltag_.set(i, ltagOf(pc)); dir_.set(i, !taken);
          trip_.set(i, 0); iter_.set(i, 0); conf_.set(i, 0); age_.set(i, AGE_INIT);
          return;
        }
      age_.dec(s + ltagOf(pc) % WAYS);
    }
  }

  static uint64_t fold(uint64_t v, bool in, uint64_t out, unsigned len, unsigned width) {
    v = (v << 1) | in;
    v ^= out << (len % width);
    v ^= v >> width;
    return v & mask(width);
  }

  void push(uint64_t pc, bool taken) {
    uint64_t p = head_.get();
    for (int i = 0; i < NT; ++i) {
      uint64_t old = hist_.get((p - (HIST[i] - 1)) & (BUF - 1));
      idxF_.set(i, fold(idxF_.get(i), taken, old, HIST[i], LOGT));
      t1F_.set(i, fold(t1F_.get(i), taken, old, HIST[i], tagW(i)));
      t2F_.set(i, fold(t2F_.get(i), taken, old, HIST[i], tagW(i) - 1));
    }
    p = (p + 1) & (BUF - 1);
    head_.set(p);
    hist_.set(p, taken);
    path_.set(int64_t(((uint64_t(path_.get()) << 1) | ((pc ^ (pc >> 2)) & 1)) & mask(PATH_BITS)));
    uint64_t x = lfsr_.get();
    lfsr_.set(int64_t((x >> 1) ^ ((x & 1) ? 0xB400u : 0u)));
  }

 public:
  bool predict(uint64_t pc) override {
    uint64_t e[NT];
    int prov, alt, le;
    bool pp, ap, fresh, weak, sure;
    int64_t sum;
    bool tp = tage(pc, e, prov, alt, pp, ap, fresh, weak), lp = loop(pc, le, sure);
    bool sp = corrected(pc, tp, weak, sum);
    return (sure && withLoop_.get() >= 0) ? lp : sp;
  }

  void update(uint64_t pc, bool taken) override {
    uint64_t e[NT];
    int prov, alt, le;
    bool pp, ap, fresh, weak, sure;
    int64_t sum;
    bool tp = tage(pc, e, prov, alt, pp, ap, fresh, weak), lp = loop(pc, le, sure);
    bool sp = corrected(pc, tp, weak, sum);
    bool fin = (sure && withLoop_.get() >= 0) ? lp : sp;

    if (weak && ((sum >= 0) != taken || (sum < 0 ? -sum : sum) < 2 * SC_THR)) train(sc_, scIdx(pc, tp), taken);

    if (sure && lp != tp) { if (lp == taken) withLoop_.inc(); else withLoop_.dec(); }
    trainLoop(pc, taken, fin != taken);

    if (prov >= 0 && fresh && pp != ap) { if (ap == taken) useAlt_.inc(); else useAlt_.dec(); }

    bool alloc = tp != taken && prov < NT - 1;
    if (alloc && fresh && pp == taken) alloc = false;
    if (alloc) {
      int start = prov + 1;
      if ((lfsr_.get() & 1) && start < NT - 1) ++start;
      int made = 0;
      for (int j = start; j < NT && made < MAX_ALLOC; ++j)
        if (u_.get(e[j]) == 0) {
          setTag(j, e[j] - j * ROWS, tagOf(pc, j));
          ctr_.set(e[j], taken ? HALF : HALF - 1);
          ++made;
          ++j;  // leave a gap so the second entry uses a clearly longer history
        }
      if (made == 0) {
        for (int j = prov + 1; j < NT; ++j) u_.dec(e[j]);
        tick_.inc();
        if (tick_.get() == int64_t(mask(TICK_BITS))) {
          for (uint64_t k = 0; k < NT * ROWS; ++k) u_.set(k, u_.get(k) >> 1);
          tick_.set(0);
        }
      } else {
        tick_.dec();
      }
    }

    if (prov >= 0) {
      train(ctr_, e[prov], taken);
      if (u_.get(e[prov]) == 0) {
        if (alt >= 0) train(ctr_, e[alt], taken); else train(base_, baseIdx(pc), taken);
      }
      if (pp != ap) train(u_, e[prov], pp == taken);
    } else {
      train(base_, baseIdx(pc), taken);
    }
    push(pc, taken);
  }
};

REGISTER_PREDICTOR("mine", MyPredictor);
