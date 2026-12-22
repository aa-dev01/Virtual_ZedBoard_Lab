// Shared by the user-RTL shims that tools/user_rtl.py compiles next to a Verilated design.
// The including translation unit provides the Verilated class `Vvzlab_user`.
#pragma once
#include <algorithm>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>

__attribute__((visibility("hidden")))
void vl_fatal(const char* filename, int linenum, const char*, const char* msg) VL_MT_UNSAFE {
    if (VerilatedContext* ctx = Verilated::threadContextp()) {
        ctx->gotError(true);
        ctx->gotFinish(true);
    }
    Verilated::runFlushCallbacks();
    const char* file = (filename != nullptr && *filename != '\0') ? filename : "<rtl>";
    const char* text = (msg != nullptr && *msg != '\0') ? msg : "Verilog $fatal";
    throw std::runtime_error(std::string(file) + ":" + std::to_string(linenum) + ": " + text);
}

namespace {

struct Model {
    VerilatedContext context;
    std::unique_ptr<Vvzlab_user> rtl;

    Model(uint32_t mode, uint32_t seed) {
        context.threads(1);
        context.randReset(static_cast<int>(mode));
        context.randSeed(static_cast<int>(seed));
        rtl = std::make_unique<Vvzlab_user>(&context);
    }
    ~Model() {
        try {
            rtl->final();
        } catch (...) {
        }
    }
    Model(const Model&) = delete;
    Model& operator=(const Model&) = delete;

    void require_healthy(const char* message) const {
        if (VL_UNLIKELY(context.gotError())) throw std::runtime_error(message);
    }
};

void write_msg(char* out, size_t n, const char* text) noexcept {
    if (out != nullptr && n > 0u) std::snprintf(out, n, "%s", text);
}

bool valid_seed(uint32_t mode, uint32_t seed) noexcept {
    return mode <= 2u && seed <= static_cast<uint32_t>(INT32_MAX);
}

template <typename T>
void clear(T* value) noexcept {
    if (value != nullptr) *value = T{};
}

// Runs `body`; an exception becomes `on_error()`, a message for the host and -1.
template <typename Body, typename OnError>
int guarded(char* error, size_t capacity, const char* unknown, Body&& body, OnError&& on_error) noexcept {
    try {
        body();
        return 0;
    } catch (const std::exception& e) {
        on_error();
        write_msg(error, capacity, e.what());
    } catch (...) {
        on_error();
        write_msg(error, capacity, unknown);
    }
    return -1;
}

} // namespace
