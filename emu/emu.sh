#!/bin/sh

# 使い方: emu.sh [--gui] [--rtl] [SD_IMAGE]
#
# 必要なものをビルドしてエミュレータを起動する。
# ../dos/dos.pmem.hex, ../dos/dos.dmem.hex を用いる（make で自動再ビルド）。
# 端末からのキー入力で操作。Ctrl+D で終了。
# --gui を付けると GUI 版を使う（SDL2 が必要）。ウィンドウを閉じると終了。
#
# 高速版を使う。--rtl を付けると、全ての回路を RTL で動かす。
# SD_IMAGE を省略するとカレントディレクトリの sd.img を使う。
# sd.img が無ければ標準的なアプリを入れたイメージを自動生成する。

set -e

emu=$(dirname "$0")
dos=$emu/../dos
fast=--fast
gui=
while :; do
  case $1 in
    --gui) gui=gui ;;
    --rtl) fast= ;;
    *) break ;;
  esac
  shift
done
sd=${1:-sd.img}

# エミュレータ本体と DOS（ucc、uas を含む）をビルド
make -s -C "$emu" ${gui:-all}

# バンドルアプリをビルドして sd.img を生成
if [ $# -eq 0 ] && [ ! -e "$sd" ]; then
  make -s -C "$dos/apps" args.exe ed.exe edit.exe othello.exe
  "$emu/mksdimg.py" "$sd" "$dos/apps/args.exe" "$dos/apps/ed.exe" "$dos/apps/edit.exe" "$dos/apps/othello.exe"
  echo "created: $sd"
fi

if [ -n "$gui" ]; then
  exec "$emu/obj_dir/gui/buntanpc-gui" $fast "$dos/dos.pmem.hex" "$dos/dos.dmem.hex" "$sd"
fi

# インタラクティブモードでエミュレータを起動
"$emu/kbd2sericon.py" -i |
  "$emu/obj_dir/buntanpc/buntanpc" $fast "$dos/dos.pmem.hex" "$dos/dos.dmem.hex" "$sd" -
