# Firmware ID of the Quabo (from quabo_master/scripts/create_binfile.tcl), run on the routed
# design before write_bitstream. $VERSION: 4 characters, e.g. 0216.
# The 64-bit INIT of ROM64X1_FWID = the 4 ASCII characters + (epoch seconds - 1e9), hex.
if {[string length $VERSION] != 4} { set VERSION 0000 }
set trunc_seconds [expr {[clock seconds] - 1000000000}]
set trunc_seconds_hex [format %08X $trunc_seconds]
scan $VERSION %c%c%c%c c0 c1 c2 c3
set init_string [format "64'h%02X%02X%02X%02X%s" $c0 $c1 $c2 $c3 $trunc_seconds_hex]
puts "FWID: version $VERSION, epoch-1e9 $trunc_seconds (0x$trunc_seconds_hex), INIT $init_string"
set_property INIT $init_string [get_cells -hierarchical *ROM64X1_FWID*]
fpgabuild::set_var FWID_TIME $trunc_seconds_hex
