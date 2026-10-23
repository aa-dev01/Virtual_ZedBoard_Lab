set pagination off
set confirm off
target remote /tmp/vz-pr5-negative-hk68q4jl/unavailable-target
info registers pc cpsr
x/i $pc
printf "VZLAB_LINUX_GDB_HALTED\n"
