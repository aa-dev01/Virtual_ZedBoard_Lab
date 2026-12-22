// PL-mode user-RTL shim: the private model ABI on top of one Verilated design.
//
// tools/user_rtl.py generates the design-specific half before including this file:
//   using Root = Vvzlab_user___024root;
//   struct Design {
//     kIdentity, kTier, kCapabilities, kPmodOe, kNbaMask, kHasLeds, kHasPmod, kHasPmodOut, kHasVga
//     static uint8_t leds(const Root&), hsync(const Root&), vsync(const Root&);
//     static uint32_t pmod_out(const Root&), rgb12(const Root&);
//     static void apply(Root&, const vzlab_model_inputs&, uint32_t pmod_in);
//     static void set_clk(Root&, uint8_t);               // no-op without a clock port
//     static void copy_state(Root& dst, const Root& src); // Tier 3b only
//     static void clear_clk_edges(Root&);                 // Tier 3 only
//   };
//
// Execution tiers, chosen by _analyze_verilated_root():
//   3b  pure posedge design, scalar state: eval_nba() on a stack copy the compiler keeps in registers
//   3a  pure posedge design with arrays:   eval_nba() on the model itself
//   1.5 any other clocked design:          ico/act/nba loop per edge, no Verilator dispatch
//   1   $fatal/$display/$time or no clock: full Vvzlab_user::eval() per edge
#pragma once
#include "model/private_abi.h"
#include "model/user_shim_common.hpp"

namespace {

constexpr bool kTier3 = Design::kTier == VZLAB_BATCH_TIER_3A || Design::kTier == VZLAB_BATCH_TIER_3B;

void write_outputs(const Root& s, vzlab_model_outputs* out, vzlab_model_ext_outputs* ext_out) noexcept {
    *out = vzlab_model_outputs{};
    out->leds = Design::leds(s);
    if (ext_out != nullptr) {
        *ext_out = vzlab_model_ext_outputs{Design::pmod_out(s), Design::kPmodOe, Design::rgb12(s),
                                           Design::hsync(s), Design::vsync(s),
                                           Design::kHasPmod, Design::kHasVga};
    }
}

void eval_common(Model& m, uint64_t t, const vzlab_model_inputs& in, const vzlab_model_ext_inputs* ext_in,
                 vzlab_model_outputs* out, vzlab_model_ext_outputs* ext_out) {
    m.require_healthy("model is in fatal error state");
    m.context.time(t);
    Design::apply(*m.rtl->rootp, in, ext_in != nullptr ? ext_in->pmod_in : 0u);
    m.rtl->eval();
    write_outputs(*m.rtl->rootp, out, ext_out);
}

// Everything one step_batch() call shares with its kernels.
struct Batch {
    Model& m;
    uint64_t t_start, half_ps, max_cycles;
    bool break_on_led, break_on_pmod;
    vzlab_model_inputs in; // clk held low
    uint32_t pmod_in;
    vzlab_vga_bulk_state* bulk;
    vzlab_vga_edge_cb vga_cb;
    void* vga_ctx;
    vzlab_pmod_change_cb pmod_cb;
    void* pmod_ctx;
    uint64_t (&led_high)[8];
    uint64_t done{0};
    uint32_t stop_reason{VZLAB_BATCH_STOP_LIMIT};
    bool pmod_in_changed{false}; // the kernel stopped so the new input can be applied

    uint64_t fall_time(uint64_t cycles) const noexcept { return t_start + cycles * 2u * half_ps; }
    uint64_t rise_time(uint64_t cycle) const noexcept { return fall_time(cycle) + half_ps; }

