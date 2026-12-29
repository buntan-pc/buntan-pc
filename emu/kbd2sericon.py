#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Kota UCHIDA
"""端末でのキー入力を、sericon エミュレータの引数の形式に変換する。

使い方: ./obj_dir/sericon/sericon $(./kbd2sericon.py)
        ./kbd2sericon.py -i | ./obj_dir/buntanpc/buntanpc PMEM_HEX DMEM_HEX SD_IMAGE -

-i を付けると、キーが押されるたびに 1 行ずつ出力する。
端末が kitty keyboard protocol に対応していれば、キーを押したときと離したときに、
押しているキーの組を =REPORT の形で出力する。対応していなければ KEY の形で出力する。

Ctrl+D で入力を終える。Ctrl+C で中断する。
"""
import os
import re
import select
import sys
import termios
import tty

CTRL, SHIFT, ALT = 0x01, 0x02, 0x04
PRESS, RELEASE = 1, 3  # kitty keyboard protocol での値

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


def parse_kitty(seq):
    """kitty keyboard protocol のシーケンスを (キーの識別子, 動作, 文字またはシーケンス) に変換する

    文字は、従来の端末で同じキーを押したときに届くものに揃える。該当しなければ空文字列。
    動作は PRESS、RELEASE、または 2（リピート）。kitty 形式でなければ None を返す
    """
    m = re.fullmatch(r"\x1b\[(\d*)[\d:]*;(\d*)(?::(\d))?(?:;([\d:]*))?([A-Zu~])", seq)
    if not m:
        return None
    code, modifier, event, text, final = m.groups()
    mods = int(modifier or 1) - 1 & 7  # bit 0 = Shift, 1 = Alt, 2 = Ctrl（Caps Lock などは無視）
    if final != "u":
        s = f"\x1b[{code or 1};{mods + 1}{final}"
    elif mods & 4:
        s = chr(int(code) & 0x1f) if ord("a") <= int(code) <= ord("z") else ""
    elif mods & 2:
        s = ""
    else:
        s = "".join(chr(int(c)) for c in (text or code).split(":"))
    return code + final, int(event or PRESS), s


class HeldKeys:
    """押しているキーを覚え、変化のたびに =REPORT を作る"""

    def __init__(self):
        self.keys = {}  # キーの識別子 → (修飾キー, キーコード)。押した順

    def update(self, key_id, action, key):
        """押しているキーの組が変わったら =REPORT を、変わらなければ None を返す"""
        if action == RELEASE:
            changed = self.keys.pop(key_id, None)
        else:
            # キーリピートは無視する。リピートを PRESS として送る端末もある（WezTerm 20260829 で確認）
            changed = key and key_id not in self.keys
            if changed:
                self.keys[key_id] = key
        return self.report() if changed else None

    def report(self):
        held = list(self.keys.values())[-6:]
        mod = held[-1][0] if held else 0
        return "=" + "+".join(f"{b:02x}" for b in (mod, *(code for _, code in held)))


def read_input(fd):
    """1 文字、または ESC で始まるひと続きのシーケンスを読む"""
    s = os.read(fd, 1).decode("latin-1")
    if s == "\x1b":
        # 単独の ESC キーなら後続のバイトは来ない
        while select.select([fd], [], [], 0.05)[0]:
            s += os.read(fd, 1).decode("latin-1")
            if re.fullmatch(r"\x1b([^\[O]|[\[O][\d;:]*[^\d;:])", s):
                break
    return s


def main():
    interactive = sys.argv[1:] == ["-i"]
    if len(sys.argv) > 1 and not interactive:
        print(__doc__.strip())
        return 0

    args = []
    held = HeldKeys()
    fd = os.open("/dev/tty", os.O_RDWR)
    saved = termios.tcgetattr(fd)
    try:
        tty.setraw(fd)  # Ctrl+S なども文字として読む
        if interactive:
            # 同じ端末に画面を表示するエミュレータのために、出力の改行の変換は残す
            mode = termios.tcgetattr(fd)
            mode[1] = saved[1]
            termios.tcsetattr(fd, termios.TCSADRAIN, mode)
            # kitty keyboard protocol の全機能を有効にする。非対応の端末は無視する
            os.write(fd, b"\x1b[>31u")
        else:
            os.write(fd, "キーを入力してください（Ctrl+D で終了）: ".encode())
        while s := read_input(fd):
            event = parse_kitty(s) if interactive else None
            if event:
                key_id, action, s = event
            if s == "\x04" and not (event and action == RELEASE):
                break
            if s == "\x03":
                return 130
            key = KEYS.get(s) or parse_sequence(s)
            if event:
                if line := held.update(key_id, action, key):
                    os.write(sys.stdout.fileno(), f"{line}\n".encode())
                continue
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
        if interactive:
            os.write(fd, b"\x1b[<u")  # 元の形式に戻す
        termios.tcsetattr(fd, termios.TCSADRAIN, saved)
        if not interactive:
            os.write(fd, b"\n")
    if not interactive:
        print(*args)
    return 0


if __name__ == "__main__":
    sys.exit(main())
