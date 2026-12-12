#!/usr/bin/env bash
# 从 lang/*.json 收集全部字符,生成本地化位图字体(lv_font_conv,MIT 工具)
# 标签变化后重跑本脚本;生成的 .c 随仓库提交,测试机无需 node
#
# 运行时文本(用户姓名等)超出语言表字集 → 16/26/30 三档额外并入 GB2312 全集
# (symbols_cjk.txt,6763 字,2026-09-27:web 改中文名设备端显示空白的根因);
# 40px 标题档只渲染预置文案,保持小字集(全集 40px 会多 ~8MB rodata)。
set -euo pipefail
cd "$(dirname "$0")/.."
FONT_SRC="${DG_FONT_TTF:-/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf}"

python3 - <<'PY' > /tmp/dg_font_symbols.txt
import json, sys
chars = set()
for f in ("lang/zh-CN.json", "lang/en-US.json"):
    d = json.load(open(f))
    for k, v in d.items():
        chars.update(k)
        chars.update(v)
sys.stdout.write("".join(sorted(c for c in chars if ord(c) > 0x7f)))
PY
# 双字体:Latin 取 DejaVu(CJK 后备字体通常无 ASCII 字形),汉字取 Droid CJK。
# 多档字号:XS 16(密排预留)/SUB 26(次要提示)/CN 30(正文·列表·按钮·运行时姓名)/
# TITLE 40(页面标题)——720×1280 屏的舒适观感下限(2026-09-27 字体调优)。
# 16/26/30 并入 CJK 全集(sed 拼接去重);40 档仅语言表字集。
python3 - <<'PY' > /tmp/dg_font_symbols_cjk.txt
import json, sys
chars = set(open("font/symbols_cjk.txt", encoding="utf-8").read())
for f in ("lang/zh-CN.json", "lang/en-US.json"):
    d = json.load(open(f))
    for k, v in d.items():
        chars.update(k)
        chars.update(v)
chars.discard("\n")
# --symbols 只从最后一个字体(Droid CJK)取字形;Latin-1/Extended-A 与常用标点
# 必须走 DejaVu 的 -r 区间(见下方 --font 行),否则会缺 ś/–/—(2026-12-12 实测)。
chars = {c for c in chars if ord(c) >= 0x2E80}
sys.stdout.write("".join(sorted(c for c in chars if ord(c) > 0x7f)))
PY

# lv_font_conv 入口:默认 npx(首次联网);离线/反复生成时用 DG_LV_FONT_CONV
# 指向本地 .bin/lv_font_conv 可避免 npx 在多次调用间卡住等待(2026-12-12 实测)。
LVF=(npx --yes lv_font_conv)
if [ -n "${DG_LV_FONT_CONV:-}" ]; then
  LVF=("$DG_LV_FONT_CONV")
fi

for size in 16 26 30 40; do
  sym="/tmp/dg_font_symbols.txt"
  [ "$size" != "40" ] && sym="/tmp/dg_font_symbols_cjk.txt"
  # 16/26/30 要显示运行时姓名,DejaVu 带 Latin-1/Extended-A 与常用标点;
  # 40 档只渲染预置标题文案,只取 ASCII——并入扩展区会把行高从 44 抬到 50,
  # 已验收页面的标题整体下移(2026-12-12 实测),标题档不需要这些字形。
  if [ "$size" = "40" ]; then
    latin_ranges=(-r 0x20-0x7f)
  else
    latin_ranges=(-r 0x20-0x7f -r 0x00A0-0x017F -r 0x2000-0x206F)
  fi
  "${LVF[@]}" --no-compress --bpp 4 --size "$size" \
    --font "${DG_FONT_LATIN:-/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf}" \
    "${latin_ranges[@]}" \
    --font "$FONT_SRC" \
    --symbols " $(cat "$sym")" \
    --format lvgl --lv-include lvgl.h \
    --no-prefilter -o "font/dg_font_cn_${size}.c"
  echo "生成 ui/font/dg_font_cn_${size}.c"
done

# 待机时钟专属档(2026-10-04):DejaVu Bold 仅数字+冒号(0x30-0x3A),
# 150px 大数字挂钟观感;独立 TTF 不并 CJK(无字母/汉字字形)
"${LVF[@]}" --no-compress --bpp 4 --size 150 \
  --font "${DG_FONT_CLOCK_TTF:-/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf}" \
  -r 0x30-0x3A \
  --format lvgl --lv-include lvgl.h \
  --no-prefilter -o "font/dg_font_clock.c"
echo "生成 ui/font/dg_font_clock.c"

# ---- 图标字体(Lucide,ISC;2026-12-12) ----
# 源字体 font/lucide.ttf = Lucide 1.90.0 子集,post 表已修为 format 3
# (原始 TTF 的 post/GSUB 会让 lv_font_conv 报 Coverage format 错误)。
# 码位来自 lucide-static/font/codepoints.json;改图标集后同步 icon_font.h 宏。
ICON_RANGE="0xE048,0xE064,0xE06C,0xE06E,0xE06F,0xE087,0xE0AA,0xE0AD,0xE0AE,0xE0B2,0xE0E8,0xE0F9,0xE102,0xE106,0xE10B,0xE11D,0xE125,0xE13D,0xE140,0xE145,0xE148,0xE14D,0xE158,0xE164,0xE178,0xE18E,0xE193,0xE19E,0xE19F,0xE1A0,0xE1A4,0xE1AE,0xE1B2,0xE1E0,0xE1FF,0xE29A,0xE2CB,0xE371,0xE3BF,0xE3D6,0xE4A3,0xE5FC"
for size in 32 56; do
  "${LVF[@]}" --no-compress --bpp 4 --size "$size" \
    --font "${DG_LUCIDE_TTF:-font/lucide.ttf}" -r "$ICON_RANGE" \
    --format lvgl --lv-include lvgl.h \
    --no-prefilter -o "font/dg_font_icons_${size}.c"
  echo "生成 ui/font/dg_font_icons_${size}.c"
done