    void add_led_run(uint8_t leds, uint64_t cycles) noexcept {
        if (cycles == 0u || leds == 0u) return;
        for (unsigned bit = 0u; bit < 8u; ++bit)
            if (((leds >> bit) & 1u) != 0u) led_high[bit] += cycles;
    }
};

// --- Steppers: run one full clock cycle of `s` -------------------------------------------------
// kTwoPhase steppers expose the state after the rising edge as well. Steppers are templates because
// Verilator leaves out the trigger members and phase functions a design does not need.

template <class S>
struct NbaStepper {
    static constexpr bool kTwoPhase = false;
    static void prepare(S& s) noexcept { Design::set_clk(s, 1u); }
    static void rise(Batch&, S& s, uint64_t) {
        s.__VnbaTriggered[0U] = Design::kNbaMask;
        Vvzlab_user___024root___eval_nba(&s);
    }
    static void fall(Batch&, S&, uint64_t) noexcept {}
    static bool pmod_in_changed(Batch& b, S&, uint8_t) noexcept { return b.pmod_in_changed = true; }
};

template <class S>
struct EdgeStepper {
    static constexpr bool kTwoPhase = true;
    static constexpr uint32_t kMaxIterations = 10000u;
    static void prepare(S&) noexcept {}
    static void check(uint32_t iterations, const char* message) {
        if (VL_UNLIKELY(iterations > kMaxIterations)) throw std::runtime_error(message);
    }
    static void edge(S& s, uint8_t clk) {
        Design::set_clk(s, clk);
        uint32_t ico = 0u;
        while (Vvzlab_user___024root___eval_ico(&s, static_cast<CData>(++ico == 1u)))
            check(ico, "ICO evaluation did not converge");
        uint32_t nba = 0u;
        do {
            uint32_t act = 0u;
            while (Vvzlab_user___024root___eval_act(&s)) check(++act, "ACT evaluation did not converge");
            check(++nba, "NBA evaluation did not converge");
        } while (Vvzlab_user___024root___eval_nba(&s));
    }
    __attribute__((noinline, flatten)) static void shared_edge(S& s, uint8_t clk) { edge(s, clk); }
    // LED-only designs have a single kernel, so the design is inlined into it (twice as fast for a
    // handful of flops). With Pmod or VGA kernels one shared copy compiles and runs faster.
    static constexpr bool kInline = !Design::kHasVga && !Design::kHasPmodOut;
    static void step(S& s, uint8_t clk) { kInline ? edge(s, clk) : shared_edge(s, clk); }
    static void rise(Batch&, S& s, uint64_t) { step(s, 1u); }
    static void fall(Batch&, S& s, uint64_t) { step(s, 0u); }
    static bool pmod_in_changed(Batch& b, S&, uint8_t) noexcept { return b.pmod_in_changed = true; }
};

struct FullStepper {
    static constexpr bool kTwoPhase = true;
    static void prepare(Root&) noexcept {}
    // noinline keeps the flattened kernel from swallowing all of Vvzlab_user::eval().
    __attribute__((noinline)) static void edge(Batch& b, Root& s, uint64_t t, uint8_t clk) {
        b.m.context.time(t);
        Design::set_clk(s, clk);
        b.m.rtl->eval();
        b.m.require_healthy("model entered fatal error state");
    }
    static void rise(Batch& b, Root& s, uint64_t t) { edge(b, s, t, 1u); }
    static void fall(Batch& b, Root& s, uint64_t t) { edge(b, s, t, 0u); }
    __attribute__((noinline)) static bool pmod_in_changed(Batch& b, Root& s, uint8_t clk) {
        vzlab_model_inputs in = b.in;
        in.clk = clk;
        Design::apply(s, in, b.pmod_in);
        b.m.rtl->eval();
        return false;
    }
};

// --- Observers: what a kernel does with the pins after each cycle -------------------------------

// Counts high cycles per LED in runs; with break_on_led the first change also stops the batch.
struct LedMeter {
    uint8_t current;
    uint64_t run{0};

    explicit LedMeter(const Root& s) noexcept : current(Design::leds(s)) {}
    bool sample(Batch& b, const Root& s) noexcept {
        if constexpr (Design::kHasLeds) {
            const uint8_t leds = Design::leds(s);
            if (VL_UNLIKELY(leds != current)) {
                b.add_led_run(current, run);
                current = leds;
                run = 1u;
                if (b.break_on_led) b.stop_reason = VZLAB_BATCH_STOP_LED;
                return b.break_on_led;
            }
            ++run;
        }
        return false;
    }
    void finish(Batch& b) noexcept { b.add_led_run(current, run); }
};

// Reports Pmod output changes; returns true when the batch has to stop.
template <class Stepper>
struct PmodWatch {
    uint32_t previous;

