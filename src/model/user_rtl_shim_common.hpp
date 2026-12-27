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
__attribute__((visibility("hidden"))) void vl_fatal(const char* file, int line,
                                                    [[maybe_unused]] const char* hier, const char* msg) VL_MT_UNSAFE {
    if (auto* ctx = Verilated::threadContextp()) {
        ctx->gotError(true);
        ctx->gotFinish(true);
    }
    Verilated::runFlushCallbacks();
    throw std::runtime_error(std::string((file && file[0]) ? file : "<rtl>") + ":" +
                             std::to_string(line) + ": " + ((msg && msg[0]) ? msg : "Verilog $fatal"));
}
#endif

namespace vzlab::user_shim {

inline void write_msg(char* out, size_t cap, const char* text) noexcept {
    if (out && cap > 0u) std::snprintf(out, cap, "%s", text);
}

template <typename OutT, typename ExtOutPtr, typename Fn>
int guarded_call(OutT* out, ExtOutPtr ext_out, vzlab_model_batch_result* res,
                 char* err, size_t cap, const char* fallback, Fn&& fn) noexcept {
    auto fail = [&](const char* msg) noexcept {
        if (res) res->stop_reason = VZLAB_BATCH_STOP_FATAL;
        if (out) std::memset(out, 0, sizeof(*out));
        if constexpr (!std::is_same_v<ExtOutPtr, std::nullptr_t>)
            if (ext_out) std::memset(ext_out, 0, sizeof(*ext_out));
        write_msg(err, cap, msg);
        return -1;
    };
    try { return fn(); }
    catch (const std::exception& e) { return fail(e.what()); }
    catch (...) { return fail(fallback); }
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
    ~ModelHolder() { try { if (rtl) rtl->final(); } catch (...) {} }
    ModelHolder(const ModelHolder&) = delete;
    ModelHolder& operator=(const ModelHolder&) = delete;
};

VZLAB_ALWAYS_INLINE void add_led_run(uint64_t (&lh)[8], uint8_t v, uint64_t n) noexcept {
    if (!n || !v) return;
    for (unsigned b = 0u; b < 8u; ++b)
        if ((v >> b) & 1u) lh[b] += n;
}

template <bool HasLeds, bool BreakOnLed>
struct LedTracker {
    uint8_t init_v = 0u, cur_v = 0u;
    uint64_t run_start = 0u;
    VZLAB_ALWAYS_INLINE void init([[maybe_unused]] uint8_t v0) noexcept {
        if constexpr (HasLeds) { init_v = cur_v = v0; run_start = 0u; }
    }
    VZLAB_ALWAYS_INLINE void step([[maybe_unused]] uint8_t v, [[maybe_unused]] uint64_t cycle_idx,
                                  [[maybe_unused]] uint64_t (&lh)[8],
                                  [[maybe_unused]] uint32_t& sr, [[maybe_unused]] bool& stop) noexcept {
        if constexpr (HasLeds && BreakOnLed) {
            if (VZLAB_UNLIKELY(v != init_v)) {
                cur_v = v;
                if (sr == VZLAB_BATCH_STOP_LIMIT) sr = VZLAB_BATCH_STOP_LED;
                stop = true;
            }
        } else if constexpr (HasLeds) {
            if (VZLAB_UNLIKELY(v != cur_v)) {
                add_led_run(lh, cur_v, cycle_idx - run_start);
                cur_v = v;
                run_start = cycle_idx;
            }
        }
    }
    VZLAB_ALWAYS_INLINE void flush([[maybe_unused]] uint64_t done, [[maybe_unused]] uint64_t (&lh)[8]) const noexcept {
        if constexpr (HasLeds && BreakOnLed) {
            if (done && cur_v != init_v) {
                add_led_run(lh, init_v, done - 1u);
                add_led_run(lh, cur_v, 1u);
            } else {
                add_led_run(lh, init_v, done);
            }
        } else if constexpr (HasLeds) {
            add_led_run(lh, cur_v, done - run_start);
        }
    }
};

template <bool TrackPmod, uint32_t OeMask>
struct PmodTracker {
    uint32_t prev_out = 0u;
    VZLAB_ALWAYS_INLINE void init([[maybe_unused]] uint32_t v0) noexcept { if constexpr (TrackPmod) prev_out = v0; }
    VZLAB_ALWAYS_INLINE bool check([[maybe_unused]] uint32_t out, [[maybe_unused]] uint64_t t_base_ps,
                                   [[maybe_unused]] uint64_t cyc_idx, [[maybe_unused]] uint64_t cyc_ps,
                                   [[maybe_unused]] bool brk, [[maybe_unused]] vzlab_pmod_change_cb cb,
                                   [[maybe_unused]] void* ctx, [[maybe_unused]] uint32_t& in,
                                   [[maybe_unused]] uint32_t& sr, [[maybe_unused]] bool& stop) noexcept {
        if constexpr (!TrackPmod) return false;
        else {
            if (!VZLAB_UNLIKELY(out != prev_out)) return false;
            prev_out = out;
            const uint64_t t = t_base_ps + cyc_idx * cyc_ps;
            bool in_changed = false;
            if (cb) {
                const uint32_t old = in;
                if (cb(ctx, t, out, OeMask, &in) != 0) {
                    if (sr == VZLAB_BATCH_STOP_LIMIT) sr = VZLAB_BATCH_STOP_PMOD;
                    stop = true;
                } else if (in != old) {
                    in_changed = true;
                }
            }
            if (!stop && brk) {
                if (sr == VZLAB_BATCH_STOP_LIMIT) sr = VZLAB_BATCH_STOP_PMOD;
                stop = true;
            }
            return in_changed;
        }
    }
};

VZLAB_ALWAYS_INLINE void sync_vga_bulk(vzlab_vga_bulk_state* b, uint32_t prev_rgb,
                                       uint32_t post_rgb, uint8_t post_hs, uint8_t post_vs) noexcept {
    if (!b) return;
    b->prev_rgb12 = prev_rgb;
    b->held_rgb12 = post_rgb;
    b->held_hs = post_hs;
    b->held_vs = post_vs;
}

template <typename Policy>
class PlShim {
public:
    using Holder = ModelHolder<typename Policy::ContextT, typename Policy::TopT>;
    using RootT = typename Policy::RootT;
    static constexpr uint32_t kTier = Policy::kTier, kPmodOeMask = Policy::kPmodOeMask;
    static constexpr bool kHasLeds = Policy::kHasLeds, kHasPmod = Policy::kHasPmod,
                          kHasPmodOut = Policy::kHasPmodOut, kHasVga = Policy::kHasVga,
                          kIsTier3 = (kTier == VZLAB_BATCH_TIER_3A || kTier == VZLAB_BATCH_TIER_3B);

