#include <vzlab/plugin_v1.h>
static vzlab_plugin_v1 api;
#ifndef BAD_KIND
#define BAD_KIND 0
#endif
#if BAD_KIND == 4
VZLAB_EXPORT const vzlab_plugin_v1* wrong_entry(void) { return &api; }
#else
VZLAB_EXPORT const vzlab_plugin_v1* vzlab_plugin_entry_v1(void) {
    api.header.abi_major = BAD_KIND == 1 ? 2 : 1;
    api.header.abi_minor = 77;
    api.header.struct_bytes = BAD_KIND == 2 ? 16 : sizeof(api);
    api.header.flags = BAD_KIND == 5 ? 1 : 0;
    return BAD_KIND == 3 ? NULL : &api;
}
#endif
