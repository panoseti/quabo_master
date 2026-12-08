# Generate the unmodified standalone BSP of microblaze_0 (run once; commit the result).
#   hsi -mode batch -source gen_bsp.tcl -tclargs <hdf> <mss> <ip_repo> <out_dir>
# <ip_repo> holds the drivers of the custom IPs (maroc_dc, maroc_slow_control).
lassign $argv hdf mss repo dir
hsi::open_hw_design $hdf
hsi::set_repo_path $repo
hsi::generate_bsp -dir $dir -sw_mss $mss
