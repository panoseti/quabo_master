// dsync: synchronizes the 1PPS (PPS_IO_0/pps_inside_out) to the 100 MHz clock for
// flash_control_0 and maroc_dc_0 (one_pps).
//
// quabo_master (branch dev, c1d0a21) has hdl/dsync.v as a pass-through (assign dout = din).
// This project uses a two-flip-flop synchronizer instead, because:
//  - timing.xdc has
//      set_false_path -from [get_ports pps_inout_0] -to [get_pins base_mb_i/dsync_0/inst/sync0_reg/D]
//    which needs the first register (sync0); without it the false path matches nothing and
//    pps_inout_0 is timed as a synchronous input (WNS -11.472 ns, 118 endpoints).
//  - maroc_dc uses one_pps directly in pps_rst = one_pps & ~one_pps_reg (axi_clk, 100 MHz),
//    so one_pps must already be synchronous to that clock.
module dsync (
    input  wire clk,
    input  wire din,
    output wire dout
);
    (* ASYNC_REG = "TRUE" *) reg sync0 = 1'b0;
    (* ASYNC_REG = "TRUE" *) reg sync1 = 1'b0;
    always @(posedge clk) begin
        sync0 <= din;
        sync1 <= sync0;
    end
    assign dout = sync1;
endmodule
