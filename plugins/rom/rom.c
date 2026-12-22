/* Fresh C11 public-boundary ROM fixture; not a historical ABI reproduction. */
#include <vzlab/combinational_rom_ext_v1.h>
#include <vzlab/plugin_v1.h>
#include <stdlib.h>
#include <string.h>

typedef struct rom { const vzlab_host_v1* host; vzlab_pin address, reset; vzlab_driver data; } rom;
static vzlab_status create(const vzlab_host_v1* h, const vzlab_instance_v1* d, void** out) {
    rom* r;
    if (!h || !d || !out || h->header.abi_major != 1 || h->header.struct_bytes < VZLAB_HOST_REQUIRED_BYTES ||
        d->header.abi_major != 1 || d->header.struct_bytes < sizeof(*d)) return VZLAB_E_ABI;
    r = (rom*)calloc(1, sizeof(*r)); if (!r) return VZLAB_E_CAPACITY;
    r->host = h; *out = r; return VZLAB_OK;
}
static vzlab_status connect(void* state) {
    rom* r = (rom*)state; const vzlab_host_v1* h = r->host; vzlab_status s;
    s = h->resolve(h->context, "addr", 8, VZLAB_READ | VZLAB_SUBSCRIBE, &r->address); if (s) return s;
    s = h->resolve(h->context, "reset_n", 1, VZLAB_READ, &r->reset); if (s) return s;
    return h->bind(h->context, "rom_data", 8, VZLAB_PUSH_PULL, &r->data);
}
static uint8_t lookup(uint8_t address) {
    uint8_t data = (uint8_t)(address * 13 + 7);
#ifdef VZLAB_BAD_ROM
    data ^= 1; /* Deliberately broken test build. */
#endif
    return data;
}
static vzlab_status evaluate(rom* r) {
    vzlab_logic64 address, data = {0, 0, 0, 8, 0};
    vzlab_status s = r->host->read(r->host->context, r->address, &address);
    if (s) return s;
    if (address.x_mask || address.z_mask) return VZLAB_E_PLUGIN;
    data.bits = lookup((uint8_t)address.bits);
    return r->host->drive(r->host->context, r->data, &data);
}
static vzlab_status reset(void* state) {
    rom* r = (rom*)state; vzlab_logic64 level;
    vzlab_status s = r->host->read(r->host->context, r->reset, &level);
    if (s) return s;
    if (level.bits || level.x_mask || level.z_mask) return VZLAB_E_PLUGIN;
    return evaluate(r);
}
static vzlab_status start(void* state) { return evaluate((rom*)state); }
static vzlab_status dispatch(void* state, const vzlab_batch_v1* batch) {
    rom* r = (rom*)state; uint32_t n;
    if (!batch || batch->header.abi_major != 1 || batch->header.struct_bytes < sizeof(*batch) ||
        batch->header.flags || batch->stride < sizeof(vzlab_event) || batch->stride % 8 || batch->count > 4096 ||
        (batch->count && (!batch->events || (uintptr_t)batch->events % 8))) return VZLAB_E_ABI;
    for (n = 0; n < batch->count; ++n) {
        const vzlab_event* e = (const vzlab_event*)((const unsigned char*)batch->events + (size_t)n * batch->stride);
        if (e->kind != VZLAB_EVENT_PIN || e->flags || e->target != r->address) return VZLAB_E_ARGUMENT;
    }
    return evaluate(r);
}
static vzlab_status stop(void* state) { (void)state; return VZLAB_OK; }
static void destroy(void* state) { free(state); }
/* Lets the host batch clock cycles: rom_data depends on nothing but the current address. */
static const vzlab_combinational_rom_ext_v1 rom_ext = {VZLAB_HEADER(vzlab_combinational_rom_ext_v1), lookup};
static const void* extension(const char* name) {
    return name && strcmp(name, VZLAB_COMBINATIONAL_ROM_EXT) == 0 ? &rom_ext : NULL;
}
static const vzlab_plugin_v1 api = {VZLAB_HEADER(vzlab_plugin_v1), "vzlab.sample.rom/1", create, connect,
    reset, start, dispatch, stop, destroy, extension};
VZLAB_EXPORT const vzlab_plugin_v1* vzlab_plugin_entry_v1(void) { return &api; }
