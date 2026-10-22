#pragma once
#include "vzlab/plugin_v1.h"
#include <filesystem>

namespace vzlab::plugin {
class Library {
public:
    explicit Library(const std::filesystem::path& path);
    const vzlab_plugin_v1& api() const { return *api_; }
    const void* extension(const char* name) const;
private:
    // Intentionally pinned until OS process exit, including rejected tables.
    void* mapping_{};
    const vzlab_plugin_v1* api_{};
};
} // namespace vzlab::plugin
