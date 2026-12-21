`timescale 1ns / 1ps
// pps_cleaner_ref: the original pps_cleaner.v (quabo_master ad0a470), the reference of
// tb_pps_cleaner.v. Changes: module name, and the constants as parameters
// (199999999 -> PERIOD-1, 199999996 -> PERIOD-4, 4000000 -> PULSE).
//////////////////////////////////////////////////////////////////////////////////
// Company: 
// Engineer: 
// 
// Create Date: 02/23/2026 10:03:48 AM
// Design Name: 
// Module Name: pps_cleaner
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


module pps_cleaner_ref #(
    parameter integer PERIOD = 200000000,
    parameter integer PULSE  = 4000000
    )(
    input clk_10m_in,
    input pps_in,
    output clk_10m_out,
    output pps_out
    );
 
 wire clk_200m;
 wire clk_fb;
 wire mmcm_locked;
 // power-on rst
 reg [15:0] rst_cnt = 0;
 reg mmcm_rst = 1'b1;
 always @(posedge clk_10m_in) begin
    if (rst_cnt < 16'd1000)
         begin
            rst_cnt <= rst_cnt + 1'b1;
            mmcm_rst <= 1'b1;
    end 
        else 
    begin
            mmcm_rst <= 1'b0;
            rst_cnt <= rst_cnt;
    end
 end
    
 wire clk_fb_bufg;
 
 MMCME2_BASE #(
      .BANDWIDTH("OPTIMIZED"),   // Jitter programming (OPTIMIZED, HIGH, LOW)
      .CLKFBOUT_MULT_F(60.0),     // Multiply value for all CLKOUT (2.000-64.000).
      .CLKFBOUT_PHASE(0.0),      // Phase offset in degrees of CLKFB (-360.000-360.000).
      .CLKOUT0_DIVIDE_F(3),    // Divide amount for CLKOUT0 (1.000-128.000).
      .CLKIN1_PERIOD(100.0),
      // CLKOUT0_DUTY_CYCLE - CLKOUT6_DUTY_CYCLE: Duty cycle for each CLKOUT (0.01-0.99).
      .CLKOUT0_DUTY_CYCLE(0.5),
      // CLKOUT0_PHASE - CLKOUT6_PHASE: Phase offset for each CLKOUT (-360.000-360.000).
      .CLKOUT0_PHASE(0.0),
      .DIVCLK_DIVIDE(1),         // Master division value (1-106)
      .REF_JITTER1(0.01),         // Reference input jitter in UI (0.000-0.999).
      .STARTUP_WAIT("FALSE")     // Delays DONE until MMCM is locked (FALSE, TRUE)
   )
   sample_clk_gen (
      // Clock Outputs: 1-bit (each) output: User configurable clock outputs
      .CLKOUT0(clk_200m),     // 1-bit output: CLKOUT0
      // Feedback Clocks: 1-bit (each) output: Clock feedback ports
      .CLKFBOUT(clk_fb),   // 1-bit output: Feedback clock
      // Status Ports: 1-bit (each) output: MMCM status ports
      .LOCKED(mmcm_locked),       // 1-bit output: LOCK
      // Clock Inputs: 1-bit (each) input: Clock input
      .CLKIN1(clk_10m_in),       // 1-bit input: Clock
      // Control Ports: 1-bit (each) input: MMCM control ports
      .PWRDWN(1'b0),       // 1-bit input: Power-down
      .RST(mmcm_rst),             // 1-bit input: Reset
      // Feedback Clocks: 1-bit (each) input: Clock feedback ports
      .CLKFBIN(clk_fb_bufg)      // 1-bit input: Feedback clock
   );


wire clk_200m_bufg;
BUFG sample_clk_bufg (
      .O(clk_200m_bufg), // 1-bit output: Clock output
      .I(clk_200m)  // 1-bit input: Clock input
   );
   
BUFG clk_fb_bufg_inst(
    .O(clk_fb_bufg),
    .I(clk_fb)
);

reg [3:0] rst_sync_reg;

always @(posedge clk_200m_bufg or negedge mmcm_locked) begin
    if (!mmcm_locked) begin
        rst_sync_reg <= 4'b1111;
    end else begin
        rst_sync_reg <= {rst_sync_reg[2:0], 1'b0};
    end
end

wire sys_rst;
assign sys_rst = rst_sync_reg[3];



// capture the pps rising edge
reg pps_d0 = 0, pps_d1 = 0, pps_d2=0;
wire pps_r;
always @(posedge clk_200m_bufg)
begin
    if(sys_rst)
        begin
            pps_d0 <= 0;
            pps_d1 <= 0;
            pps_d2 <= 0;
        end
    else
        begin
            pps_d0 <= pps_in;
            pps_d1 <= pps_d0;
            pps_d2 <= pps_d1;
        end
end  
assign pps_r = pps_d1 & (~pps_d2) & ~sys_rst;

// gen pps enable 
reg pps_enable = 0;
always @(posedge clk_200m_bufg)
begin
    if(sys_rst)
        pps_enable <= 0;
    else if(pps_r)
        pps_enable <= 1;
    else
        pps_enable <= pps_enable;
end

// output 1pps
reg [27:0] cnt = 0;
always @(posedge clk_200m_bufg)
begin
    if(sys_rst)
        cnt <= 0;
    else if(cnt >= PERIOD - 1)
        cnt <= 0;
    else if(pps_enable)
        cnt <= cnt + 1;
    else
        cnt <= 0;
end

// pulse width is 20ms
// make the phase offset between the internal 1pps and 10MHz the same as the input 
assign pps_out = (cnt <= PULSE) || (cnt >= PERIOD - 4);

// 10MHz output is the input
assign clk_10m_out = clk_10m_in;

endmodule
