`timescale 1ns / 1ps
//////////////////////////////////////////////////////////////////////////////////
// Company: 
// Engineer: 
// 
// Create Date: 10/15/2018 08:17:07 AM
// Design Name: 
// Module Name: elapsed_time_gen
// Project Name: 
// Target Devices: 
// Tool Versions: 
// Description: 
// 
// Dependencies: 
// 
// Revision:
// Revision 0.01 - File Created
// Additional Comments:
// 
//////////////////////////////////////////////////////////////////////////////////


module elapsed_time_gen(
    input clk_250,
    input clk_250_1,
    input clk_250_2,
    input clk_250_3,
    input clk_62m5,
    input one_pps,
    output [28:0] elapsed_time0,
    output [28:0] elapsed_time1,
    output [28:0] elapsed_time2,
    output [28:0] elapsed_time3
    );
    
//Register the one_pps signal with the 62.5MHz then the 250MHz
//(one_pps is synchronous to sysclk_in, from which clk_62m5 and the four 250MHz phases are derived)
reg one_pps_sync62m5 = 1'b0;
always @ (posedge clk_62m5) one_pps_sync62m5 <= one_pps;

//Counter resets
//  The four 250MHz clocks are 0/90/180/270 degrees apart (1ns steps), and counter k must be reset
//  k ns after counter 0. Timing of every reset is the same as the original chained design
//  (reset_0 -> reset_1 -> reset_2 -> reset_3), but:
//  1. the rising-edge detection is a register (no LUT on the 1ns path):
//       counter_reset_0 <= sync62m5 & ~sync250_0  ==  sync250_0 & ~sync250_0_d1 one cycle later
//  2. the copy sent to the other phases (counter_reset_0_x) is separate from the one that resets
//     the 29-bit counter 0, so it has a small fanout and can be placed next to counter_reset_1;
//  3. every phase takes its reset directly from phase 0, so 0->90 has 1ns, 0->180 2ns and 0->270 3ns
//     (instead of three 1ns hops). Each phase still samples the 4ns-wide pulse exactly once, on the
//     same edge as before.
//  DONT_TOUCH keeps synthesis from merging the two equal phase-0 registers and keeps phys_opt from
//  replicating the registers on the 1ns path.
reg one_pps_sync250_0 = 1'b0;
reg counter_reset_0 = 1'b0;                              // resets counter 0 (phase 0 -> phase 0, 4ns)
(* DONT_TOUCH = "TRUE" *) reg counter_reset_0_x = 1'b0;  // to the other phases only
always @ (posedge clk_250) begin
    one_pps_sync250_0 <= one_pps_sync62m5;
    counter_reset_0   <= one_pps_sync62m5 & ~one_pps_sync250_0;
    counter_reset_0_x <= one_pps_sync62m5 & ~one_pps_sync250_0;
end

(* DONT_TOUCH = "TRUE" *) reg counter_reset_1 = 1'b0;    // phase 0 -> 90: 1ns
reg counter_reset_2 = 1'b0;                              // phase 0 -> 180: 2ns
reg counter_reset_3 = 1'b0;                              // phase 0 -> 270: 3ns
always @ (posedge clk_250_1) counter_reset_1 <= counter_reset_0_x;
always @ (posedge clk_250_2) counter_reset_2 <= counter_reset_0_x;
always @ (posedge clk_250_3) counter_reset_3 <= counter_reset_0_x;

//Implement four counters with four phases
//Counter- 29 bits at 250MHz gives a wrap time > 1sec
//PHASE 0
reg [28:0] ET0_counter = 0;
reg [28:0] ET0_reg = 0;
always @ (posedge clk_250) begin
    if (counter_reset_0) ET0_counter <= 0;
    else if(ET0_counter == 249999999)
        ET0_counter <= 0;
    else 
        ET0_counter <= ET0_counter + 1;
    ET0_reg <= ET0_counter;
end
//PHASE 1
reg [28:0] ET1_counter = 0;
reg [28:0] ET1_reg = 0;
always @ (posedge clk_250_1) begin
    if (counter_reset_1) ET1_counter <= 0;
    else if(ET1_counter == 249999999)
        ET1_counter <= 0;
    else
        ET1_counter <= ET1_counter + 1;
    ET1_reg <= ET1_counter;
end
//PHASE 2
reg [28:0] ET2_counter = 0;
reg [28:0] ET2_reg = 0;
always @ (posedge clk_250_2) begin
    if (counter_reset_2) ET2_counter <= 0;
    else if(ET2_counter == 249999999)
        ET2_counter <= 0;
    else
        ET2_counter <= ET2_counter + 1;
    ET2_reg <= ET2_counter;
end
//PHASE 3
reg [28:0] ET3_counter = 0;
reg [28:0] ET3_reg = 0;
always @ (posedge clk_250_3) begin
    if (counter_reset_3) ET3_counter <= 0;
    else if(ET3_counter == 249999999)
        ET3_counter <= 0;
    else
        ET3_counter <= ET3_counter + 1;
    ET3_reg <= ET3_counter;
end

assign elapsed_time0 = ET0_reg;
assign elapsed_time1 = ET1_reg;
assign elapsed_time2 = ET2_reg;
assign elapsed_time3 = ET3_reg;

endmodule
