#The following pblock definition was useful to get rid of timing violations associated with the fast reset
#  nets between the Elapsed Time counters (4-phase counters at 250MHz, thus 1ns reset paths).
#  When the triggers were remapped for the BGA version, these caused a placement problem.  But no timing errors cropped up.
#  If timing errors come back, we may need to revisit these
#create_pblock pblock_ctr_reset
#add_cells_to_pblock [get_pblocks pblock_ctr_reset] [get_cells -quiet [list base_mb_i/elapsed_time_gen_0/inst/counter_reset_1_reg base_mb_i/elapsed_time_gen_0/inst/counter_reset_2_reg base_mb_i/elapsed_time_gen_0/inst/counter_reset_3_reg]]
#resize_pblock [get_pblocks pblock_ctr_reset] -add {SLICE_X30Y39:SLICE_X31Y40}

#These constraints prevent some critical warnings from being issued during implementation
set_property IOB FALSE [get_cells base_mb_i/axi_quad_spi_0/U0/NO_DUAL_QUAD_MODE.QSPI_NORMAL/QSPI_LEGACY_MD_GEN.QSPI_CORE_INTERFACE_I/LOGIC_FOR_MD_0_GEN.SPI_MODULE_I/RATIO_NOT_EQUAL_4_GENERATE.SCK_O_NQ_4_NO_STARTUP_USED.SCK_O_NE_4_FDRE_INST]
set_property IOB FALSE [get_cells base_mb_i/axi_quad_spi_1/U0/NO_DUAL_QUAD_MODE.QSPI_NORMAL/QSPI_LEGACY_MD_GEN.QSPI_CORE_INTERFACE_I/LOGIC_FOR_MD_0_GEN.SPI_MODULE_I/RATIO_NOT_EQUAL_4_GENERATE.SCK_O_NQ_4_NO_STARTUP_USED.SCK_O_NE_4_FDRE_INST]

# ---------------------------------------------------------------------------
# elapsed_time_gen: 1 ns reset paths between the four 250 MHz phases
#   one_pps_sync250_0/_d1 (clk_250) -> LUT2 edge detect (net counter_reset_0)
#     -> counter_reset_1 (clk_250_1) -> counter_reset_2 (clk_250_2) -> counter_reset_3 (clk_250_3)
# Each hop has 1 ns minus ~0.23 ns clock skew and ~0.19 ns clock uncertainty, which leaves
# ~0.6 ns for clock-to-out and one route, so the cells, BELs and LUT pins below were chosen by
# trying the candidates on a routed design (ECO) and keeping the fastest one of each path:
#   setup slack s0->1 +0.049, d1->1 +0.120, 1->2 +0.016, 2->3 +0.046 ns (ECO estimate).
# A slice has a single clock, so each phase uses its own slice.
# Without these constraints phys_opt replicated counter_reset_1 (or counter_reset_2) and the
# replica missed timing (WNS -0.256 ns). DONT_TOUCH on the cells alone did not stop the
# replication of counter_reset_2, so the nets are DONT_TOUCH as well.
set_property DONT_TOUCH TRUE [get_cells [list \
    base_mb_i/elapsed_time_gen_0/inst/one_pps_sync250_0_reg \
    base_mb_i/elapsed_time_gen_0/inst/one_pps_sync250_0_d1_reg \
    base_mb_i/elapsed_time_gen_0/inst/counter_reset_1_reg \
    base_mb_i/elapsed_time_gen_0/inst/counter_reset_2_reg \
    base_mb_i/elapsed_time_gen_0/inst/counter_reset_3_reg]]
set_property DONT_TOUCH TRUE [get_nets [list \
    base_mb_i/elapsed_time_gen_0/inst/one_pps_sync250_0 \
    base_mb_i/elapsed_time_gen_0/inst/one_pps_sync250_0_d1 \
    base_mb_i/elapsed_time_gen_0/inst/counter_reset_0 \
    base_mb_i/elapsed_time_gen_0/inst/counter_reset_1 \
    base_mb_i/elapsed_time_gen_0/inst/counter_reset_2]]

# clk_250: the two 1PPS samples
set_property BEL AFF [get_cells base_mb_i/elapsed_time_gen_0/inst/one_pps_sync250_0_reg]
set_property LOC SLICE_X86Y9 [get_cells base_mb_i/elapsed_time_gen_0/inst/one_pps_sync250_0_reg]
set_property BEL CFF [get_cells base_mb_i/elapsed_time_gen_0/inst/one_pps_sync250_0_d1_reg]
set_property LOC SLICE_X86Y9 [get_cells base_mb_i/elapsed_time_gen_0/inst/one_pps_sync250_0_d1_reg]
# clk_250_1: edge-detect LUT2 (the driver of net counter_reset_0; it exists only after synthesis,
# hence -quiet) in the slice of counter_reset_1. I0 = one_pps_sync250_0, I1 = one_pps_sync250_0_d1.
set_property BEL A6LUT [get_cells -quiet -filter {REF_NAME =~ LUT*} -of_objects [get_pins -quiet -leaf -filter {DIRECTION == OUT} -of_objects [get_nets -quiet base_mb_i/elapsed_time_gen_0/inst/counter_reset_0]]]
set_property LOC SLICE_X87Y9 [get_cells -quiet -filter {REF_NAME =~ LUT*} -of_objects [get_pins -quiet -leaf -filter {DIRECTION == OUT} -of_objects [get_nets -quiet base_mb_i/elapsed_time_gen_0/inst/counter_reset_0]]]
set_property LOCK_PINS {I0:A5 I1:A6} [get_cells -quiet -filter {REF_NAME =~ LUT*} -of_objects [get_pins -quiet -leaf -filter {DIRECTION == OUT} -of_objects [get_nets -quiet base_mb_i/elapsed_time_gen_0/inst/counter_reset_0]]]
set_property BEL AFF [get_cells base_mb_i/elapsed_time_gen_0/inst/counter_reset_1_reg]
set_property LOC SLICE_X87Y9 [get_cells base_mb_i/elapsed_time_gen_0/inst/counter_reset_1_reg]
# clk_250_2 / clk_250_3: one CLB above
set_property BEL AFF [get_cells base_mb_i/elapsed_time_gen_0/inst/counter_reset_2_reg]
set_property LOC SLICE_X87Y10 [get_cells base_mb_i/elapsed_time_gen_0/inst/counter_reset_2_reg]
set_property BEL CFF [get_cells base_mb_i/elapsed_time_gen_0/inst/counter_reset_3_reg]
set_property LOC SLICE_X86Y10 [get_cells base_mb_i/elapsed_time_gen_0/inst/counter_reset_3_reg]
