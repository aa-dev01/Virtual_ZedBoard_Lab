#ifndef VZLAB_USER_RTL_SHIM_COMMON_HPP
#define VZLAB_USER_RTL_SHIM_COMMON_HPP

#include "arm/model_abi.h"
#include "model/private_abi.h"

#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>

#if defined(__GNUC__) || defined(__clang__)
#define VZLAB_UNLIKELY(x) __builtin_expect(static_cast<bool>(x), 0)
#define VZLAB_ALWAYS_INLINE __attribute__((always_inline)) inline
#define VZLAB_HOT_KERNEL __attribute__((noinline, flatten))
#else
#define VZLAB_UNLIKELY(x) static_cast<bool>(x)
#define VZLAB_ALWAYS_INLINE inline
#define VZLAB_HOT_KERNEL
#endif

#ifdef VZLAB_SHIM_DEFINE_VL_FATAL
__attribute__((visibility("hidden"))) void vl_fatal(const char* filename,
                                                    int linenum,
                                                    const char* hier,
                                                    const char* msg) VL_MT_UNSAFE {
    (void)hier;
    if (VerilatedContext* ctx = Verilated::threadContextp()) {
        ctx->gotError(true);
        ctx->gotFinish(true);
    }
    Verilated::runFlushCallbacks();
    const char* file_s = (filename != nullptr && filename[0] != '\0') ? filename : "<rtl>";
    const char* msg_s = (msg != nullptr && msg[0] != '\0') ? msg : "Verilog $fatal";
    throw std::runtime_error(std::string(file_s) + ":" + std::to_string(linenum) + ": " + msg_s);
}
#endif

namespace vzlab::user_shim {

inline void write_msg(char* out, size_t capacity, const char* text) noexcept {
    if (out != nullptr && capacity > 0u) std::snprintf(out, capacity, "%s", text);
}

template <typename ContextT, typename TopT>
struct ModelHolder {
    ContextT context;
    std::unique_ptr<TopT> rtl;

    explicit ModelHolder(uint32_t mode = 1u, uint32_t seed = 1u) {
        context.threads(1);
        context.randReset(static_cast<int>(mode));
        context.randSeed(static_cast<int>(seed));
        rtl = std::make_unique<TopT>(&context);
    }
    ~ModelHolder() {
        try {
            if (rtl) rtl->final();
        } catch (...) {
        }
    }
    ModelHolder(const ModelHolder&) = delete;
    ModelHolder& operator=(const ModelHolder&) = delete;
};

VZLAB_ALWAYS_INLINE void add_led_run(uint64_t (&led_high)[8], uint8_t led_val, uint64_t count) noexcept {
    if (count == 0u || led_val == 0u) return;
    for (unsigned b = 0u; b < 8u; ++b) {
        if (((led_val >> b) & 1u) != 0u) led_high[b] += count;
    }
}

template <bool HasLeds>
struct LedTracker {
    bool break_on_led = false;
    uint8_t initial_led = 0u, last_led = 0u, run_led = 0u;
    uint64_t run_len = 0u;

    VZLAB_ALWAYS_INLINE void init(uint8_t led0, bool break_flag) noexcept {
        if constexpr (HasLeds) {
            break_on_led = break_flag;
            initial_led = last_led = run_led = led0;
            run_len = 0u;
        } else {
            (void)led0; (void)break_flag;
        }
    }

    VZLAB_ALWAYS_INLINE void step(uint8_t cur_led, uint64_t (&led_high)[8],
                                  uint32_t& stop_reason, bool& stopped) noexcept {
        if constexpr (HasLeds) {
            if (break_on_led) {
                if (VZLAB_UNLIKELY(cur_led != initial_led)) {
                    last_led = cur_led;
                    if (stop_reason == VZLAB_BATCH_STOP_LIMIT) stop_reason = VZLAB_BATCH_STOP_LED;
                    stopped = true;
                }
            } else {
                if (VZLAB_UNLIKELY(cur_led != run_led)) {
                    add_led_run(led_high, run_led, run_len);
                    run_led = cur_led;
                    run_len = 0u;
                }
                ++run_len;
            }
        } else {
            (void)cur_led; (void)led_high; (void)stop_reason; (void)stopped;
        }
    }

    VZLAB_ALWAYS_INLINE void flush(uint64_t done, uint64_t (&led_high)[8]) const noexcept {
        if constexpr (HasLeds) {
            if (break_on_led) {
                if (done > 0u && last_led != initial_led) {
                    add_led_run(led_high, initial_led, done - 1u);
                    add_led_run(led_high, last_led, 1u);
                } else {
                    add_led_run(led_high, initial_led, done);
                }
            } else {
                add_led_run(led_high, run_led, run_len);
            }
        } else {
            (void)done; (void)led_high;
        }
    }
};

template <bool HasPmodOut, uint32_t PmodOeMask>
struct PmodTracker {
    uint32_t prev_out = 0u;

    VZLAB_ALWAYS_INLINE void init(uint32_t initial_out) noexcept {
        if constexpr (HasPmodOut) prev_out = initial_out;
        else (void)initial_out;
    }

