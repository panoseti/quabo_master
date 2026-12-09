`timescale 1ns / 1ps
// Testbench of pps_cleaner (hw/rtl/pps_cleaner.v). Run with run.sh.
//
// "1 s" is shortened to PERIOD = 2000 clk_200m cycles = 10 us. The 200 MHz clock comes from
// the MMCM model inside the DUT, from the 10 MHz input clk10.
//
// Checks:
//  - model:  pps_out of the DUT (LEAD = 10) against a behavioural model at every clk_200m
//            edge. Model: the first pps_in rising edge sampled by clk_200m while not aligned
//            and not held aligns (t_align); pps_out then rises at t_align + k*SEC - LEAD*5 ns
//            for k >= 1 and is high for PULSE+5 cycles; it is 0 while not aligned or held.
//  - ref:    a second DUT with LEAD = 2 against the original pps_cleaner (pps_cleaner_ref.v),
//            cycle by cycle once aligned (the original timing must be unchanged).
//  - WR:     the first 10 MHz rising edge after each pps_out rise is the nominal 10 MHz edge
//            of the PPS (what the WR aligner samples), with >= 20 ns margin on both sides.
// pps_in edges are placed at x.x5 ns, never on a clk_200m edge (multiples of 5 ns), so the
// testbench and the DUT always see the same sampled value.
//
// Scenarios: S1 power-up alignment, S2 hold, S3 release and re-align to a new phase,
// S4 release while pps_in is high, S5 glitches, S6 +-24 ns phase with +-4 ns jitter (WR
// sampling), S7 missing PPS, S8 reference comparison (all the time).
module tb_pps_cleaner;
    localparam integer PERIOD = 2000;
    localparam integer PULSE  = 400;
    localparam integer LEAD   = 10;
    localparam real    CLK    = 5.0;                  // clk_200m period, ns
    localparam real    SEC    = PERIOD * CLK;         // "1 s"
    localparam real    W      = (PULSE + 5) * CLK;    // pps_out pulse width
    localparam real    IN_W   = 2000.0;               // pps_in pulse width

    // ---------------------------------------------------------------- DUTs
    reg clk10 = 1'b0;
    always #50 clk10 = ~clk10;
    reg pps_in = 1'b0, hold = 1'b0;
    wire pps_out, pps_out2, pps_ref, c10_1, c10_2, c10_3;

    pps_cleaner #(.PERIOD(PERIOD), .PULSE(PULSE), .LEAD(LEAD)) dut (
        .clk_10m_in(clk10), .pps_in(pps_in), .hold(hold), .clk_10m_out(c10_1), .pps_out(pps_out));
    pps_cleaner #(.PERIOD(PERIOD), .PULSE(PULSE), .LEAD(2)) dut2 (
        .clk_10m_in(clk10), .pps_in(pps_in), .hold(1'b0), .clk_10m_out(c10_2), .pps_out(pps_out2));
    pps_cleaner_ref #(.PERIOD(PERIOD), .PULSE(PULSE)) u_ref (
        .clk_10m_in(clk10), .pps_in(pps_in), .clk_10m_out(c10_3), .pps_out(pps_ref));

    wire clk = dut.clk_200m_bufg;

    // ---------------------------------------------------------------- PPS generator
    // One pulse per "second", p ns (+ jitter) after the nominal 10 MHz edge (every 100th edge).
    integer k10 = 0, seed = 1;
    reg     gen_on = 1'b0;
    real    p = 0.05, jamp = 0.0, jit, dly, t_nom = 0.0;
    event   ev_pps;
    always @(posedge clk10) begin
        k10 = k10 + 1;
        if (k10 % 100 == 0) t_nom = $realtime;
        if (gen_on && k10 % 100 == 99) begin
            jit = (($random(seed) % 41) / 10.0) * (jamp / 4.0);   // -jamp .. +jamp, 0.1 ns steps
            dly = 100.0 + p + jit;
            -> ev_pps;
        end
    end
    always @(ev_pps) begin #(dly); pps_in = 1'b1; #(IN_W); pps_in = 1'b0; end

    task glitch(input real w); begin pps_in = 1'b1; #(w); pps_in = 1'b0; end endtask

    // wait for 10 MHz edge number n (0..99) of the current "second", plus 3.35 ns
    task at_edge(input integer n); begin
        @(posedge clk10); while (k10 % 100 != n) @(posedge clk10); #3.35;
    end endtask
    task run_sec(input real s); begin #(s * SEC); end endtask

    // ---------------------------------------------------------------- model
    reg     aligned_m = 1'b0, hold_m = 1'b0, v_prev = 1'b0, checking = 1'b0;
    real    t_align = 0.0, t_skip = 0.0, t_rel = 0.0;
    integer n_align = 0;
    always @(posedge hold) begin aligned_m = 1'b0; hold_m = 1'b1; t_skip = $realtime + 25.0; end
    always @(negedge hold) begin hold_m = 1'b0; t_rel = $realtime + 15.0; end
    always @(posedge clk) begin
        if (checking && pps_in && !v_prev && !hold_m && $realtime > t_rel && !aligned_m) begin
            aligned_m = 1'b1;
            t_align   = $realtime;
            n_align   = n_align + 1;
            $display("    aligned at %0.2f ns (%0.2f ns after the nominal 10 MHz edge)", t_align, t_align - t_nom);
        end
        v_prev = pps_in;
    end

    integer nchk = 0, nerr = 0;
    reg     e;
    real    tf, ph;
    always @(posedge clk) begin
        #1;
        if (checking && $realtime > t_skip) begin
            e = 1'b0;
            if (aligned_m) begin
                tf = t_align + SEC - LEAD * CLK;
                if ($realtime >= tf) begin
                    ph = $realtime - tf;
                    ph = ph - SEC * $rtoi(ph / SEC);          // ph >= 0
                    e  = (ph < W);
                end
            end
            nchk = nchk + 1;
            if (pps_out !== e) begin
                nerr = nerr + 1;
                if (nerr <= 10) $display("  MODEL MISMATCH t=%0.2f: pps_out=%b, expected %b", $realtime, pps_out, e);
            end
        end
    end

    // ---------------------------------------------------------------- reference comparison
    integer nref = 0, nref_err = 0;
    always @(posedge clk) begin
        #1;
        if (dut2.out_started) begin
            nref = nref + 1;
            if (pps_out2 !== pps_ref) begin
                nref_err = nref_err + 1;
                if (nref_err <= 10) $display("  REF MISMATCH t=%0.2f: LEAD=2 pps_out=%b, original=%b", $realtime, pps_out2, pps_ref);
            end
        end
    end

    // ---------------------------------------------------------------- WR sampling
    reg     wr_chk = 1'b0;
    integer nwr = 0, nwr_err = 0;
    real    t_o, t_e, mr, ml, mr_min = 1.0e9, ml_min = 1.0e9;
    always @(posedge pps_out) if (wr_chk) begin
        t_o = $realtime;
        @(posedge clk10); #0.01; t_e = $realtime - 0.01;   // after the generator updated t_nom
        mr = t_e - t_o; ml = t_o - (t_e - 100.0);
        nwr = nwr + 1;
        if (mr < mr_min) mr_min = mr;
        if (ml < ml_min) ml_min = ml;
        if (t_e != t_nom || mr < 20.0 || ml < 20.0) begin
            nwr_err = nwr_err + 1;
            $display("  WR SAMPLING ERROR: pps_out %0.2f ns before the next 10 MHz edge (%s nominal edge)",
                     mr, t_e == t_nom ? "=" : "!=");
        end
    end

    // ---------------------------------------------------------------- scenarios
    integer na, nfail = 0;
    real    t_r, t_g;
    task expect_aligns(input integer n, input [8*24-1:0] what); begin
        if (n_align - na != n) begin
            nfail = nfail + 1;
            $display("  FAIL %0s: %0d alignment(s), expected %0d", what, n_align - na, n);
        end
    end endtask

    initial begin
        wait (dut.mmcm_locked === 1'b1);
        wait (dut.sys_rst === 1'b0);
        #100; checking = 1'b1;

        $display("S1 power-up: PPS on the nominal edge, first output after one second");
        na = n_align; p = 0.05; jamp = 0.0; gen_on = 1'b1;
        run_sec(4.5);
        expect_aligns(1, "S1");

        $display("S2 hold for 2.5 s while the PPS goes on: pps_out must stay 0");
        na = n_align;
        at_edge(50); hold = 1'b1;
        run_sec(2.5);
        expect_aligns(0, "S2");

        $display("S3 new phase p = +15 ns, release: align to the next PPS");
        na = n_align; p = 15.05;
        at_edge(50); hold = 1'b0;
        run_sec(3.5);
        expect_aligns(1, "S3");

        $display("S4 release while pps_in is high: no alignment until the next rising edge");
        at_edge(50); hold = 1'b1;
        run_sec(1.2);
        na = n_align;
        at_edge(5); t_r = $realtime;
        if (pps_in !== 1'b1) begin nfail = nfail + 1; $display("  FAIL S4: pps_in is not high at the release"); end
        hold = 1'b0;
        run_sec(3.5);
        expect_aligns(1, "S4");
        if (t_align - t_r < SEC / 2) begin nfail = nfail + 1; $display("  FAIL S4: aligned %0.2f ns after the release", t_align - t_r); end

        $display("S5 glitches: ignored once aligned; while not aligned a glitch aligns (no glitch filter)");
        na = n_align;
        at_edge(50); glitch(2.0);
        at_edge(60); glitch(8.0);
        at_edge(30); glitch(8.0);
        run_sec(1.5);
        expect_aligns(0, "S5 aligned");
        at_edge(20); hold = 1'b1;
        at_edge(30); hold = 1'b0;
        at_edge(50); t_g = $realtime; glitch(8.0);
        run_sec(3.0);
        expect_aligns(1, "S5 not aligned");
        if (t_align - t_g > 10.0 || t_align < t_g) begin nfail = nfail + 1; $display("  FAIL S5: did not align to the glitch"); end

        $display("S6 PPS at +24 / -24 ns from the 10 MHz edge, +-4 ns jitter: WR samples the nominal edge");
        na = n_align;
        at_edge(50); hold = 1'b1; p = 24.05; jamp = 4.0;
        at_edge(60); hold = 1'b0; wr_chk = 1'b1;
        run_sec(5.5);
        at_edge(50); hold = 1'b1; p = -23.95;
        at_edge(60); hold = 1'b0;
        run_sec(5.5);
        wr_chk = 1'b0;
        expect_aligns(2, "S6");

        $display("S7 PPS missing for 3 s, then back with another phase: output keeps its phase");
        na = n_align;
        at_edge(50); gen_on = 1'b0;
        run_sec(3.0);
        p = -9.95; jamp = 0.0; gen_on = 1'b1;
        run_sec(3.0);
        expect_aligns(0, "S7");

        checking = 1'b0;
        $display("RESULT: model %0d checks, %0d mismatches; alignments %0d", nchk, nerr, n_align);
        $display("RESULT: reference (LEAD=2 vs original) %0d checks, %0d mismatches", nref, nref_err);
        $display("RESULT: WR sampling %0d pulses, %0d errors; margin to the sampling edge >= %0.1f ns, to the edge before >= %0.1f ns",
                 nwr, nwr_err, mr_min, ml_min);
        $display("RESULT: scenario failures %0d", nfail);
        if (nerr == 0 && nref_err == 0 && nwr_err == 0 && nfail == 0 && n_align == 6 &&
            nchk > 50000 && nref > 50000 && nwr >= 8)
            $display("PASS");
        else
            $display("FAIL");
        $finish;
    end
endmodule