    explicit PmodWatch(const Root& s) noexcept : previous(Design::pmod_out(s)) {}
    bool sample(Batch& b, Root& s, uint64_t t, uint8_t clk) {
        const uint32_t pins = Design::pmod_out(s);
        if (VL_LIKELY(pins == previous)) return false;
        previous = pins;
        bool stop = false;
        if (b.pmod_cb != nullptr) {
            const uint32_t old_in = b.pmod_in;
            uint32_t next_in = old_in;
            const int rc = b.pmod_cb(b.pmod_ctx, t, pins, Design::kPmodOe, &next_in);
            b.pmod_in = next_in;
            if (rc != 0) {
                b.stop_reason = VZLAB_BATCH_STOP_PMOD;
                return true;
            }
            if (next_in != old_in) stop = Stepper::pmod_in_changed(b, s, clk);
        }
        if (!stop && b.break_on_pmod) {
            b.stop_reason = VZLAB_BATCH_STOP_PMOD;
            stop = true;
        }
        return stop;
    }
};

struct VgaPins {
    uint32_t rgb;
    uint8_t hs, vs;
    static VgaPins read(const Root& s) noexcept { return {Design::rgb12(s), Design::hsync(s), Design::vsync(s)}; }
};

// One cycle plus LED and Pmod observation. `Pmod` is false when nobody listens to the pins.
template <class Stepper, bool Pmod>
inline bool step_cycle(Batch& b, Root& s, uint64_t cycle, LedMeter& led, PmodWatch<Stepper>& pmod) {
    bool stop = false;
    Stepper::rise(b, s, b.rise_time(cycle));
    if constexpr (Pmod) stop |= pmod.sample(b, s, b.rise_time(cycle), 1u);
    if constexpr (Stepper::kTwoPhase) {
        Stepper::fall(b, s, b.fall_time(cycle + 1u));
        if constexpr (Pmod) stop |= pmod.sample(b, s, b.fall_time(cycle + 1u), 0u);
    }
    stop |= led.sample(b, s);
    return stop;
}

template <class Stepper, bool Pmod>
inline void run_plain(Batch& b, Root& s) {
    LedMeter led(s);
    PmodWatch<Stepper> pmod(s);
    const uint64_t first = b.done, end = b.max_cycles;
    uint64_t i = first;
    while (i < end) {
        const bool stop = step_cycle<Stepper, Pmod>(b, s, i, led, pmod);
        ++i;
        if (VL_UNLIKELY(stop)) break;
    }
    b.done = i;
    led.finish(b);
}

// VGA pins are sampled as a flop on the monitor side would see them: the value held *before*
// each rising edge. Inside a line with steady syncs the pixels go straight into bulk->row_buf;
// every other cycle is reported through vga_cb (or stops the batch when there is none).
template <class Stepper, bool Pmod>
inline void run_vga(Batch& b, Root& s) {
    LedMeter led(s);
    PmodWatch<Stepper> pmod(s);
    vzlab_vga_bulk_state* const bulk = b.bulk;
    VgaPins held = bulk != nullptr ? VgaPins{bulk->held_rgb12, bulk->held_hs, bulk->held_vs} : VgaPins::read(s);
    uint64_t done = b.done;
    bool stop = false;
    while (!stop && done < b.max_cycles) {
        if (bulk != nullptr && bulk->active != 0u) {
            uint16_t* const row = bulk->row_buf;
            const uint16_t* const sample_clks = bulk->sample_clks;
            const uint32_t samples = (row != nullptr && sample_clks != nullptr) ? bulk->sample_count : 0u;
            const uint8_t expected_hs = bulk->expected_hs, expected_vs = bulk->expected_vs;
            uint32_t pixel = bulk->px_idx, clk = bulk->clk_in_line, previous_rgb = bulk->prev_rgb12;
            uint8_t nonblack = bulk->row_nonblack;
            uint32_t next_sample = pixel < samples ? sample_clks[pixel] : UINT32_MAX;
            const uint64_t line_left = bulk->max_clk_in_line > clk ? bulk->max_clk_in_line - clk : 0u;
            const uint64_t end = done + std::min(b.max_cycles - done, line_left);
            while (done < end && VL_LIKELY(held.hs == expected_hs && held.vs == expected_vs)) {
                stop = step_cycle<Stepper, Pmod>(b, s, done, led, pmod);
                ++done;
                if (VL_UNLIKELY(++clk == next_sample)) {
                    row[pixel] = static_cast<uint16_t>(held.rgb);
                    nonblack |= static_cast<uint8_t>(held.rgb != 0u);
                    ++pixel;
                    next_sample = pixel < samples ? sample_clks[pixel] : UINT32_MAX;
                }
                previous_rgb = held.rgb;
                held = VgaPins::read(s);
                if (VL_UNLIKELY(stop)) break;
            }
            bulk->px_idx = pixel;
            bulk->clk_in_line = clk;
            bulk->prev_rgb12 = previous_rgb;
            bulk->row_nonblack = nonblack;
            bulk->held_rgb12 = held.rgb;
            bulk->held_hs = held.hs;
            bulk->held_vs = held.vs;
            if (stop || done >= b.max_cycles) break;
        }
        if (b.vga_cb == nullptr) {
            b.stop_reason = VZLAB_BATCH_STOP_VGA_EDGE;
            break;
        }
        const VgaPins edge = held;
        const uint64_t rise = b.rise_time(done);
        stop = step_cycle<Stepper, Pmod>(b, s, done, led, pmod);
        ++done;
        held = VgaPins::read(s);
        if (bulk != nullptr) {
            bulk->held_rgb12 = held.rgb;
            bulk->held_hs = held.hs;
            bulk->held_vs = held.vs;
        }
        if (b.vga_cb(b.vga_ctx, rise, edge.rgb, edge.hs, edge.vs) != 0) {
            if (b.stop_reason == VZLAB_BATCH_STOP_LIMIT) b.stop_reason = VZLAB_BATCH_STOP_VGA_EDGE;
            stop = true;
        }
    }
    b.done = done;
    led.finish(b);
}

// noinline + flatten: each kernel becomes one self-contained loop around the inlined design.
template <class Stepper, bool Vga, bool Pmod>
__attribute__((noinline, flatten)) void run_kernel(Batch& b, Root& model) {
    const auto run = [&b](Root& s) __attribute__((always_inline)) {
        Stepper::prepare(s);
        if constexpr (Vga) run_vga<Stepper, Pmod>(b, s);
        else run_plain<Stepper, Pmod>(b, s);
    };
    if constexpr (Design::kTier == VZLAB_BATCH_TIER_3B) {
        Root shadow(model.vlSymsp, "");
        Design::copy_state(shadow, model);
        run(shadow);
        Design::copy_state(model, shadow);
    } else {
        run(model);
    }
}

template <class Stepper>
void run_batch(Batch& b, Root& s) {
    if constexpr (Design::kHasVga) {
        if (b.bulk != nullptr || b.vga_cb != nullptr) return run_kernel<Stepper, true, Design::kHasPmodOut>(b, s);
    }
    if constexpr (Design::kHasPmodOut) {
        if (b.pmod_cb != nullptr || b.break_on_pmod) return run_kernel<Stepper, false, true>(b, s);
    }
    run_kernel<Stepper, false, false>(b, s);
}

template <class S>
void run_segment(Batch& b, S& s) {
    if constexpr (kTier3) {
        run_batch<NbaStepper<S>>(b, s);
        // The kernel never lowered clk; leave the model as Verilator would after a falling edge.
        Design::set_clk(s, 0u);
        Design::clear_clk_edges(s);
        s.__VnbaTriggered[0U] = 0u;
        s.__VactTriggered[0U] = 0u;
    } else if constexpr (Design::kTier == VZLAB_BATCH_TIER_1_5) {
        run_batch<EdgeStepper<S>>(b, s);
    } else {
        run_batch<FullStepper>(b, s);
    }
}

// --- Private ABI --------------------------------------------------------------------------------

void* create_seeded(uint32_t mode, uint32_t seed, char* error, size_t n) {
    void* model = nullptr;
    guarded(error, n, "unknown model construction failure", [&] {
        if (!valid_seed(mode, seed)) throw std::runtime_error("invalid initialization mode/seed");
        model = std::make_unique<Model>(mode, seed).release();
    }, [] {});
    return model;
}
void* create(char* error, size_t n) { return create_seeded(1u, 1u, error, n); }
void destroy(void* opaque) { std::unique_ptr<Model>{static_cast<Model*>(opaque)}.reset(); }

int eval_ext(void* opaque, uint64_t t, const vzlab_model_inputs* in, const vzlab_model_ext_inputs* ext_in,
             vzlab_model_outputs* out, vzlab_model_ext_outputs* ext_out, char* error, size_t capacity) {
    return guarded(error, capacity, "unknown model evaluation failure", [&] {
        if (opaque == nullptr || in == nullptr || out == nullptr) throw std::runtime_error("null model pointer");
        eval_common(*static_cast<Model*>(opaque), t, *in, ext_in, out, ext_out);
    }, [&] { clear(out); clear(ext_out); });
}
int eval(void* opaque, uint64_t t, const vzlab_model_inputs* in, vzlab_model_outputs* out, char* error, size_t n) {
    return eval_ext(opaque, t, in, nullptr, out, nullptr, error, n);
}

int step_batch(void* opaque, uint64_t t_start_ps, uint64_t half_period_ps, uint64_t max_cycles, uint32_t flags,
               const vzlab_model_inputs* in, const vzlab_model_ext_inputs* ext_in,
               vzlab_model_outputs* out, vzlab_model_ext_outputs* ext_out,
               vzlab_vga_bulk_state* vga_bulk, vzlab_vga_edge_cb vga_cb, void* vga_ctx,
               vzlab_pmod_change_cb pmod_cb, void* pmod_ctx,
               vzlab_model_batch_result* result, char* error, size_t capacity) {
    return guarded(error, capacity, "unknown model batch evaluation failure", [&] {
        if (opaque == nullptr || in == nullptr || out == nullptr || result == nullptr || half_period_ps == 0u)
            throw std::runtime_error("invalid batch arguments");
        *result = vzlab_model_batch_result{};
        auto& m = *static_cast<Model*>(opaque);
        Root& root = *m.rtl->rootp;
        Batch b{.m = m, .t_start = t_start_ps, .half_ps = half_period_ps, .max_cycles = max_cycles,
                .break_on_led = (flags & VZLAB_BATCH_FLAG_BREAK_ON_LED) != 0u,
                .break_on_pmod = (flags & VZLAB_BATCH_FLAG_BREAK_ON_PMOD) != 0u,
                .in = *in, .pmod_in = ext_in != nullptr ? ext_in->pmod_in : 0u,
                .bulk = vga_bulk, .vga_cb = vga_cb, .vga_ctx = vga_ctx,
                .pmod_cb = pmod_cb, .pmod_ctx = pmod_ctx, .led_high = result->led_high_cycles};
        b.in.clk = 0u;
        eval_common(m, t_start_ps, b.in, ext_in, out, ext_out);
        while (b.done < max_cycles) {
            b.pmod_in_changed = false;
            run_segment(b, root);
            if (!b.pmod_in_changed) break;
            const vzlab_model_ext_inputs next{b.pmod_in};
            eval_common(m, b.fall_time(b.done), b.in, &next, out, ext_out);
            if (b.stop_reason != VZLAB_BATCH_STOP_LIMIT) break;
        }
        m.context.time(b.fall_time(b.done));
        write_outputs(root, out, ext_out);
        result->cycles_run = b.done;
        result->stop_reason = b.stop_reason;
    }, [&] {
        if (result != nullptr) result->stop_reason = VZLAB_BATCH_STOP_FATAL;
        clear(out);
        clear(ext_out);
    });
}

const vzlab_model_api api{2u, sizeof(vzlab_model_api), Design::kIdentity, create, destroy, eval, create_seeded};
const vzlab_model_ext_api ext_api{VZLAB_MODEL_EXT_ABI_MAJOR, sizeof(vzlab_model_ext_api), Design::kCapabilities, 0u,
                                  eval_ext};
const vzlab_model_batch_api batch_api{VZLAB_MODEL_BATCH_ABI_MAJOR, sizeof(vzlab_model_batch_api), Design::kTier, 0u,
                                      step_batch};

} // namespace

#define VZLAB_EXPORT extern "C" __attribute__((visibility("default")))
VZLAB_EXPORT const vzlab_model_api* vzlab_model_entry_v1(void) { return &api; }
VZLAB_EXPORT const vzlab_model_ext_api* vzlab_model_ext_entry_v1(void) { return &ext_api; }
VZLAB_EXPORT const vzlab_model_batch_api* vzlab_model_batch_entry_v1(void) { return &batch_api; }
#undef VZLAB_EXPORT