    VZLAB_ALWAYS_INLINE bool check(uint32_t cur_out, uint64_t edge_t_ps, bool break_on_pmod,
                                   vzlab_pmod_change_cb pmod_cb, void* pmod_ctx,
                                   uint32_t& cur_pmod_in, uint32_t& stop_reason, bool& stopped) noexcept {
        if constexpr (!HasPmodOut) {
            (void)cur_out; (void)edge_t_ps; (void)break_on_pmod; (void)pmod_cb;
            (void)pmod_ctx; (void)cur_pmod_in; (void)stop_reason; (void)stopped;
            return false;
        } else {
            if (!VZLAB_UNLIKELY(cur_out != prev_out)) return false;
            prev_out = cur_out;
            bool in_changed = false;
            if (pmod_cb != nullptr) {
                const uint32_t old_in = cur_pmod_in;
                if (pmod_cb(pmod_ctx, edge_t_ps, cur_out, PmodOeMask, &cur_pmod_in) != 0) {
                    if (stop_reason == VZLAB_BATCH_STOP_LIMIT) stop_reason = VZLAB_BATCH_STOP_PMOD;
                    stopped = true;
                } else if (cur_pmod_in != old_in) {
                    in_changed = true;
                }
            }
            if (!stopped && break_on_pmod) {
                if (stop_reason == VZLAB_BATCH_STOP_LIMIT) stop_reason = VZLAB_BATCH_STOP_PMOD;
                stopped = true;
            }
            return in_changed;
        }
    }
};

VZLAB_ALWAYS_INLINE void update_vga_single_cycle(vzlab_vga_bulk_state* vga_bulk,
                                                 vzlab_vga_edge_cb vga_cb, void* vga_ctx,
                                                 uint64_t rise_t, uint32_t post_rgb,
                                                 uint8_t post_hs, uint8_t post_vs,
                                                 uint32_t& held_rgb, uint8_t& held_hs, uint8_t& held_vs,
                                                 uint32_t& stop_reason, bool& stopped) noexcept {
    if (vga_bulk != nullptr && vga_bulk->active != 0u &&
        held_hs == vga_bulk->expected_hs && held_vs == vga_bulk->expected_vs &&
        vga_bulk->clk_in_line < vga_bulk->max_clk_in_line) {
        ++vga_bulk->clk_in_line;
        if (vga_bulk->row_buf != nullptr && vga_bulk->sample_clks != nullptr &&
            vga_bulk->px_idx < vga_bulk->sample_count &&
            vga_bulk->clk_in_line == static_cast<uint32_t>(vga_bulk->sample_clks[vga_bulk->px_idx])) {
            vga_bulk->row_buf[vga_bulk->px_idx] = static_cast<uint16_t>(held_rgb);
            if (held_rgb != 0u) vga_bulk->row_nonblack = 1u;
            ++vga_bulk->px_idx;
        }
        vga_bulk->prev_rgb12 = held_rgb;
        vga_bulk->held_rgb12 = post_rgb;
        vga_bulk->held_hs = post_hs;
        vga_bulk->held_vs = post_vs;
    } else if (vga_cb != nullptr) {
        if (vga_bulk != nullptr) {
            vga_bulk->prev_rgb12 = held_rgb;
            vga_bulk->held_rgb12 = post_rgb;
            vga_bulk->held_hs = post_hs;
            vga_bulk->held_vs = post_vs;
        }
        if (vga_cb(vga_ctx, rise_t, held_rgb, held_hs, held_vs) != 0) {
            if (stop_reason == VZLAB_BATCH_STOP_LIMIT) stop_reason = VZLAB_BATCH_STOP_VGA_EDGE;
            stopped = true;
        }
    } else if (vga_bulk != nullptr) {
        vga_bulk->prev_rgb12 = held_rgb;
        vga_bulk->held_rgb12 = post_rgb;
        vga_bulk->held_hs = post_hs;
        vga_bulk->held_vs = post_vs;
        if (stop_reason == VZLAB_BATCH_STOP_LIMIT) stop_reason = VZLAB_BATCH_STOP_VGA_EDGE;
        stopped = true;
    }
    held_rgb = post_rgb;
    held_hs = post_hs;
    held_vs = post_vs;
}

template <typename Policy>
class PlShim {
public:
    using ContextT = typename Policy::ContextT;
    using TopT = typename Policy::TopT;
    using RootT = typename Policy::RootT;
    using Holder = ModelHolder<ContextT, TopT>;

    static constexpr uint32_t kTier = Policy::kTier;
    static constexpr bool kHasLeds = Policy::kHasLeds;
    static constexpr bool kHasPmod = Policy::kHasPmod;
    static constexpr bool kHasPmodOut = Policy::kHasPmodOut;
    static constexpr bool kHasVga = Policy::kHasVga;
    static constexpr uint32_t kPmodOeMask = Policy::kPmodOeMask;

    template <typename State>
    VZLAB_ALWAYS_INLINE static void write_outputs(const State& s, vzlab_model_outputs* out,
                                                  vzlab_model_ext_outputs* ext_out) noexcept {
        std::memset(out, 0, sizeof(*out));
        out->leds = Policy::read_leds(s);
        if (ext_out != nullptr) {
            std::memset(ext_out, 0, sizeof(*ext_out));
            ext_out->pmod_out = Policy::read_pmod_out(s);
            ext_out->pmod_oe = kPmodOeMask;
            ext_out->vga_rgb = Policy::read_vga_rgb(s);
            ext_out->vga_hsync = Policy::read_vga_hs(s);
            ext_out->vga_vsync = Policy::read_vga_vs(s);
            ext_out->has_pmod = kHasPmod ? 1u : 0u;
            ext_out->has_vga = kHasVga ? 1u : 0u;
        }
    }

