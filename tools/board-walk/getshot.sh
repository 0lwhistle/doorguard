#!/bin/bash
# getshot.sh <名字> [前置等待秒] —— 板上触发一次性导图,取回转 PNG 到 Windows 侧
NAME=$1
WAIT=${2:-0}
IP="${DOORGUARD_IP:-192.168.2.50}"
sleep "$WAIT"
ssh root@$IP "rm -f /tmp/dg_walk/dg_screen.raw; touch /tmp/dg_shot; i=0; while [ ! -f /tmp/dg_walk/dg_screen.raw ] && [ \$i -lt 40 ]; do sleep 0.1; i=\$((i+1)); done; mv /tmp/dg_walk/dg_screen.raw /tmp/dg_walk/$NAME.raw" || { echo "BOARD_FAIL"; exit 1; }
scp -q root@$IP:/tmp/dg_walk/$NAME.raw /root/dg_walk/$NAME.raw || { echo "SCP_FAIL"; exit 1; }
python3 /root/dg_walk/raw2png.py /root/dg_walk/$NAME.raw /root/dg_walk/$NAME.bmp
REPO_ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${DG_WALK_OUT:-$REPO_ROOT/tmp_walk}"
mkdir -p "$OUT"
convert /root/dg_walk/$NAME.bmp "$OUT/$NAME.png" 2>/dev/null || cp /root/dg_walk/$NAME.bmp "$OUT/$NAME.bmp"
echo "DONE $NAME"
