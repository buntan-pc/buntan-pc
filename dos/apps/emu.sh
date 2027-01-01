#!/bin/sh -eu
#
# 指定したアプリを BuntanPC エミュレータで実行するスクリプト
#
# アプリをビルドし、そのアプリを入れたディスクイメージを作り、エミュレータで起動する。
# ディスクイメージはスクリプト終了時に削除される。
# --gui を付けると GUI 版のエミュレータを使う（SDL2 が必要）。

gui=
if [ "${1:-}" = --gui ]
then
  gui=--gui
  shift
fi

if [ $# -ne 1 ]
then
  echo "Usage: $0 [--gui] <app name>"
  echo "Example: $0 piano"
  exit 1
fi

exe=$(basename "$1" .exe).exe
emu=../../emu

cd "$(dirname "$0")"
make -s "$exe"

tmp=$(mktemp -d)
trap 'rm -r "$tmp"' EXIT

echo "$exe" > "$tmp/AUTOEXEC.SCR" # DOS の起動後に自動で実行させる
"$emu/mksdimg.py" "$tmp/sd.img" "$exe" "$tmp/AUTOEXEC.SCR"
"$emu/emu.sh" $gui "$tmp/sd.img"