    static void eval_common(Holder& m, uint64_t t, const vzlab_model_inputs* in,
                            const vzlab_model_ext_inputs* ext_in, vzlab_model_outputs* out,
                            vzlab_model_ext_outputs* ext_out) {
        if (VZLAB_UNLIKELY(m.context.gotError())) throw std::runtime_error("model is in fatal error state");
        auto& r = *m.rtl;
        m.context.time(t);
        Policy::apply_inputs(r, in, ext_in);
        r.eval();
        write_outputs(r, out, ext_out);
    }

    static void* create(char* error, size_t n) {
        try { return new Holder; }
        catch (const std::exception& e) { write_msg(error, n, e.what()); return nullptr; }
        catch (...) { write_msg(error, n, "unknown model construction failure"); return nullptr; }
    }

    static void* create_seeded(uint32_t mode, uint32_t seed, char* error, size_t n) {
        try {
            if (mode > 2u || seed > static_cast<uint32_t>(INT32_MAX)) {
                write_msg(error, n, "invalid initialization mode/seed");
                return nullptr;
            }
            return new Holder(mode, seed);
        } catch (const std::exception& e) { write_msg(error, n, e.what()); return nullptr; }
        catch (...) { write_msg(error, n, "unknown seeded model construction failure"); return nullptr; }
    }

    static void destroy(void* opaque) { delete static_cast<Holder*>(opaque); }

    static int eval(void* opaque, uint64_t t, const vzlab_model_inputs* in,
                    vzlab_model_outputs* out, char* error, size_t n) {
        return eval_ext(opaque, t, in, nullptr, out, nullptr, error, n);
    }

    static int eval_ext(void* opaque, uint64_t t, const vzlab_model_inputs* in,
                        const vzlab_model_ext_inputs* ext_in, vzlab_model_outputs* out,
                        vzlab_model_ext_outputs* ext_out, char* error, size_t capacity) {
        try {
            if (opaque == nullptr || in == nullptr || out == nullptr) {
                write_msg(error, capacity, "null model pointer");
                return -1;
            }
            eval_common(*static_cast<Holder*>(opaque), t, in, ext_in, out, ext_out);
            return 0;
        } catch (const std::exception& e) {
            if (out != nullptr) std::memset(out, 0, sizeof(*out));
            if (ext_out != nullptr) std::memset(ext_out, 0, sizeof(*ext_out));
            write_msg(error, capacity, e.what());
            return -1;
        } catch (...) {
            if (out != nullptr) std::memset(out, 0, sizeof(*out));
            if (ext_out != nullptr) std::memset(ext_out, 0, sizeof(*ext_out));
            write_msg(error, capacity, "unknown model evaluation failure");
            return -1;
        }
    }

private:
    template <typename Fn>
    VZLAB_ALWAYS_INLINE static uint64_t with_tier3_state(RootT* const __restrict rp, Fn&& fn) noexcept {
        if constexpr (kTier == VZLAB_BATCH_TIER_3B) {
            RootT local(rp->vlSymsp, "");
            Policy::copy_sra_state(local, *rp);
            Policy::set_clk(local, 1u);
            const uint64_t done = fn(local);
            Policy::copy_sra_state(*rp, local);
            return done;
        } else {
            RootT& local = *rp;
            Policy::set_clk(local, 1u);
            return fn(local);
        }
    }

    VZLAB_HOT_KERNEL static uint64_t run_tier3_plain(RootT* const __restrict rp, uint64_t max_cycles,
                                                     bool break_on_led, uint64_t (&led_high)[8],
                                                     uint32_t& stop_reason) noexcept {
        stop_reason = VZLAB_BATCH_STOP_LIMIT;
        return with_tier3_state(rp, [&](RootT& local) noexcept -> uint64_t {
            if constexpr (!kHasLeds) {
                (void)break_on_led; (void)led_high;
                for (uint64_t i = 0u; i < max_cycles; ++i) Policy::step_nba(local);
                return max_cycles;
            } else {
                const uint8_t initial_led = Policy::read_leds(local);
                if (break_on_led) {
                    uint64_t done = 0u;
                    uint8_t last_led = initial_led;
                    for (uint64_t i = 0u; i < max_cycles; ++i) {
                        Policy::step_nba(local);
                        done = i + 1u;
                        last_led = Policy::read_leds(local);
                        if (VZLAB_UNLIKELY(last_led != initial_led)) {
                            stop_reason = VZLAB_BATCH_STOP_LED;
                            break;
                        }
                    }
                    if (done > 0u && last_led != initial_led) {
                        add_led_run(led_high, initial_led, done - 1u);
                        add_led_run(led_high, last_led, 1u);
                    } else {
                        add_led_run(led_high, initial_led, done);
                    }
                    return done;
                }
                uint8_t run_led = initial_led;
                uint64_t run_len = 0u;
                for (uint64_t i = 0u; i < max_cycles; ++i) {
                    Policy::step_nba(local);
                    const uint8_t cur_led = Policy::read_leds(local);
                    if (VZLAB_UNLIKELY(cur_led != run_led)) {
                        add_led_run(led_high, run_led, run_len);
                        run_led = cur_led;
                        run_len = 0u;
                    }
                    ++run_len;
                }
                add_led_run(led_high, run_led, run_len);
                return max_cycles;
            }
        });
    }

