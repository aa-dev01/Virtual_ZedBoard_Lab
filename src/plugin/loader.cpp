#include "plugin/loader.hpp"
#include "common/logic.hpp"
#include <dlfcn.h>

namespace vzlab::plugin {
Library::Library(const std::filesystem::path& path) {
    mapping_ = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!mapping_) throw Error("cannot load device plugin " + path.string() + ": " + dlerror());
    dlerror();
    auto entry = reinterpret_cast<vzlab_plugin_entry_fn>(dlsym(mapping_, "vzlab_plugin_entry_v1"));
    if (const char* error = dlerror()) throw Error("missing vzlab_plugin_entry_v1: " + std::string(error));
    api_ = entry();
    if (!api_) throw Error("plugin entry returned NULL");
    if (api_->header.abi_major != 1) throw Error("plugin ABI major mismatch");
    if (api_->header.struct_bytes < VZLAB_PLUGIN_REQUIRED_BYTES) throw Error("plugin ABI table truncated");
    if (api_->header.flags) throw Error("unsupported plugin ABI flags");
    if (!api_->identity || !api_->create || !api_->connect || !api_->reset || !api_->start ||
        !api_->dispatch || !api_->stop || !api_->destroy) throw Error("missing required plugin callback/identity");
}
const void* Library::extension(const char* name) const {
    return api_->header.struct_bytes >= sizeof(vzlab_plugin_v1) && api_->extension ? api_->extension(name) : nullptr;
}
} // namespace vzlab::plugin