    template <typename S>
    VZLAB_ALWAYS_INLINE static void write_outputs(const S& s, vzlab_model_outputs* out,
                                                  vzlab_model_ext_outputs* ext) noexcept {
        *out = vzlab_model_outputs{};
        out->leds = Policy::read_leds(s);
        if (!ext) return;
        *ext = vzlab_model_ext_outputs{
            Policy::read_pmod_out(s), kPmodOeMask, Policy::read_vga_rgb(s),
            Policy::read_vga_hs(s), Policy::read_vga_vs(s),
            static_cast<uint8_t>(kHasPmod ? 1u : 0u), static_cast<uint8_t>(kHasVga ? 1u : 0u)};
    }

    static void eval_common(Holder& m, uint64_t t, const vzlab_model_inputs* in,
                            const vzlab_model_ext_inputs* ext_in, vzlab_model_outputs* out,
                            vzlab_model_ext_outputs* ext_out) {
        if (VZLAB_UNLIKELY(m.context.gotError())) throw std::runtime_error("model is in fatal error state");
        m.context.time(t);
        Policy::apply_inputs(*m.rtl, in, ext_in);
        m.rtl->eval();
        write_outputs(*m.rtl, out, ext_out);
    }

    static void* create(char* e, size_t n) { return create_seeded(1u, 1u, e, n); }
    static void* create_seeded(uint32_t mode, uint32_t seed, char* e, size_t n) {
        try {
            if (mode > 2u || seed > static_cast<uint32_t>(INT32_MAX)) {
                write_msg(e, n, "invalid initialization mode/seed");
                return nullptr;
            }
            return new Holder(mode, seed);
        } catch (const std::exception& ex) {
            write_msg(e, n, ex.what());
            return nullptr;
        } catch (...) {
            write_msg(e, n, "unknown seeded model construction failure");
            return nullptr;
        }
    }
    static void destroy(void* p) { delete static_cast<Holder*>(p); }
    static int eval(void* p, uint64_t t, const vzlab_model_inputs* in, vzlab_model_outputs* out, char* e, size_t n) {
        return eval_ext(p, t, in, nullptr, out, nullptr, e, n);
    }
    static int eval_ext(void* p, uint64_t t, const vzlab_model_inputs* in, const vzlab_model_ext_inputs* ext_in,
                        vzlab_model_outputs* out, vzlab_model_ext_outputs* ext_out, char* e, size_t cap) {
        return guarded_call(out, ext_out, nullptr, e, cap, "unknown model evaluation failure", [&] {
            if (!p || !in || !out) { write_msg(e, cap, "null model pointer"); return -1; }
            eval_common(*static_cast<Holder*>(p), t, in, ext_in, out, ext_out);
            return 0;
        });
    }

private:
    struct BatchArgs {
        uint64_t t_start_ps, half_ps, max_cycles;
        uint32_t flags;
        vzlab_vga_bulk_state* vga_bulk;
        vzlab_vga_edge_cb vga_cb;
        void* vga_ctx;
        vzlab_pmod_change_cb pmod_cb;
        void* pmod_ctx;
        uint32_t& cur_pmod_in;
        bool& pmod_changed;
        uint64_t (&led_high)[8];
        uint32_t& stop_reason;
    };