    VZLAB_HOT_KERNEL static uint64_t run_tier3_pmod(RootT* const __restrict rp, uint64_t t_start_ps,
                                                    uint64_t half_period_ps, uint64_t max_cycles,
                                                    uint32_t flags, uint32_t& cur_pmod_in,
                                                    bool& pmod_in_changed, vzlab_pmod_change_cb pmod_cb,
                                                    void* pmod_ctx, uint64_t (&led_high)[8],
                                                    uint32_t& stop_reason) noexcept {
        stop_reason = VZLAB_BATCH_STOP_LIMIT;
        pmod_in_changed = false;
        const uint64_t cycle_ps = 2ULL * half_period_ps;
        const bool break_on_led = (flags & VZLAB_BATCH_FLAG_BREAK_ON_LED) != 0u;
        const bool break_on_pmod = (flags & VZLAB_BATCH_FLAG_BREAK_ON_PMOD) != 0u;
        return with_tier3_state(rp, [&](RootT& local) noexcept -> uint64_t {
            LedTracker<kHasLeds> leds;
            leds.init(Policy::read_leds(local), break_on_led);
            PmodTracker<kHasPmodOut, kPmodOeMask> pmod;
            pmod.init(Policy::read_pmod_out(local));
            uint64_t done = 0u;
            for (uint64_t i = 0u; i < max_cycles; ++i) {
                Policy::step_nba(local);
                const uint64_t rise_t = t_start_ps + i * cycle_ps + half_period_ps;
                done = i + 1u;
                bool stopped = false;
                if (pmod.check(Policy::read_pmod_out(local), rise_t, break_on_pmod,
                               pmod_cb, pmod_ctx, cur_pmod_in, stop_reason, stopped)) {
                    pmod_in_changed = true;
                    stopped = true;
                }
                leds.step(Policy::read_leds(local), led_high, stop_reason, stopped);
                if (VZLAB_UNLIKELY(stopped)) break;
            }
            leds.flush(done, led_high);
            return done;
        });
    }

