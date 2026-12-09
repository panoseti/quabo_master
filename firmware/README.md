# Quabo firmware releases

This directory holds the released flash images. Below is the main change of each version.

| Directory | Contents |
| --- | --- |
| `latest/` | The current version, QFP and BGA. `fpgabuild release` writes the images here (see [Version and release](../README.md#5-version-and-release)) |
| `quabo_<QFP version>/` | Older versions, one subdirectory per release with both boards: the QFP image (even version) and the BGA image (the next odd version). For example `quabo_0200/` holds 0200 and 0201. When a new version is released, the images in `latest/` move to their own subdirectory |

Versions up to v21.4(5) were released from the previous Vivado/SDK project, where they lived in `scripts/`. The file names keep the full image name `quabo_<version>_<FWID>`:

| File | Contents |
| --- | --- |
| `.bin` | 32 MB SPIx1 flash image (what panoseti_tftp writes to the flash) |
| `.bit` | Bitstream, for JTAG |
| `.prm` | Flash memory map written by `write_cfgmem` (text) |
| `.toml` | Release note written by `fpgabuild release`: tag, commit, timing, checksums (from v21.6 on) |

Not every image kept all three files:

- only 0200 and 0201 have a `.bit`;
- 0207 has no `.prm`;
- the BGA image 0205 of v20.4(5) was not kept, so `quabo_0204/` holds only 0204.

`quabo_fwid/quabo_fwid.bit` is the intermediate bitstream of the old `create_binfile.tcl`. It matches none of the `.bin` files, so its version is unknown.

Version numbers:

- An even minor number is the QFP board and the next odd number is the BGA board. For example, `v21.4(5)` means v21.4 for QFP and v21.5 for BGA (see [v11.7](#v117)).
- In image names the version is 4 digits, followed by the build time.

## Unreleased

Changes on the `dev` branch since v21.4(5):

- **1PPS cleaning.** Added logic in the FPGA (`pps_cleaner`) to clean the 1PPS, then fixed a bug in `pps_cleaner.v`.
- **SMA_J1 1PPS input/output.** SMA_J1 can be the 1PPS input or the 1PPS output, selected by GPIO bit 31 (software command `0x10`).
- **Build system.** The project moved from the Vivado 2018.3 / SDK GUI project to [fpgabuild](../README.md).
- **Timing fix.** `elapsed_time_gen.v` was changed to close the 1 ns reset paths between the four 250 MHz phases.

## v21.4(5)

1. Added a buffer for the 1PPS from the WR core, so the 1PPS reaches all the quabos at almost the same time.

## v21.2(3)

1. The WR core outputs the status signals of the external 10 MHz and 1PPS.
2. Added `EXT_10MHz_STATUS` and `EXT_1PPS_STATUS` to the HK packets.

## v21.0(1)

1. Enabled GM mode on the WR core (slave mode by default).
2. Connected the external 10 MHz and 1PPS from the SMA connectors on the Quabo.

## v20.8(9)

1. Added the `sw_pps` command, for setups without WR and GNSS.
2. The nanosec counter values are limited to 249999999.
3. The output that controls the optical stop is inverted, for the new optical stop design.

> [!WARNING]
> Do **not** use this or later firmware to control the old optical stop design.

## v20.6(7)

1. Added asynchronous logic for anytrigger mode: the anytrigger signal now lasts 10 µs (100 MHz), so the other 3 quabos do not miss it.
2. Registered the 256 pixel signals and used LUTs to speed up the logic and meet timing.

## v20.4(5)

1. **Any trigger.** When one quabo gets a PH event, the other three quabos are triggered by the ANYTRIG pin. Set bit 8 of `CHANMASK_8` to 0 to enable this function.
2. **Two- or three-pixel triggers for PH events.** Set bit 0 or bit 1 of `GOEMASK` in the config file to 0 to use them. Both bits are 1 (`2'b11`) by default.

## v20.2(3)

1. Added two new commands:
   1. read one PH frame, for calibration;
   2. write calibration data back to the FPGA memory.
2. Fixed a firmware bug, so IM and PH modes can be used at the same time.

## v20.0(1)

1. **Fast PH readout.** The PH readout moved from MicroBlaze software into the FPGA, so it is much faster.
2. **TAI time in packets.** A 10-bit TAI time from WR is added to the IM and PH packets. Quabo 0 sends the TAI time out, and quabos 1, 2 and 3 receive it.
3. Added two new commands:
   1. **Set the IP addresses of the IM and PH packets.** Quabo replies with their MAC addresses. The default IP address of IM and PH packets is 192.168.1.100.
   2. **Set the IP address of the HK packets.** The default is 192.168.1.100.
4. **Any host can send commands.** Any host computer on the local network can send commands to a quabo, and the quabo replies to that host (if the command has a reply).
5. **Signed PH data.** PH packets contain 16-bit signed values, which can be negative.
6. **Packet version.** A packet version field is added, used to tell old and new PH packets apart. Normally you do not need to look at it.
   - Version 0: old PH packet, 12-bit unsigned values.
   - Version 1: new PH packet, 16-bit signed values.

## v11.8(9)

1. **Fixed the periodic high flux measurements.** `frame_go` and a state machine in `im_mode_state_machine.v` were reset by the PPS, but the state machine should not be. A `pps_rst` port is added to fix this.
2. **LED flasher selection bit added.** The default LED is the new one. To change the LED, use `control_quabo_v10.py`.
3. **Two builds.** v11.8 is for the QFP quabo and v11.9 for the BGA quabo. The code of the two versions is 99.999% the same; the difference is described in [v11.7](#v117).

## v11.7

Made the changes needed to support the BGA PCB design. Two parameters must be set to compile the design for either the QFP (old) or the BGA (new) version:

- **Gateware.** The `maroc_dc` IP in the block design has an attribute `PCBrev`: 0 for QFP, 1 for BGA. It maps to the Verilog parameter `REMAP_FOR_BGA` in `maroc_dc.v` and sets the mapping of the 256 trigger signals.
- **Software.** `main.c` has `#define REMAP_FOR_BGA`, which must be commented out for the QFP version.

> [!IMPORTANT]
> These two settings must agree. Every change needs two compiles and two bitfiles, one per PCB revision. Name them with an even number for QFP and the next odd number for BGA, e.g. 12.0 and 12.1.
>
> With fpgabuild, both settings come from `PCB_REV`, which the platform (`k7-quabo-qfp` or `k7-quabo-bga`) sets.

## v11.6B

1. In v11.6A the flash interface was changed from SPIx1 to SPIx4, but the board could not boot. In v11.6B it is changed back to SPIx1.
2. Since v11.5, this code fixes the negative value bug:

   ```c
   for (i = 0; i < 256; i++)
       if (ph_baseline_array[i] & 0x1000)
           ph_baseline_array[i] = ph_baseline_array[i] | 0xf000;
   ```

## v11.6A

1. **IM packet bug fixed:** the nanosec in IM packets was not synchronized to the PPS.
2. **Clock setting bug fixed:** the `maroc_dc` core assumed a 62.5 MHz AXI clock, but the clock is 100 MHz. The parameter `ADC_CLK_DIV` is changed from 2 to 4.

## v11.5

1. The default level of the `shutter_command` pin is 3.3 V instead of 0 V.

## v11.4

1. Added pull-down resistors to the 256 input pins.

## v11.3

1. **Timing offset fixed.** When the integration time was below 50 µs, there was a timing offset. Reading one pixel from the AXI4 FIFO took 8 clocks, so reading all 256 pixels took at least 2048 clocks. The AXI4 FIFO is replaced with a standard FIFO, which is much faster.
2. **Occasional UDP checksum error fixed.** The cause was a bug in the state machine.

## v11.2

1. **Shutter control implemented.** The focus stage and the shutter control share 4 ports, depending on the quabo position: on quabo 0 the 4 ports drive the focus stage, on quabo 1 they drive the shutter control.

## v11.1

1. Added mode 6: 8-bit IM mode.
2. Added mode 7: 8-bit IM mode simultaneous with 16-bit pulse height mode.
3. The time tick is changed to 1 µs.
4. `acq_int` is changed to 16 bits, so the maximum integration time is 65536 µs = 65.536 ms.

## v11.0

Same as v10.5F. It was released as v11.0 because of the many new features.

## v10.5F

1. **Reset bug fixed.** The `elapsed_time` counter is 29 bits and increments every 4 ns, so it is shifted left by 2 bits to give 1 ns resolution in the packets. The original code was:

   ```verilog
   elapsed_time_reg <= {(elapsed_time<<2)};
   ```

   `elapsed_time<<2` was expected to be 31 bits wide, but it stayed 29 bits, so the upper 2 bits were cut off. The fix:

   ```verilog
   wire [31:0] elapsed_time_wire;
   assign elapsed_time_wire = {3'b0, elapsed_time};
   elapsed_time_reg <= {(elapsed_time_wire<<2)};
   ```

## v10.5E

1. Changed the reset design of `bin_counter`: the reset now starts before `im_mode_state_machine` sends data.

## v10.5D

1. Fixed the IP checksum bug.

## v10.5C

1. Constraints added to `placement.xdc`:

   ```tcl
   create_pblock pblock_ctr_reset
   add_cells_to_pblock [get_pblocks pblock_ctr_reset] [get_cells -quiet [list base_mb_i/elapsed_time_gen_0/inst/counter_reset_1_reg base_mb_i/elapsed_time_gen_0/inst/counter_reset_2_reg base_mb_i/elapsed_time_gen_0/inst/counter_reset_3_reg]]
   resize_pblock [get_pblocks pblock_ctr_reset] -add {SLICE_X30Y39:SLICE_X31Y40}
   ```

2. Constraints changed in `timing.xdc`:
   1. Removed:

      ```tcl
      #set_false_path -from [get_clocks -of_objects [get_pins base_mb_i/clk_wiz_0/inst/mmcm_adv_inst/CLKOUT5]] -to [get_clocks -of_objects [get_pins base_mb_i/clk_wiz_1/inst/mmcm_adv_inst/CLKOUT0]]
      ```

   2. Removed:

      ```tcl
      #set_false_path -from [get_clocks -of_objects [get_pins base_mb_i/clk_wiz_1/inst/mmcm_adv_inst/CLKOUT0]] -to [get_clocks -of_objects [get_pins base_mb_i/clk_wiz_1/inst/mmcm_adv_inst/CLKOUT1]]
      ```

   3. Added:

      ```tcl
      set_false_path -from [get_clocks -of_objects [get_pins base_mb_i/clk_wiz_1/inst/mmcm_adv_inst/CLKOUT0]] -to [get_pins {base_mb_i/maroc_dc_0/inst/USR_LOGIC/IM_MUX[*].MUX_L/dout_reg[*]/D}]
      ```

3. Changed some code in `bin_counter` to remove the dead time.
4. The reset of the IM state machine is changed to `.frame_reset((!mode_enable[1])),`.

## v10.5B

1. Removed all debugging signals and added placement constraints in `placement.xdc`.

## v10.5A

1. IM packets (`ACQ_MODE = 2`) now come from the hardware instead of the software, so high-speed packets are possible.
2. `ACQ_MODE` can be set to 0, so that no packets except HK packets are sent.

## v10.5

1. **High-speed IM mode finished (`ACQ_MODE = 3`).** PH packets and IM packets can be received at the same time:
   - PH packets have `ACQ_MODE = 1`;
   - IM packets have `ACQ_MODE = 3`.
2. **Tests.** Only the function tests are done (UDP packet checksum, timing difference). It is not yet verified that the scientific data are correct; more tests are needed.

## v10.4

1. **Focus stage fix.** Replaced `set_focus` with Rick's new code, which fixes the stage stopping when it reaches the upper optical switch.
2. **Crash fixed.** The system crashed when a FIFO in the `eth_core_ctrl` core was full.
3. **Lost connection to the last quabo on the mobo fixed.** The second Ethernet port of the last quabo is open, so it cannot finish auto-negotiation. That port is now fixed at 1000 Mbps instead of auto-negotiation.
4. **MAC address fix.** Some MAC addresses were illegal because of their first byte. The first byte of the MAC address is now set to 0x00.
5. **Stage with more than 2 quabos on the mobo fixed.** The `focus_limits_on` output is connected to a bus, so it is now three-state on quabos 1, 2 and 3.