    template <bool TrackVga, bool TrackPmod, bool BreakOnLed>
    VZLAB_HOT_KERNEL static uint64_t step_batch_impl(Holder& m, [[maybe_unused]] const vzlab_model_inputs& sync_in, BatchArgs a) {
        uint64_t local_lh[8]{};
        uint32_t local_sr = VZLAB_BATCH_STOP_LIMIT;
        uint32_t local_pmod_in = a.cur_pmod_in;
        bool local_pmod_chg = false;
        const uint64_t cyc_ps = 2ULL * a.half_ps;
        const uint64_t t_rise_base = a.t_start_ps + a.half_ps;
        const uint64_t t_fall_base = a.t_start_ps + cyc_ps;
        [[maybe_unused]] const bool brk_pmod = (a.flags & VZLAB_BATCH_FLAG_BREAK_ON_PMOD) != 0u;

        auto run_body = [&](auto& s) -> uint64_t {
            LedTracker<kHasLeds, BreakOnLed> leds;
            leds.init(Policy::read_leds(s));
            PmodTracker<TrackPmod, kPmodOeMask> pmod;
            pmod.init(Policy::read_pmod_out(s));
            auto check_pmod = [&](uint64_t t_base, uint64_t cyc_idx, [[maybe_unused]] uint8_t clk, bool& stop) {
                if constexpr (!TrackPmod) {
                    (void)t_base; (void)cyc_idx; (void)stop;
                } else if (pmod.check(Policy::read_pmod_out(s), t_base, cyc_idx, cyc_ps, brk_pmod,
                                      a.pmod_cb, a.pmod_ctx, local_pmod_in, local_sr, stop)) {
                    if constexpr (kTier == VZLAB_BATCH_TIER_1) {
                        vzlab_model_ext_inputs ext{local_pmod_in};
                        vzlab_model_inputs ein = sync_in;
                        ein.clk = clk;
                        Policy::apply_inputs(*m.rtl, &ein, &ext);
                        m.rtl->eval();
                    } else {
                        local_pmod_chg = true;
                        stop = true;
                    }
                }
            };
            uint64_t done = 0u;
            if constexpr (kIsTier3 && !TrackVga) {
                done = a.max_cycles;
                if (a.max_cycles) {
                    if constexpr (kTier == VZLAB_BATCH_TIER_3B && !TrackPmod && kHasLeds && BreakOnLed) {
                        if constexpr (sizeof(typename Policy::SraSnap) <= 256u) {
                            const uint8_t init_v = leds.init_v;
                            uint64_t i = 0u;
                            for (; i + 8u <= a.max_cycles; i += 8u) {
                                typename Policy::SraSnap snap;
                                Policy::save_sra(snap, s);
                                uint8_t diff = 0u;
                                Policy::step_nba(s); diff |= static_cast<uint8_t>(Policy::read_leds(s) ^ init_v);
                                Policy::step_nba(s); diff |= static_cast<uint8_t>(Policy::read_leds(s) ^ init_v);
                                Policy::step_nba(s); diff |= static_cast<uint8_t>(Policy::read_leds(s) ^ init_v);
                                Policy::step_nba(s); diff |= static_cast<uint8_t>(Policy::read_leds(s) ^ init_v);
                                Policy::step_nba(s); diff |= static_cast<uint8_t>(Policy::read_leds(s) ^ init_v);
                                Policy::step_nba(s); diff |= static_cast<uint8_t>(Policy::read_leds(s) ^ init_v);
                                Policy::step_nba(s); diff |= static_cast<uint8_t>(Policy::read_leds(s) ^ init_v);
                                Policy::step_nba(s); diff |= static_cast<uint8_t>(Policy::read_leds(s) ^ init_v);
                                if (VZLAB_UNLIKELY(diff != 0u)) {
                                    Policy::load_sra(s, snap);
                                    for (uint64_t k = 0u; k < 8u; ++k) {
                                        Policy::step_nba(s);
                                        bool stop = false;
                                        leds.step(Policy::read_leds(s), i + k, local_lh, local_sr, stop);
                                        if (stop) { done = i + k + 1u; goto tier3_nonvga_done; }
                                    }
                                }
                            }
                            for (; i < a.max_cycles; ++i) {
                                Policy::step_nba(s);
                                bool stop = false;
                                leds.step(Policy::read_leds(s), i, local_lh, local_sr, stop);
                                if (VZLAB_UNLIKELY(stop)) { done = i + 1u; break; }
                            }
                        tier3_nonvga_done:;
                        } else {
                            for (uint64_t i = 0u; i < a.max_cycles; ++i) {
                                Policy::step_nba(s);
                                bool stop = false;
                                leds.step(Policy::read_leds(s), i, local_lh, local_sr, stop);
                                if (VZLAB_UNLIKELY(stop)) { done = i + 1u; break; }
                            }
                        }
                    } else if constexpr (kTier == VZLAB_BATCH_TIER_3B && !TrackPmod) {
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC unroll 8
#endif
                        for (uint64_t i = 0u; i < a.max_cycles; ++i) {
                            Policy::step_nba(s);
                            bool stop = false;
                            leds.step(Policy::read_leds(s), i, local_lh, local_sr, stop);
                        }
                    } else {
                        for (uint64_t i = 0u; i < a.max_cycles; ++i) {
                            Policy::step_nba(s);
                            bool stop = false;
                            check_pmod(t_rise_base, i, 1u, stop);
                            leds.step(Policy::read_leds(s), i, local_lh, local_sr, stop);
                            if constexpr (TrackPmod || (kHasLeds && BreakOnLed)) {
                                if (VZLAB_UNLIKELY(stop)) { done = i + 1u; break; }
                            }
                        }
                    }
                }
            } else if constexpr (kIsTier3 && TrackVga) {
                uint32_t s_rgb = Policy::read_vga_rgb(s);
                uint8_t s_hs = Policy::read_vga_hs(s), s_vs = Policy::read_vga_vs(s);
                auto edge_cycle = [&](uint32_t er, uint8_t eh, uint8_t ev) {
                    Policy::step_nba(s);
                    const uint64_t cyc_idx = done++;
                    const uint64_t rise_t = t_rise_base + cyc_idx * cyc_ps;
                    const uint32_t pr = Policy::read_vga_rgb(s);
                    const uint8_t ph = Policy::read_vga_hs(s), pv = Policy::read_vga_vs(s);
                    if (a.vga_bulk) sync_vga_bulk(a.vga_bulk, er, pr, ph, pv);
                    else { s_rgb = pr; s_hs = ph; s_vs = pv; }
                    bool stop = false;
                    if (a.vga_cb(a.vga_ctx, rise_t, er, eh, ev) != 0) {
                        local_sr = VZLAB_BATCH_STOP_VGA_EDGE;
                        stop = true;
                    }
                    check_pmod(t_rise_base, cyc_idx, 1u, stop);
                    leds.step(Policy::read_leds(s), cyc_idx, local_lh, local_sr, stop);
                    return stop;
                };
                while (done < a.max_cycles) {
                    if (auto* const __restrict b = a.vga_bulk; b && b->active) {
                        uint16_t* const __restrict rb = b->row_buf;
                        const uint16_t* const __restrict scp = b->sample_clks;
                        const uint32_t sc = b->sample_count;
                        uint32_t px = b->px_idx, clk = b->clk_in_line, h_rgb = b->held_rgb12, p_rgb = b->prev_rgb12;
                        uint8_t h_hs = b->held_hs, h_vs = b->held_vs;
                        uint32_t rgb_or = b->row_nonblack ? 1u : 0u;
                        const uint8_t e_hs = b->expected_hs, e_vs = b->expected_vs;
                        const uint32_t clk_lim = (b->max_clk_in_line > clk) ? (b->max_clk_in_line - clk) : 0u;
                        const uint64_t lim = (a.max_cycles - done < clk_lim) ? (a.max_cycles - done) : uint64_t(clk_lim);
                        uint64_t steady = 0u;
                        bool stop = false;
                        if (rb && scp && px < sc) {
                            uint32_t next_s = static_cast<uint32_t>(scp[px]);
                            while (steady < lim && !VZLAB_UNLIKELY(((h_hs ^ e_hs) | (h_vs ^ e_vs)) != 0u)) {
                                Policy::step_nba(s);
                                const uint32_t pr = Policy::read_vga_rgb(s);
                                const uint8_t ph = Policy::read_vga_hs(s), pv = Policy::read_vga_vs(s);
                                if (++clk == next_s) {
                                    rb[px++] = static_cast<uint16_t>(h_rgb);
                                    rgb_or |= h_rgb;
                                    next_s = (px < sc) ? static_cast<uint32_t>(scp[px]) : UINT32_MAX;
                                }
                                p_rgb = h_rgb; h_rgb = pr; h_hs = ph; h_vs = pv;
                                const uint64_t cyc_idx = done + steady;
                                ++steady;
                                check_pmod(t_rise_base, cyc_idx, 1u, stop);
                                leds.step(Policy::read_leds(s), cyc_idx, local_lh, local_sr, stop);
                                if constexpr (TrackPmod || (kHasLeds && BreakOnLed))
                                    if (VZLAB_UNLIKELY(stop)) break;
                            }
                        } else {
                            while (steady < lim && !VZLAB_UNLIKELY(((h_hs ^ e_hs) | (h_vs ^ e_vs)) != 0u)) {
                                Policy::step_nba(s);
                                const uint32_t pr = Policy::read_vga_rgb(s);
                                const uint8_t ph = Policy::read_vga_hs(s), pv = Policy::read_vga_vs(s);
                                ++clk;
                                p_rgb = h_rgb; h_rgb = pr; h_hs = ph; h_vs = pv;
                                const uint64_t cyc_idx = done + steady;
                                ++steady;
                                check_pmod(t_rise_base, cyc_idx, 1u, stop);
                                leds.step(Policy::read_leds(s), cyc_idx, local_lh, local_sr, stop);
                                if constexpr (TrackPmod || (kHasLeds && BreakOnLed))
                                    if (VZLAB_UNLIKELY(stop)) break;
                            }
                        }
                        done += steady;
                        b->px_idx = px; b->clk_in_line = clk; b->held_rgb12 = h_rgb; b->prev_rgb12 = p_rgb;
                        b->held_hs = h_hs; b->held_vs = h_vs; b->row_nonblack = rgb_or ? 1u : 0u;
                        if constexpr (TrackPmod || (kHasLeds && BreakOnLed))
                            if (VZLAB_UNLIKELY(stop)) break;
                        if (done >= a.max_cycles) break;
                        if (!a.vga_cb) { local_sr = VZLAB_BATCH_STOP_VGA_EDGE; break; }
                        if (VZLAB_UNLIKELY(edge_cycle(h_rgb, h_hs, h_vs))) break;
                    } else if (a.vga_cb) {
                        const uint32_t r0 = a.vga_bulk ? a.vga_bulk->held_rgb12 : s_rgb;
                        const uint8_t hs0 = a.vga_bulk ? a.vga_bulk->held_hs : s_hs;
                        const uint8_t vs0 = a.vga_bulk ? a.vga_bulk->held_vs : s_vs;
                        if (VZLAB_UNLIKELY(edge_cycle(r0, hs0, vs0))) break;
                    } else {
                        local_sr = VZLAB_BATCH_STOP_VGA_EDGE;
                        break;
                    }
                }
            } else {
                uint32_t h_rgb = (TrackVga && a.vga_bulk) ? a.vga_bulk->held_rgb12 : Policy::read_vga_rgb(s);
                uint8_t h_hs = (TrackVga && a.vga_bulk) ? a.vga_bulk->held_hs : Policy::read_vga_hs(s);
                uint8_t h_vs = (TrackVga && a.vga_bulk) ? a.vga_bulk->held_vs : Policy::read_vga_vs(s);
                auto step_edge = [&](uint64_t t, uint8_t clk) {
                    if constexpr (kTier == VZLAB_BATCH_TIER_1) {
                        m.context.time(t);
                        Policy::set_top_clk(*m.rtl, clk);
                        m.rtl->eval();
                        if (VZLAB_UNLIKELY(m.context.gotError())) throw std::runtime_error("model entered fatal error state");
                    } else {
                        (void)t;
                        Policy::set_clk(s, clk);
                        Policy::direct_eval_edge(&s);
                    }
                };
                for (uint64_t i = 0u; i < a.max_cycles; ++i) {
                    if constexpr (TrackVga)
                        if (auto* b = a.vga_bulk; b && !a.vga_cb &&
                            (!b->active || h_hs != b->expected_hs || h_vs != b->expected_vs || b->clk_in_line >= b->max_clk_in_line)) {
                            local_sr = VZLAB_BATCH_STOP_VGA_EDGE;
                            break;
                        }
                    const uint64_t rise_t = t_rise_base + i * cyc_ps;
                    const uint64_t fall_t = t_fall_base + i * cyc_ps;
                    step_edge(rise_t, 1u);
                    bool stop = false;
                    check_pmod(t_rise_base, i, 1u, stop);
                    step_edge(fall_t, 0u);
                    done = i + 1u;
                    if constexpr (TrackVga) {
                        auto* b = a.vga_bulk;
                        const uint32_t pr = Policy::read_vga_rgb(s);
                        const uint8_t ph = Policy::read_vga_hs(s), pv = Policy::read_vga_vs(s);
                        if (b && b->active && h_hs == b->expected_hs && h_vs == b->expected_vs && b->clk_in_line < b->max_clk_in_line) {
                            if (++b->clk_in_line && b->row_buf && b->sample_clks && b->px_idx < b->sample_count &&
                                b->clk_in_line == static_cast<uint32_t>(b->sample_clks[b->px_idx])) {
                                b->row_buf[b->px_idx++] = static_cast<uint16_t>(h_rgb);
                                if (h_rgb) b->row_nonblack = 1u;
                            }
                            sync_vga_bulk(b, h_rgb, pr, ph, pv);
                        } else {
                            sync_vga_bulk(b, h_rgb, pr, ph, pv);
                            if ((a.vga_cb && a.vga_cb(a.vga_ctx, rise_t, h_rgb, h_hs, h_vs) != 0) || (!a.vga_cb && b)) {
                                if (local_sr == VZLAB_BATCH_STOP_LIMIT) local_sr = VZLAB_BATCH_STOP_VGA_EDGE;
                                stop = true;
                            }
                        }
                        h_rgb = pr; h_hs = ph; h_vs = pv;
                    }
                    check_pmod(t_fall_base, i, 0u, stop);
                    leds.step(Policy::read_leds(s), i, local_lh, local_sr, stop);
                    if (VZLAB_UNLIKELY(stop)) break;
                }
            }
            leds.flush(done, local_lh);
            return done;
        };

        uint64_t done = 0u;
        if constexpr (kTier == VZLAB_BATCH_TIER_3B) {
            RootT* const __restrict rp = m.rtl->rootp;
            RootT local(rp->vlSymsp, "");
            Policy::copy_sra_state(local, *rp);
            Policy::set_clk(local, 1u);
            done = run_body(local);
            Policy::copy_sra_state(*rp, local);
        } else if constexpr (kTier == VZLAB_BATCH_TIER_3A) {
            Policy::set_clk(*m.rtl->rootp, 1u);
            done = run_body(*m.rtl->rootp);
        } else if constexpr (kTier == VZLAB_BATCH_TIER_1_5) {
            done = run_body(*m.rtl->rootp);
        } else {
            done = run_body(*m.rtl);
        }
        if constexpr (kHasLeds)
            for (unsigned b = 0u; b < 8u; ++b) a.led_high[b] += local_lh[b];
        a.stop_reason = local_sr;
        a.cur_pmod_in = local_pmod_in;
        a.pmod_changed = local_pmod_chg;
        return done;
    }