    VZLAB_HOT_KERNEL static uint64_t run_tier3_vga(RootT* const __restrict rp, uint64_t t_start_ps,
                                                   uint64_t half_period_ps, uint64_t max_cycles,
                                                   uint32_t flags, vzlab_vga_bulk_state* const __restrict vga_bulk,
                                                   vzlab_vga_edge_cb vga_cb, void* vga_ctx,
                                                   uint32_t& cur_pmod_in, bool& pmod_in_changed,
                                                   vzlab_pmod_change_cb pmod_cb, void* pmod_ctx,
                                                   uint64_t (&led_high)[8], uint32_t& stop_reason) noexcept {
        stop_reason = VZLAB_BATCH_STOP_LIMIT;
        pmod_in_changed = false;
        const uint64_t cycle_ps = 2ULL * half_period_ps;
        const bool break_on_led = (flags & VZLAB_BATCH_FLAG_BREAK_ON_LED) != 0u;
        const bool break_on_pmod = (flags & VZLAB_BATCH_FLAG_BREAK_ON_PMOD) != 0u;
        return with_tier3_state(rp, [&](RootT& local) noexcept -> uint64_t {
            LedTracker<kHasLeds> leds;
            leds.init(Policy::read_leds(local), break_on_led);
            PmodTracker<kHasPmodOut, kPmodOeMask> pmod;
            pmod.init(Policy::read_pmod_out(local));
            uint32_t standalone_rgb = Policy::read_vga_rgb(local);
            uint8_t standalone_hs = Policy::read_vga_hs(local);
            uint8_t standalone_vs = Policy::read_vga_vs(local);
            uint64_t done = 0u;

            auto step_vga_edge_cycle = [&](uint32_t edge_rgb, uint8_t edge_hs, uint8_t edge_vs) noexcept -> bool {
                Policy::step_nba(local);
                const uint64_t rise_t = t_start_ps + done * cycle_ps + half_period_ps;
                ++done;
                const uint32_t post_rgb = Policy::read_vga_rgb(local);
                const uint8_t post_hs = Policy::read_vga_hs(local);
                const uint8_t post_vs = Policy::read_vga_vs(local);
                if (vga_bulk != nullptr) {
                    vga_bulk->prev_rgb12 = edge_rgb;
                    vga_bulk->held_rgb12 = post_rgb;
                    vga_bulk->held_hs = post_hs;
                    vga_bulk->held_vs = post_vs;
                } else {
                    standalone_rgb = post_rgb;
                    standalone_hs = post_hs;
                    standalone_vs = post_vs;
                }
                bool stopped = false;
                if (vga_cb(vga_ctx, rise_t, edge_rgb, edge_hs, edge_vs) != 0) {
                    stop_reason = VZLAB_BATCH_STOP_VGA_EDGE;
                    stopped = true;
                }
                if (pmod.check(Policy::read_pmod_out(local), rise_t, break_on_pmod,
                               pmod_cb, pmod_ctx, cur_pmod_in, stop_reason, stopped)) {
                    pmod_in_changed = true;
                    stopped = true;
                }
                leds.step(Policy::read_leds(local), led_high, stop_reason, stopped);
                return stopped;
            };

            while (done < max_cycles) {
                if (vga_bulk != nullptr && vga_bulk->active != 0u) {
                    uint16_t* const __restrict row_buf = vga_bulk->row_buf;
                    const uint16_t* const __restrict sample_clks = vga_bulk->sample_clks;
                    const uint32_t sample_count = vga_bulk->sample_count;
                    uint32_t px_idx = vga_bulk->px_idx, clk_in_line = vga_bulk->clk_in_line;
                    const uint32_t max_clk = vga_bulk->max_clk_in_line;
                    uint32_t next_sample = (row_buf != nullptr && sample_clks != nullptr && px_idx < sample_count)
                                               ? static_cast<uint32_t>(sample_clks[px_idx]) : UINT32_MAX;
                    uint32_t held_rgb = vga_bulk->held_rgb12, prev_rgb = vga_bulk->prev_rgb12;
                    uint8_t held_hs = vga_bulk->held_hs, held_vs = vga_bulk->held_vs;
                    const uint8_t exp_hs = vga_bulk->expected_hs, exp_vs = vga_bulk->expected_vs;
                    uint8_t row_nb = vga_bulk->row_nonblack;
                    uint64_t lim = max_cycles - done;
                    const uint32_t clk_lim = (max_clk > clk_in_line) ? (max_clk - clk_in_line) : 0u;
                    if (lim > static_cast<uint64_t>(clk_lim)) lim = static_cast<uint64_t>(clk_lim);
                    uint64_t steady = 0u;
                    bool stopped = false;
                    while (steady < lim) {
                        if (VZLAB_UNLIKELY(held_hs != exp_hs || held_vs != exp_vs)) break;
                        Policy::step_nba(local);
                        const uint32_t post_rgb = Policy::read_vga_rgb(local);
                        const uint8_t post_hs = Policy::read_vga_hs(local), post_vs = Policy::read_vga_vs(local);
                        ++clk_in_line;
                        if (VZLAB_UNLIKELY(clk_in_line == next_sample)) {
                            row_buf[px_idx] = static_cast<uint16_t>(held_rgb);
                            if (held_rgb != 0u) row_nb = 1u;
                            ++px_idx;
                            next_sample = (px_idx < sample_count) ? static_cast<uint32_t>(sample_clks[px_idx]) : UINT32_MAX;
                        }
                        prev_rgb = held_rgb; held_rgb = post_rgb; held_hs = post_hs; held_vs = post_vs;
                        ++steady;
                        const uint64_t rise_t = t_start_ps + (done + steady - 1u) * cycle_ps + half_period_ps;
                        if (pmod.check(Policy::read_pmod_out(local), rise_t, break_on_pmod,
                                       pmod_cb, pmod_ctx, cur_pmod_in, stop_reason, stopped)) {
                            pmod_in_changed = true;
                            stopped = true;
                        }
                        leds.step(Policy::read_leds(local), led_high, stop_reason, stopped);
                        if (VZLAB_UNLIKELY(stopped)) break;
                    }
                    done += steady;
                    vga_bulk->px_idx = px_idx; vga_bulk->clk_in_line = clk_in_line;
                    vga_bulk->held_rgb12 = held_rgb; vga_bulk->prev_rgb12 = prev_rgb;
                    vga_bulk->held_hs = held_hs; vga_bulk->held_vs = held_vs; vga_bulk->row_nonblack = row_nb;
                    if (VZLAB_UNLIKELY(stopped) || done >= max_cycles) break;
                    if (vga_cb == nullptr) { stop_reason = VZLAB_BATCH_STOP_VGA_EDGE; break; }
                    if (VZLAB_UNLIKELY(step_vga_edge_cycle(held_rgb, held_hs, held_vs))) break;
                } else if (vga_cb != nullptr) {
                    const uint32_t er = (vga_bulk != nullptr) ? vga_bulk->held_rgb12 : standalone_rgb;
                    const uint8_t eh = (vga_bulk != nullptr) ? vga_bulk->held_hs : standalone_hs;
                    const uint8_t ev = (vga_bulk != nullptr) ? vga_bulk->held_vs : standalone_vs;
                    if (VZLAB_UNLIKELY(step_vga_edge_cycle(er, eh, ev))) break;
                } else {
                    stop_reason = VZLAB_BATCH_STOP_VGA_EDGE;
                    break;
                }
            }
            leds.flush(done, led_high);
            return done;
        });
    }

