#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Kota UCHIDA
"""端末でのキー入力を、sericon エミュレータの引数の形式に変換する。

使い方: ./obj_dir/sericon/sericon $(./kbd2sericon.py)
        ./kbd2sericon.py -i | ./obj_dir/buntanpc/buntanpc PMEM_HEX DMEM_HEX SD_IMAGE -

-i を付けると、キーが押されるたびに 1 行ずつ出力する。

Ctrl+D で入力を終える。Ctrl+C で中断する。
"""
import os
import re
import select
import sys
import termios
import tty

CTRL, SHIFT, ALT = 0x01, 0x02, 0x04

# US 配列。文字列の先頭が、組にしたキーコードに対応する。
PLAIN = [(0x04, "abcdefghijklmnopqrstuvwxyz1234567890"), (0x2c, " -=[]\\"), (0x33, ";'`,./")]
SHIFTED = [(0x04, "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()"), (0x2d, "_+{}|"), (0x33, ':"~<>?')]

KEYS = {"\r": (0, 0x28), "\x1b": (0, 0x29), "\x7f": (0, 0x2a), "\b": (0, 0x2a), "\t": (0, 0x2b)}
for mod, table in ((0, PLAIN), (SHIFT, SHIFTED)):
    for first, chars in table:
        KEYS.update((c, (mod, first + i)) for i, c in enumerate(chars))
for i in range(26):
    KEYS.setdefault(chr(i + 1), (CTRL, 0x04 + i))

# エスケープシーケンスで届くキー: ESC [ A や ESC [ 3 ~ など
CURSOR_KEYS = {
    "A": 0x52, "B": 0x51, "C": 0x4f, "D": 0x50, "H": 0x4a, "F": 0x4d,
    "1~": 0x4a, "2~": 0x49, "3~": 0x4c, "4~": 0x4d, "5~": 0x4b, "6~": 0x4e,
}


def parse_sequence(seq):
    """ESC で始まるシーケンスを (修飾キー, キーコード) に変換する。未対応なら None"""
    m = re.fullmatch(r"\x1b[\[O](\d*)(?:;(\d+))?([A-Z~])", seq)
    if not m:
        return None
    number, modifier, final = m.groups()
    code = CURSOR_KEYS.get(number + final if final == "~" else final)
    if code is None:
        return None
    bits = int(modifier or 1) - 1  # bit 0 = Shift, 1 = Alt, 2 = Ctrl
    mod = (SHIFT if bits & 1 else 0) | (ALT if bits & 2 else 0) | (CTRL if bits & 4 else 0)
    return mod, code


def read_input(fd):
    """1 文字、または ESC で始まるひと続きのシーケンスを読む"""
    s = os.read(fd, 1).decode("latin-1")
    if s == "\x1b":
        # 単独の ESC キーなら後続のバイトは来ない
        while select.select([fd], [], [], 0.05)[0]:
            s += os.read(fd, 1).decode("latin-1")
            if re.fullmatch(r"\x1b([^\[O]|[\[O][\d;]*[^\d;])", s):
                break
    return s


def main():
    interactive = sys.argv[1:] == ["-i"]
    if len(sys.argv) > 1 and not interactive:
        print(__doc__.strip())
        return 0

    args = []
    fd = os.open("/dev/tty", os.O_RDWR)
    saved = termios.tcgetattr(fd)
    try:
        tty.setraw(fd)  # Ctrl+S なども文字として読む
        if interactive:
            # 同じ端末に画面を表示するエミュレータのために、出力の改行の変換は残す
            mode = termios.tcgetattr(fd)
            mode[1] = saved[1]
            termios.tcsetattr(fd, termios.TCSADRAIN, mode)
        else:
            os.write(fd, "キーを入力してください（Ctrl+D で終了）: ".encode())
        while (s := read_input(fd)) not in ("", "\x04"):
            if s == "\x03":
                return 130
            key = KEYS.get(s) or parse_sequence(s)
            if key is None:
                if not interactive:
                    os.write(fd, "[未対応]".encode())
                continue
            mod, code = key
            arg = f"{mod:02x}+{code:02x}" if mod else f"{code:02x}"
            if interactive:
                os.write(sys.stdout.fileno(), f"{arg}\n".encode())
                continue
            args.append(arg)
            os.write(fd, (s if s.isprintable() else f"[{arg}]").encode())
    except BrokenPipeError:  # 出力先のエミュレータが終了した
        return 1
    finally:
        termios.tcsetattr(fd, termios.TCSADRAIN, saved)
        if not interactive:
            os.write(fd, b"\n")
    if not interactive:
        print(*args)
    return 0


if __name__ == "__main__":
    sys.exit(main())
