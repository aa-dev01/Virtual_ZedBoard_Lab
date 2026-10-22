#include <vzlab/plugin_v1.h>
int main(void) {
    vzlab_event event = {0}; vzlab_message message = {0};
    return sizeof(event) == 80 && sizeof(message) == 48 && _Alignof(vzlab_value) == 8 ? 0 : 1;
}