    VZLAB_HOT_KERNEL static uint64_t run_tier15(RootT* const __restrict rp, uint64_t t_start_ps,
                                                uint64_t half_period_ps, uint64_t max_cycles,
                                                uint32_t flags, vzlab_vga_bulk_state* const __restrict vga_bulk,
                                                vzlab_vga_edge_cb vga_cb, void* vga_ctx,
                                                uint32_t& cur_pmod_in, bool& pmod_in_changed,
                                                vzlab_pmod_change_cb pmod_cb, void* pmod_ctx,
                                                uint64_t (&led_high)[8], uint32_t& stop_reason) {
        stop_reason = VZLAB_BATCH_STOP_LIMIT;
        pmod_in_changed = false;
        const uint64_t cycle_ps = 2ULL * half_period_ps;
        const bool break_on_led = (flags & VZLAB_BATCH_FLAG_BREAK_ON_LED) != 0u;
        const bool break_on_pmod = (flags & VZLAB_BATCH_FLAG_BREAK_ON_PMOD) != 0u;
        LedTracker<kHasLeds> leds;
        leds.init(Policy::read_leds(*rp), break_on_led);
        PmodTracker<kHasPmodOut, kPmodOeMask> pmod;
        pmod.init(Policy::read_pmod_out(*rp));
        uint32_t held_rgb = (kHasVga && vga_bulk != nullptr) ? vga_bulk->held_rgb12 : Policy::read_vga_rgb(*rp);
        uint8_t held_hs = (kHasVga && vga_bulk != nullptr) ? vga_bulk->held_hs : Policy::read_vga_hs(*rp);
        uint8_t held_vs = (kHasVga && vga_bulk != nullptr) ? vga_bulk->held_vs : Policy::read_vga_vs(*rp);

        uint64_t done = 0u;
        for (uint64_t i = 0u; i < max_cycles; ++i) {
            if constexpr (kHasVga) {
                if (vga_bulk != nullptr && vga_cb == nullptr &&
                    (vga_bulk->active == 0u || held_hs != vga_bulk->expected_hs ||
                     held_vs != vga_bulk->expected_vs || vga_bulk->clk_in_line >= vga_bulk->max_clk_in_line)) {
                    stop_reason = VZLAB_BATCH_STOP_VGA_EDGE;
                    break;
                }
            }
            const uint64_t rise_t = t_start_ps + i * cycle_ps + half_period_ps;
            const uint64_t fall_t = t_start_ps + (i + 1u) * cycle_ps;
            Policy::set_clk(*rp, 1u);
            Policy::direct_eval_edge(rp);
            bool stopped = false;
            if (pmod.check(Policy::read_pmod_out(*rp), rise_t, break_on_pmod,
                           pmod_cb, pmod_ctx, cur_pmod_in, stop_reason, stopped)) {
                pmod_in_changed = true;
                stopped = true;
            }
            Policy::set_clk(*rp, 0u);
            Policy::direct_eval_edge(rp);
            done = i + 1u;
            if constexpr (kHasVga) {
                update_vga_single_cycle(vga_bulk, vga_cb, vga_ctx, rise_t,
                                        Policy::read_vga_rgb(*rp), Policy::read_vga_hs(*rp), Policy::read_vga_vs(*rp),
                                        held_rgb, held_hs, held_vs, stop_reason, stopped);
            }
            if (pmod.check(Policy::read_pmod_out(*rp), fall_t, break_on_pmod,
                           pmod_cb, pmod_ctx, cur_pmod_in, stop_reason, stopped)) {
                pmod_in_changed = true;
                stopped = true;
            }
            leds.step(Policy::read_leds(*rp), led_high, stop_reason, stopped);
            if (VZLAB_UNLIKELY(stopped)) break;
        }
        leds.flush(done, led_high);
        return done;
    }

public:
    static int step_batch(void* opaque, uint64_t t_start_ps, uint64_t half_period_ps,
                          uint64_t max_cycles, uint32_t flags, const vzlab_model_inputs* in,
                          const vzlab_model_ext_inputs* ext_in, vzlab_model_outputs* out,
                          vzlab_model_ext_outputs* ext_out, vzlab_vga_bulk_state* vga_bulk,
                          vzlab_vga_edge_cb vga_cb, void* vga_ctx, vzlab_pmod_change_cb pmod_cb,
                          void* pmod_ctx, vzlab_model_batch_result* result, char* error, size_t capacity) {
        try {
            if (opaque == nullptr || in == nullptr || out == nullptr || result == nullptr || half_period_ps == 0u) {
                write_msg(error, capacity, "invalid batch arguments");
                return -1;
            }
            std::memset(result, 0, sizeof(*result));
            auto& m = *static_cast<Holder*>(opaque);
            if (VZLAB_UNLIKELY(m.context.gotError())) {
                result->stop_reason = VZLAB_BATCH_STOP_FATAL;
                write_msg(error, capacity, "model is in fatal error state");
                return -1;
            }
            auto& r = *m.rtl;
            vzlab_model_inputs sync_in = *in;
            sync_in.clk = 0u;
            eval_common(m, t_start_ps, &sync_in, ext_in, out, ext_out);
            if (max_cycles == 0u) {
                result->stop_reason = VZLAB_BATCH_STOP_LIMIT;
                return 0;
            }

            uint32_t cur_pmod_in = ext_in ? ext_in->pmod_in : 0u;
            uint32_t stop_reason = VZLAB_BATCH_STOP_LIMIT;

            if constexpr (kTier == VZLAB_BATCH_TIER_3B || kTier == VZLAB_BATCH_TIER_3A || kTier == VZLAB_BATCH_TIER_1_5) {
                auto* const rp = r.rootp;
                uint64_t total_done = 0u;
                while (total_done < max_cycles) {
                    const uint64_t rem = max_cycles - total_done;
                    const uint64_t seg_start_ps = t_start_ps + total_done * (2ULL * half_period_ps);
                    bool pmod_in_changed = false;
                    uint64_t seg_done = 0u;
                    if constexpr (kTier == VZLAB_BATCH_TIER_1_5) {
                        seg_done = run_tier15(rp, seg_start_ps, half_period_ps, rem, flags, vga_bulk, vga_cb, vga_ctx,
                                              cur_pmod_in, pmod_in_changed, pmod_cb, pmod_ctx,
                                              result->led_high_cycles, stop_reason);
                    } else {
                        if (kHasVga && (vga_bulk != nullptr || vga_cb != nullptr)) {
                            seg_done = run_tier3_vga(rp, seg_start_ps, half_period_ps, rem, flags, vga_bulk, vga_cb, vga_ctx,
                                                     cur_pmod_in, pmod_in_changed, pmod_cb, pmod_ctx,
                                                     result->led_high_cycles, stop_reason);
                        } else if (kHasPmodOut && (pmod_cb != nullptr || (flags & VZLAB_BATCH_FLAG_BREAK_ON_PMOD) != 0u)) {
                            seg_done = run_tier3_pmod(rp, seg_start_ps, half_period_ps, rem, flags,
                                                      cur_pmod_in, pmod_in_changed, pmod_cb, pmod_ctx,
                                                      result->led_high_cycles, stop_reason);
                        } else {
                            seg_done = run_tier3_plain(rp, rem, (flags & VZLAB_BATCH_FLAG_BREAK_ON_LED) != 0u,
                                                       result->led_high_cycles, stop_reason);
                        }
                        Policy::sync_tier3_exit(rp);
                    }
                    total_done += seg_done;
                    if (pmod_in_changed) {
                        vzlab_model_ext_inputs next_ext{cur_pmod_in};
                        eval_common(m, t_start_ps + total_done * (2ULL * half_period_ps), &sync_in, &next_ext, out, ext_out);
                        if (stop_reason != VZLAB_BATCH_STOP_LIMIT) break;
                        continue;
                    }
                    break;
                }
                m.context.time(t_start_ps + total_done * (2ULL * half_period_ps));
                write_outputs(*rp, out, ext_out);
                result->cycles_run = total_done;
                result->stop_reason = stop_reason;
            } else {
                const uint64_t cycle_ps = 2ULL * half_period_ps;
                const bool break_on_led = (flags & VZLAB_BATCH_FLAG_BREAK_ON_LED) != 0u;
                const bool break_on_pmod = (flags & VZLAB_BATCH_FLAG_BREAK_ON_PMOD) != 0u;
                LedTracker<kHasLeds> leds;
                leds.init(Policy::read_leds(r), break_on_led);
                PmodTracker<kHasPmodOut, kPmodOeMask> pmod;
                pmod.init(Policy::read_pmod_out(r));
                uint32_t held_rgb = (kHasVga && vga_bulk != nullptr) ? vga_bulk->held_rgb12 : Policy::read_vga_rgb(r);
                uint8_t held_hs = (kHasVga && vga_bulk != nullptr) ? vga_bulk->held_hs : Policy::read_vga_hs(r);
                uint8_t held_vs = (kHasVga && vga_bulk != nullptr) ? vga_bulk->held_vs : Policy::read_vga_vs(r);
                uint64_t done = 0u;

                for (uint64_t i = 0u; i < max_cycles; ++i) {
                    if constexpr (kHasVga) {
                        if (vga_bulk != nullptr && vga_cb == nullptr &&
                            (vga_bulk->active == 0u || held_hs != vga_bulk->expected_hs ||
                             held_vs != vga_bulk->expected_vs || vga_bulk->clk_in_line >= vga_bulk->max_clk_in_line)) {
                            stop_reason = VZLAB_BATCH_STOP_VGA_EDGE;
                            break;
                        }
                    }
                    const uint64_t rise_t = t_start_ps + i * cycle_ps + half_period_ps;
                    const uint64_t fall_t = t_start_ps + (i + 1u) * cycle_ps;
                    m.context.time(rise_t);
                    Policy::set_top_clk(r, 1u);
                    r.eval();
                    if (VZLAB_UNLIKELY(m.context.gotError())) throw std::runtime_error("model entered fatal error state");
                    bool stopped = false;
                    if (pmod.check(Policy::read_pmod_out(r), rise_t, break_on_pmod,
                                   pmod_cb, pmod_ctx, cur_pmod_in, stop_reason, stopped)) {
                        vzlab_model_ext_inputs next_ext{cur_pmod_in};
                        vzlab_model_inputs rise_in = sync_in;
                        rise_in.clk = 1u;
                        Policy::apply_inputs(r, &rise_in, &next_ext);
                        r.eval();
                    }
                    m.context.time(fall_t);
                    Policy::set_top_clk(r, 0u);
                    r.eval();
                    if (VZLAB_UNLIKELY(m.context.gotError())) throw std::runtime_error("model entered fatal error state");
                    done = i + 1u;
                    if constexpr (kHasVga) {
                        update_vga_single_cycle(vga_bulk, vga_cb, vga_ctx, rise_t,
                                                Policy::read_vga_rgb(r), Policy::read_vga_hs(r), Policy::read_vga_vs(r),
                                                held_rgb, held_hs, held_vs, stop_reason, stopped);
                    }
                    if (pmod.check(Policy::read_pmod_out(r), fall_t, break_on_pmod,
                                   pmod_cb, pmod_ctx, cur_pmod_in, stop_reason, stopped)) {
                        vzlab_model_ext_inputs next_ext{cur_pmod_in};
                        Policy::apply_inputs(r, &sync_in, &next_ext);
                        r.eval();
                    }
                    leds.step(Policy::read_leds(r), result->led_high_cycles, stop_reason, stopped);
                    if (VZLAB_UNLIKELY(stopped)) break;
                }
                leds.flush(done, result->led_high_cycles);
                write_outputs(r, out, ext_out);
                result->cycles_run = done;
                result->stop_reason = stop_reason;
            }
            return 0;
        } catch (const std::exception& e) {
            if (result != nullptr) result->stop_reason = VZLAB_BATCH_STOP_FATAL;
            if (out != nullptr) std::memset(out, 0, sizeof(*out));
            if (ext_out != nullptr) std::memset(ext_out, 0, sizeof(*ext_out));
            write_msg(error, capacity, e.what());
            return -1;
        } catch (...) {
            if (result != nullptr) result->stop_reason = VZLAB_BATCH_STOP_FATAL;
            if (out != nullptr) std::memset(out, 0, sizeof(*out));
            if (ext_out != nullptr) std::memset(ext_out, 0, sizeof(*ext_out));
            write_msg(error, capacity, "unknown model batch evaluation failure");
            return -1;
        }
    }

