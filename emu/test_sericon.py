#!/usr/bin/python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Kota UCHIDA
"""sericon 単体エミュレータを通して、アプリが使う代表的な機能を確認する。"""
import os
import pathlib
import pty
import subprocess
import unittest

EMU = pathlib.Path(__file__).resolve().parent
SERICON = EMU / "obj_dir/sericon/sericon"
NUM_LINES = 37


def run(rx=b"", keys=()):
    """(画面の行のリスト, カーソル表示, 送信バイト列) を返す"""
    out = subprocess.run([SERICON, *keys], input=rx, check=True,
                         stdout=subprocess.PIPE).stdout.decode()
    lines = out.splitlines()
    cursor = lines[NUM_LINES].removeprefix("cursor: ")
    uart_tx = bytes.fromhex(lines[NUM_LINES + 1].removeprefix("uart_tx:"))
    return lines[:NUM_LINES], cursor, uart_tx


class SericonTest(unittest.TestCase):
    def test_prompt_and_statusline(self):
        # DOS と同様に、ステータスラインとスクロールする入力行を使う
        screen, cursor, _ = run(
            b"\x1b[2r\x1b[999Hold\none\n> typo\x1b[3G\x1b[Kls"
            b"\x1b7\x1b[1Hstatus\x1b8!")
        self.assertEqual(screen[0], "status")
        self.assertEqual(screen[1:-3], [""] * (NUM_LINES - 4))
        self.assertEqual(screen[-3:], ["old", "one", "> ls!"])
        self.assertEqual(cursor, "37;6")

    def test_alternate_buffer(self):
        main = b"\x1b[2r\x1b[999Hmain"
        ext = b"\x1b[?1049h\x1b[HCAFE\nBABE\x1b[1;3HX"
        screen, cursor, _ = run(main + ext)
        self.assertEqual(screen, ["CAXE", "BABE"] + [""] * (NUM_LINES - 2))
        self.assertEqual(cursor, "1;4 (hidden)")

        screen, cursor, _ = run(main + ext + b"\x1b[?1049l")
        self.assertEqual(screen, [""] * (NUM_LINES - 1) + ["main"])
        self.assertEqual(cursor, "37;5")

    def test_keys(self):
        # a, Shift+a, Ctrl+s, 上矢印
        _, _, uart_tx = run(keys=["04", "02+04", "01+16", "52"])
        self.assertEqual(uart_tx, b"aA\x13\x1c")

    def test_kbd2sericon(self):
        # 端末で打った文字が、キーコードを経て元の文字として送信される
        typed = bytes(range(0x20, 0x7f)) + b"\r\t\x7f\x13\x1b[A"
        pid, fd = pty.fork()
        if pid == 0:
            os.execl("/bin/sh", "sh", "-c", f"'{SERICON}' $('{EMU}/kbd2sericon.py')")
        out = b""
        while b": " not in out:  # 入力を促す表示を待つ
            out += os.read(fd, 1024)
        os.write(fd, typed + b"\x04")
        try:
            while data := os.read(fd, 1024):
                out += data
        except OSError:  # 子プロセスが終了した
            pass
        os.close(fd)
        os.waitpid(pid, 0)
        uart_tx = out.decode().rsplit("uart_tx:", 1)[1]
        self.assertEqual(bytes.fromhex(uart_tx), typed[:95] + b"\n\t\b\x13\x1c")


if __name__ == "__main__":
    unittest.main()
