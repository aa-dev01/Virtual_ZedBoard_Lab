#include "plugin/host.hpp"
#include <iostream>

int sc_main(int argc, char** argv) {
    try {
        sc_core::sc_set_time_resolution(1, sc_core::SC_PS);
        if (argc != 5) throw vzlab::Error("usage: vzlab-device-demo MODEL ROM_PLUGIN OD_PLUGIN TRACE_CSV");
        vzlab::Config config; config.trace = true; config.builtin_rom = false;
        vzlab::Session s(argv[1], config);
        using namespace vzlab;
        s.devices().add(argv[2], "", {{"addr", NetId::addr, VZLAB_READ | VZLAB_SUBSCRIBE},
            {"reset_n", NetId::reset_n, VZLAB_READ}, {"rom_data", NetId::rom_data, VZLAB_DRIVE}});
        s.devices().add(argv[3], "", {{"sda", NetId::sda, VZLAB_READ | VZLAB_SUBSCRIBE | VZLAB_DRIVE, VZLAB_OPEN_DRAIN}});
        s.initialize();
        for (uint64_t t = 0; t <= 35; ++t) {
            auto value = s.run_until(t);
            std::cout << "time_ps=" << t << " addr=" << unsigned(value.addr) << " rom_data=" << unsigned(value.rom_data)
                      << " captured=" << unsigned(value.captured) << " sda=" << unsigned(value.sda) << '\n';
        }
        s.capture().write_csv(argv[4]);
        std::cout << "publications=" << s.devices().publications().size() << " settled=" << s.snapshot().settled << '\n';
        return 0;
    } catch (const std::exception& e) { std::cerr << "device demo: " << e.what() << '\n'; return 1; }
}