    static const vzlab_model_api* model_api(const char* identity) noexcept {
        static const vzlab_model_api table{2u, sizeof(vzlab_model_api), identity, create, destroy, eval, create_seeded};
        return &table;
    }

    static const vzlab_model_ext_api* ext_api() noexcept {
        static constexpr uint32_t caps =
            (kHasPmod ? static_cast<uint32_t>(VZLAB_MODEL_CAP_PMOD) : 0u) |
            (kHasVga ? static_cast<uint32_t>(VZLAB_MODEL_CAP_VGA) : 0u);
        static const vzlab_model_ext_api table{VZLAB_MODEL_EXT_ABI_MAJOR, sizeof(vzlab_model_ext_api), caps, 0u, eval_ext};
        return &table;
    }

    static const vzlab_model_batch_api* batch_api() noexcept {
        static const vzlab_model_batch_api table{VZLAB_MODEL_BATCH_ABI_MAJOR, sizeof(vzlab_model_batch_api), kTier, 0u, step_batch};
        return &table;
    }
};

template <typename Policy>
class ArmShim {
public:
    using Holder = ModelHolder<typename Policy::ContextT, typename Policy::TopT>;

    static void* create(uint32_t mode, uint32_t seed) {
        try {
            if (mode > 2u || seed > static_cast<uint32_t>(INT32_MAX)) return nullptr;
            return new Holder(mode, seed);
        } catch (...) {
            return nullptr;
        }
    }

