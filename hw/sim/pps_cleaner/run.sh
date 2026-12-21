#!/usr/bin/env bash
# Simulate pps_cleaner with Vivado xsim: hw/sim/pps_cleaner/run.sh
# Environment:
#   XILINX_VIVADO  Vivado installation (default /data/Tools/Xilinx/Vivado/2018.3)
#   RTL            pps_cleaner.v to test (default hw/rtl/pps_cleaner.v)
#   WORK           work directory (default build/sim/pps_cleaner)
# Exit status 0 when the testbench prints PASS.
set -eo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
VIVADO_DIR=${XILINX_VIVADO:-/data/Tools/Xilinx/Vivado/2018.3}
RTL=${RTL:-$ROOT/hw/rtl/pps_cleaner.v}
WORK=${WORK:-$ROOT/build/sim/pps_cleaner}

mkdir -p "$WORK"
cd "$WORK"
source "$VIVADO_DIR/settings64.sh" > /dev/null
xvlog "$RTL" "$HERE/pps_cleaner_ref.v" "$HERE/tb_pps_cleaner.v" \
      "$VIVADO_DIR/data/verilog/src/glbl.v" > xvlog.log 2>&1 || { grep -E 'ERROR' xvlog.log; exit 1; }
xelab -L unisims_ver tb_pps_cleaner glbl -s tb_pps_cleaner > xelab.log 2>&1 || { grep -E 'ERROR' xelab.log; exit 1; }
xsim tb_pps_cleaner -R > xsim.log 2>&1 || true
grep -E '^(S[0-9]|    aligned|  (FAIL|MODEL|REF|WR)|RESULT|PASS|FAIL)' xsim.log
grep -q '^PASS' xsim.log
