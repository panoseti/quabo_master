# Quabo firmware

FPGA firmware of the PANOSETI Quabo (quadrant board). It contains:

- a MicroBlaze block design (`base_mb`) with the MAROC readout, the White Rabbit core and two Ethernet ports;
- the MicroBlaze software `quabo_service`;
- the flash image.

The project is built with [fpgabuild](#1-install-fpgabuild) from the command line. No Vivado or SDK GUI project is needed. The previous Vivado 2018.3 / SDK project layout (`bd/`, `hdl/`, `ip_repo/`, `SDK/`, ...) is still in the git history.

## Project layout

| Path | Contents |
| --- | --- |
| `fpgabuild.toml` | Main configuration: libraries, the design, variables, subprojects, software |
| `platforms/k7-quabo-qfp/` | QFP board: part, toolchain, constraints, block design `bd/base_mb.tcl`, platform IP |
| `platforms/k7-quabo-bga/` | BGA board: extends the QFP platform; only the pixel map differs |
| `hw/rtl/` | Top-level RTL (module references of the block design) |
| `hw/ip/` | The 8 custom IPs, each built from source as a subproject |
| `hw/tcl/` | Tcl steps of the image (firmware ID) |
| `hw/sim/` | Module testbenches, run with `hw/sim/<module>/run.sh` (Vivado xsim; output in `build/sim/`) |
| `sw/quabo_service/` | MicroBlaze software: `app/`, the generated BSP `bsp/`, `patches/`, `sw.toml` |
| `flow.toml` | Timing checks |
| `image.toml` | Flash image: firmware ID, bitstream with the software, `.bin` |
| `extensions/version.py` | Firmware version from the git tag |
| `fpgabuild.lock` | IP versions used by the builds (generated; commit it) |
| `firmware/` | Released flash images: the current version in `latest/`, older ones in `quabo_<QFP version>/` (QFP and BGA together), and the [version history](firmware/README.md) |

## 1. Install fpgabuild

Requirements:

- Linux
- Vivado 2018.3, and SDK 2018.3 for the MicroBlaze compiler `mb-gcc`
- Python ≥ 3.11 and [uv](https://docs.astral.sh/uv/)

This project needs fpgabuild ≥ 0.7. Install it from a checkout of fpgabuild:

```bash
uv tool install --python 3.11 /path/to/fpgabuild                # first install
uv tool install --reinstall --python 3.11 /path/to/fpgabuild    # update after pulling
fpgabuild -v                                                    # fpgabuild 0.7.1 or later
```

`uv tool` puts `fpgabuild` in `~/.local/bin` with its own Python environment. Make sure `~/.local/bin` is on your `PATH`. Ninja and CMake come with fpgabuild.

## 2. Machine settings: where Vivado is installed

Where the tools live on your machine is set in `fpgabuild.local.toml` in the project directory. This file is not committed: it is in `.gitignore`. You can also put the settings in `~/.config/fpgabuild/local.toml`, which applies to all projects of your user.

```toml
# fpgabuild.local.toml
[toolchains.xilinx]
search = ["/tools/Xilinx"]        # installation roots: <root>/Vivado/2018.3, <root>/SDK/2018.3
# vivado = { "2018.3" = "/tools/Xilinx/Vivado/2018.3/bin/vivado" }   # or one version directly

# [compilers]                     # only if mb-gcc is not found next to Vivado
# xilinx-microblaze = "/tools/Xilinx/SDK/2018.3/gnu/microblaze/lin/bin/mb-gcc"

# [build]                         # how much of this machine a build may use
# tool_jobs = 2                   # concurrent Vivado runs (memory!), default 1
# ip_jobs   = 4                   # parallel IP runs of the block design, default 4
```

You do not need this file in two cases:

- Vivado is already on `PATH` or `XILINX_VIVADO` is set;
- Vivado is installed under `/tools/Xilinx` or `/opt/Xilinx`.

On the panoseti server, `~/.config/fpgabuild/local.toml` sets `search = ["/data/Tools/Xilinx"]`.

## 3. Project configuration

Usually you only edit the files in this table:

| What to change | Where |
| --- | --- |
| Board variant (QFP / BGA) | `--platform` of `fpgabuild configure` (default `k7-quabo-qfp`, set by `default_platform` in `fpgabuild.toml`) |
| Variables, e.g. `PCB_REV` (pixel map: 0 = QFP, 1 = BGA) | `[vars]` in `fpgabuild.toml` |
| Parameters of block design cells (`maroc_dc_0` `PCB_REV`, WR core LM32 firmware) | `[design.quabo_firmware.top.<cell>.parameters]` in `fpgabuild.toml` |
| Part, Vivado version, implementation strategy, constraint files, flash | `platforms/k7-quabo-qfp/platform.toml` |
| Pins / timing / placement constraints | `platforms/k7-quabo-qfp/constraints/*.xdc` |
| Timing margins, what fails a build | `flow.toml` |
| Image steps and name, output formats | `image.toml` |
| Software sources, flags, BSP patches | `sw/quabo_service/sw.toml` |

Some changes do not need any configuration edit:

- **New RTL file:** put it in `hw/rtl/`. All `hw/rtl/*.v` files are included.
- **Change the block design:** do not edit `bd/base_mb.tcl` by hand. Open it in Vivado, change it, then export it back:

  ```bash
  fpgabuild tools bd edit   base_mb -B build/k7-quabo-qfp_xilinx-2018.3   # opens the Vivado GUI
  fpgabuild tools bd export base_mb -B build/k7-quabo-qfp_xilinx-2018.3   # writes bd/base_mb.tcl
  fpgabuild tools bd status         -B build/k7-quabo-qfp_xilinx-2018.3   # shows unexported edits
  ```

- **Change a custom IP:** edit its sources under `hw/ip/<name>/`. Each IP has its own `fpgabuild.toml`. The next build rebuilds it.

## 4. Build

```bash
cd quabo_master

# Generate the build directory (QFP board, Vivado 2018.3)
fpgabuild configure                                   # -> build/k7-quabo-qfp_xilinx-2018.3

# Build everything: custom IPs, block design, synthesis, implementation, bitstream,
# software, image
fpgabuild build  -B build/k7-quabo-qfp_xilinx-2018.3

# Timing / message summary of the last build
fpgabuild report -B build/k7-quabo-qfp_xilinx-2018.3
```

For the BGA board, configure a second build directory:

```bash
fpgabuild configure --platform k7-quabo-bga           # -> build/k7-quabo-bga_xilinx-2018.3
fpgabuild build -B build/k7-quabo-bga_xilinx-2018.3
```

The image is in `build/<platform>_xilinx-2018.3/img/quabo/out/`:

| File | Use |
| --- | --- |
| `quabo_<FW_VERSION>_<FWID_TIME>.bit` | Bitstream with `quabo_service` in the MicroBlaze BRAM (JTAG) |
| `quabo_<FW_VERSION>_<FWID_TIME>.bin` | 32 MB SPIx1 flash image |
| `quabo_<FW_VERSION>_<FWID_TIME>.prm` | Flash memory map |

Notes:

- **Build time.** The first build also builds the 8 custom IPs. After that, a build that only changes top-level RTL takes about 35 minutes on the panoseti server; synthesis takes about 20 of them.
- **Only what changed is rebuilt.** `fpgabuild build` reruns only the steps whose inputs changed. After you edit a `.toml` file or an extension, it reconfigures by itself first.
- **Software only.** `fpgabuild sw build -B build/k7-quabo-qfp_xilinx-2018.3` compiles just the software, which is quicker.
- **Timing failure.** A build with failing timing stops before the image. `--allow-timing-failure` still makes the image, for debugging only. Its name then ends in `_TIMING_FAILED`, and it cannot be released.
- **Other commands.** `fpgabuild COMMAND -h` shows the options of each command. The `tools gui` command opens the design in the Vivado GUI (view only).

## 5. Version and release

`FW_VERSION` comes from the git tag (`extensions/version.py`):

- Tags are `vA.B`, where B must be even.
- The QFP image gets version `A.B` and the BGA image `A.(B+1)`, written as 4 digits. For example, tag `v21.6` gives `0216` for QFP and `0217` for BGA, the same numbering as the released images in `firmware/` (v21.4 is `0214`/`0215`). B must be 0 to 8.
- A commit without its own tag gives `0000` (test build), even if an older commit has a tag. Test with the `0000` image, then tag the commit and build again for the release image.

Released images live in `firmware/`:

- `firmware/latest/`: the current version, QFP and BGA. `fpgabuild release` writes here (`[release]` in `image.toml`).
- `firmware/quabo_<QFP version>/`: older versions, one subdirectory per release with the QFP and the BGA image, e.g. `quabo_0214/` holds 0214 and 0215.
- `firmware/README.md`: the changes of each version.

To release, for example v21.6 when `latest/` holds v21.4 (0214/0215):

```bash
# 1. Move the current release (QFP and BGA) to its own subdirectory and write the notes
#    of the new version in firmware/README.md, then commit (this goes into the tagged commit)
mkdir firmware/quabo_0214
git mv firmware/latest/* firmware/quabo_0214/
git commit -am "docs: archive v21.4 images, add v21.6 notes"

# 2. Tag, build and release both boards
git tag v21.6
fpgabuild configure                                   # pick up the new version
fpgabuild configure --platform k7-quabo-bga
fpgabuild build   -B build/k7-quabo-qfp_xilinx-2018.3 # 0216
fpgabuild build   -B build/k7-quabo-bga_xilinx-2018.3 # 0217
fpgabuild release -B build/k7-quabo-qfp_xilinx-2018.3
fpgabuild release -B build/k7-quabo-bga_xilinx-2018.3

# 3. Commit the new images
git add firmware/latest
git commit -m "chore: release v21.6 images"
```

`fpgabuild release` copies the `.bin`, `.bit` and `.prm` to `firmware/latest/`, with a `.toml` note (tag, commit, timing, checksums), only if all of the following hold:

- the commit has a tag;
- the working tree is clean (changes in `firmware/latest/` and `build/` do not count, but changes elsewhere in `firmware/` do, so commit step 1 first);
- timing passed;
- `fpgabuild.lock` matches the IP versions of the build.
