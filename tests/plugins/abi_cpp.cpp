#include <vzlab/plugin_v1.h>
#include <type_traits>
static_assert(std::is_standard_layout_v<vzlab_plugin_v1> && std::is_trivially_copyable_v<vzlab_event>);
static_assert(alignof(vzlab_value) == 8 && offsetof(vzlab_plugin_v1, extension) == 80);
int main() { return 0; }