    static void destroy(void* p) { delete static_cast<Holder*>(p); }

    static int eval(void* p, uint64_t time, const vzlab_arm_pins* in,
                    vzlab_arm_values* out, char* error, size_t size) {
        try {
            if (p == nullptr || in == nullptr || out == nullptr) {
                write_msg(error, size, "null arm model pointer");
                return -1;
            }
            auto& m = *static_cast<Holder*>(p);
            if (VZLAB_UNLIKELY(m.context.gotError())) {
                write_msg(error, size, "model is in fatal error state");
                return -1;
            }
            auto& r = *m.rtl;
            m.context.time(time);
            Policy::apply_inputs(r, in);
            r.eval();
            Policy::read_outputs(r, out);
            return 0;
        } catch (const std::exception& e) {
            if (out != nullptr) std::memset(out, 0, sizeof(*out));
            write_msg(error, size, e.what());
            return -1;
        } catch (...) {
            if (out != nullptr) std::memset(out, 0, sizeof(*out));
            write_msg(error, size, "arm model exception");
            return -1;
        }
    }

    static int read_vga(void* p, vzlab_arm_vga_values* out) {
        if (p == nullptr || out == nullptr) return -1;
        auto& r = *static_cast<Holder*>(p)->rtl;
        *out = vzlab_arm_vga_values{};
        Policy::read_vga_values(r, out);
        return 0;
    }

    static const vzlab_arm_api* arm_api() noexcept {
        static const vzlab_arm_api table{1u, sizeof(vzlab_arm_api), create, destroy, eval};
        return &table;
    }

    static const vzlab_arm_ext_api* arm_ext_api() noexcept {
        static const vzlab_arm_ext_api table{VZLAB_ARM_EXT_VERSION, sizeof(vzlab_arm_ext_api), VZLAB_ARM_CAP_VGA, 0u, read_vga};
        return &table;
    }
};

} // namespace vzlab::user_shim

#endif // VZLAB_USER_RTL_SHIM_COMMON_HPP
