#!/bin/bash
# Regenerates src/gb_*.c from the fonts in the gb_remote_dual_pro repo. Needs node.
set -e
AS=~/repo/gb_remote_dual_pro/eez_dual_pro/assets; cd "$(dirname "$0")/../src"
gen(){ n=$1 z=$2 f=$3 r=$4 fb=$5; npx -y lv_font_conv@1.5.3 --bpp ${BPP:-4} --size $z --no-compress --font "$AS/$f" -r "$r" --format lvgl --lv-include lvgl/lvgl.h -o $n.c ${fb:+--lv-fallback $fb} || exit 1; }
T=0x20-0x7E,0xA0-0xFF,0x2019
gen gb_r20 20 Satoshi-Regular.otf $T lv_font_montserrat_20
gen gb_r24 24 Satoshi-Regular.otf $T lv_font_montserrat_24
gen gb_b20 20 Satoshi-Variable.ttf $T lv_font_montserrat_20
gen gb_b24 24 Satoshi-Variable.ttf $T lv_font_montserrat_24
gen gb_b28 28 Satoshi-Variable.ttf $T lv_font_montserrat_28
gen gb_b32 32 Satoshi-Variable.ttf $T lv_font_montserrat_32
gen gb_mark 56 Satoshi-Variable.ttf 0x20,0x61-0x7A
gen gb_num48 48 BebasNeue-Regular.ttf 0x20-0x5A,0x61-0x7A,0xB0
gen gb_num120 120 BebasNeue-Regular.ttf 0x2D,0x30-0x3A,0xB0
BPP=2 gen gb_num300 300 BebasNeue-Regular.ttf 0x30-0x39      # the score in the Pong court
AS=../lvgl/scripts/built_in_font gen gb_pad 34 FontAwesome5-Solid+Brands+Regular.woff 0xF11B
sed -i.bak -E "s,--font /[^ ]*/,--font ,g" gb_*.c && rm gb_*.c.bak   # no home paths in the repo
