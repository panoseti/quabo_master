`timescale 1ns / 1ps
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


module pps_cleaner #(
    // 200 MHz cycles per second, and the output pulse width (20 ms); smaller values only
    // for simulation
    parameter integer PERIOD = 200000000,
    parameter integer PULSE  = 4000000,
    // pps_out rises LEAD clk_200m cycles (5 ns each) before the clk_200m edge that samples
    // the next pps_in (pps_d0). 10 = 50 ns: with the PPS within +-24 ns of a 10 MHz edge
    // (PPS receiver +-4 ns, 10 MHz receiver +-20 ns), pps_out stays 25..70 ns before that
    // 10 MHz edge, so the WR core samples it on that edge, far from both neighbours.
    parameter integer LEAD   = 10
    )(
    input clk_10m_in,
    input pps_in,
    input hold,             // 1: hold the alignment in reset (pps_out = 0); asynchronous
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

// hold comes from the AXI GPIO (100 MHz): synchronize it to clk_200m
(* ASYNC_REG = "TRUE" *) reg [1:0] hold_sync = 2'b00;
always @(posedge clk_200m_bufg) hold_sync <= {hold_sync[0], hold};

// reset of the alignment (pps_enable, cnt, output): MMCM not locked, or held by software.
// After hold is released, the next rising edge of pps_in aligns the output again.
wire align_rst = sys_rst | hold_sync[1];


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
    if(align_rst)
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
    if(align_rst)
        cnt <= 0;
    else if(cnt >= PERIOD - 1)
        cnt <= 0;
    else if(pps_enable)
        cnt <= cnt + 1;
    else
        cnt <= 0;
end

// pulse width is 20ms
// The output leads the input by LEAD cycles (see LEAD). The 3 in OUT_START is the pipeline
// from the sampling edge to the output: cnt = n - 2 after the n-th edge counted from the
// edge that samples pps_in (pps_d0, pps_d1/pps_r, pps_enable), plus 1 for the output register.
// (The former combinational output, cnt >= 199999996, was LEAD = 2 without that register.)
// The output is registered (no glitches). It stays 0 until aligned, and starts with the
// first full pulse (the partial pulse right after the aligning edge is not output), so
// every edge WR sees has the aligned phase.
localparam integer OUT_START = PERIOD - 3 - LEAD;          // 199999987 for LEAD = 10
localparam integer OUT_END   = PULSE - 1 - (LEAD - 2);     // 20 ms pulse, as before
reg out_started = 1'b0;                      // first OUT_START reached since alignment
reg pps_out_r   = 1'b0;
always @(posedge clk_200m_bufg)
begin
    if(align_rst)
        begin
            out_started <= 1'b0;
            pps_out_r   <= 1'b0;
        end
    else
        begin
            if(pps_enable && cnt >= OUT_START)
                out_started <= 1'b1;
            pps_out_r <= pps_enable && ((cnt >= OUT_START) || (out_started && cnt <= OUT_END));
        end
end
assign pps_out = pps_out_r;

// 10MHz output is the input
assign clk_10m_out = clk_10m_in;

endmodule