    template <bool TrackVga, bool TrackPmod>
    static uint64_t dispatch_led(Holder& m, const vzlab_model_inputs& sync_in, BatchArgs a) {
        if constexpr (kHasLeds)
            if (a.flags & VZLAB_BATCH_FLAG_BREAK_ON_LED) return step_batch_impl<TrackVga, TrackPmod, true>(m, sync_in, a);
        return step_batch_impl<TrackVga, TrackPmod, false>(m, sync_in, a);
    }

public:
    static int step_batch(void* opaque, uint64_t t_start_ps, uint64_t half_ps, uint64_t max_cycles,
                          uint32_t flags, const vzlab_model_inputs* in, const vzlab_model_ext_inputs* ext_in,
                          vzlab_model_outputs* out, vzlab_model_ext_outputs* ext_out, vzlab_vga_bulk_state* vga_bulk,
                          vzlab_vga_edge_cb vga_cb, void* vga_ctx, vzlab_pmod_change_cb pmod_cb, void* pmod_ctx,
                          vzlab_model_batch_result* result, char* error, size_t cap) {
        return guarded_call(out, ext_out, result, error, cap, "unknown model batch evaluation failure", [&] {
            if (!opaque || !in || !out || !result || !half_ps) { write_msg(error, cap, "invalid batch arguments"); return -1; }
            *result = vzlab_model_batch_result{};
            auto& m = *static_cast<Holder*>(opaque);
            vzlab_model_inputs sync_in = *in;
            sync_in.clk = 0u;
            eval_common(m, t_start_ps, &sync_in, ext_in, out, ext_out);
            if (!max_cycles) { result->stop_reason = VZLAB_BATCH_STOP_LIMIT; return 0; }

            uint32_t cur_pmod_in = ext_in ? ext_in->pmod_in : 0u, stop_reason = VZLAB_BATCH_STOP_LIMIT;
            bool pmod_changed = false;
            uint64_t total = 0u;
            while (total < max_cycles) {
                BatchArgs a{t_start_ps + total * (2ULL * half_ps), half_ps, max_cycles - total, flags,
                            vga_bulk, vga_cb, vga_ctx, pmod_cb, pmod_ctx, cur_pmod_in, pmod_changed,
                            result->led_high_cycles, stop_reason};
                const bool use_vga = kHasVga && (!kIsTier3 || vga_bulk || vga_cb);
                const bool use_pmod = kHasPmodOut && (!kIsTier3 || pmod_cb || (flags & VZLAB_BATCH_FLAG_BREAK_ON_PMOD));
                uint64_t seg = 0u;
                if (use_vga) {
                    if constexpr (kHasVga) seg = use_pmod ? dispatch_led<true, kHasPmodOut>(m, sync_in, a) : dispatch_led<true, false>(m, sync_in, a);
                } else if (use_pmod) {
                    if constexpr (kHasPmodOut) seg = dispatch_led<false, true>(m, sync_in, a);
                } else {
                    seg = dispatch_led<false, false>(m, sync_in, a);
                }
                if constexpr (kIsTier3) Policy::sync_tier3_exit(m.rtl->rootp);
                total += seg;
                if (pmod_changed) {
                    vzlab_model_ext_inputs ext{cur_pmod_in};
                    eval_common(m, t_start_ps + total * (2ULL * half_ps), &sync_in, &ext, out, ext_out);
                    if (stop_reason != VZLAB_BATCH_STOP_LIMIT) break;
                    continue;
                }
                break;
            }
            if constexpr (kTier != VZLAB_BATCH_TIER_1) {
                m.context.time(t_start_ps + total * (2ULL * half_ps));
                write_outputs(*m.rtl->rootp, out, ext_out);
            } else {
                write_outputs(*m.rtl, out, ext_out);
            }
            result->cycles_run = total;
            result->stop_reason = stop_reason;
            return 0;
        });
    }

    static const vzlab_model_api* model_api(const char* id) noexcept {
        static const vzlab_model_api t{2u, sizeof(vzlab_model_api), id, create, destroy, eval, create_seeded};
        return &t;
    }
    static const vzlab_model_ext_api* ext_api() noexcept {
        static constexpr uint32_t caps = (kHasPmod ? uint32_t(VZLAB_MODEL_CAP_PMOD) : 0u) | (kHasVga ? uint32_t(VZLAB_MODEL_CAP_VGA) : 0u);
        static const vzlab_model_ext_api t{VZLAB_MODEL_EXT_ABI_MAJOR, sizeof(vzlab_model_ext_api), caps, 0u, eval_ext};
        return &t;
    }
    static const vzlab_model_batch_api* batch_api() noexcept {
        static const vzlab_model_batch_api t{VZLAB_MODEL_BATCH_ABI_MAJOR, sizeof(vzlab_model_batch_api), kTier, 0u, step_batch};
        return &t;
    }
};

template <typename Policy>
class ArmShim {
public:
    using Holder = ModelHolder<typename Policy::ContextT, typename Policy::TopT>;
    static void* create(uint32_t mode, uint32_t seed) {
        try { return (mode <= 2u && seed <= static_cast<uint32_t>(INT32_MAX)) ? new Holder(mode, seed) : nullptr; } catch (...) { return nullptr; }
    }
    static void destroy(void* p) { delete static_cast<Holder*>(p); }
    static int eval(void* p, uint64_t t, const vzlab_arm_pins* in, vzlab_arm_values* out, char* e, size_t n) {
        return guarded_call(out, nullptr, nullptr, e, n, "arm model exception", [&] {
            if (!p || !in || !out) { write_msg(e, n, "null arm model pointer"); return -1; }
            auto& m = *static_cast<Holder*>(p);
            if (VZLAB_UNLIKELY(m.context.gotError())) { write_msg(e, n, "model is in fatal error state"); return -1; }
            m.context.time(t);
            Policy::apply_inputs(*m.rtl, in);
            m.rtl->eval();
            Policy::read_outputs(*m.rtl, out);
            return 0;
        });
    }
    static int read_vga(void* p, vzlab_arm_vga_values* out) {
        if (!p || !out) return -1;
        *out = vzlab_arm_vga_values{};
        Policy::read_vga_values(*static_cast<Holder*>(p)->rtl, out);
        return 0;
    }
    static const vzlab_arm_api* arm_api() noexcept {
        static const vzlab_arm_api t{1u, sizeof(vzlab_arm_api), create, destroy, eval};
        return &t;
    }
    static const vzlab_arm_ext_api* arm_ext_api() noexcept {
        static const vzlab_arm_ext_api t{VZLAB_ARM_EXT_VERSION, sizeof(vzlab_arm_ext_api), VZLAB_ARM_CAP_VGA, 0u, read_vga};
        return &t;
    }
};

} // namespace vzlab::user_shim
#endif // VZLAB_USER_RTL_SHIM_COMMON_HPP
