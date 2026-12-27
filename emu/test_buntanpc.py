#!/usr/bin/python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Kota UCHIDA
"""BuntanPC 全体のエミュレータで、DOS の起動からアプリでのファイル保存までを確認する。"""
import os
import pathlib
import pty
import struct
import subprocess
import tempfile
import unittest

import mksdimg
from kbd2sericon import KEYS

EMU = pathlib.Path(__file__).resolve().parent
BUNTANPC = EMU / "obj_dir/buntanpc/buntanpc"
DOS = EMU.parent / "dos"


def key_args(text):
    return [f"{mod:02x}+{code:02x}" for mod, code in (KEYS[c] for c in text)]


def read_file(image, fn83):
    """ルートディレクトリにある、1 クラスタ以下のファイルの内容を返す"""
    root = image.index(fn83, mksdimg.RootEntSector * mksdimg.BPB_BytsPerSec)
    cluster, size = struct.unpack_from("<HI", image, root + 26)
    start = mksdimg.FirstDataSector * mksdimg.BPB_BytsPerSec + (cluster - 2) * mksdimg.BytsPerClus
    return image[start:start + size]


class BuntanPCTest(unittest.TestCase):
    def test_edit_and_save(self):
        self.check_edit_and_save()

    def test_edit_and_save_fast(self):
        self.check_edit_and_save("--fast")

    def check_edit_and_save(self, *options):
        with tempfile.TemporaryDirectory() as d:
            sd = pathlib.Path(d) / "sd.img"
            sd.write_bytes(mksdimg.make_image(
                {"edit.exe": (DOS / "apps/edit.exe").read_bytes()}))
            out = subprocess.run(
                [BUNTANPC, *options, DOS / "dos.pmem.hex", DOS / "dos.dmem.hex", sd,
                 "@1000", *key_args("edit a.txt\r"),
                 "@1200", *key_args("hi\ryo\x13"), "@800"],  # \x13 = Ctrl+S（保存）
                check=True, stdout=subprocess.PIPE).stdout.decode()
            image = sd.read_bytes()
        self.assertIn("File saved: a.txt (6 bytes)", out)
        self.assertEqual(read_file(image, b"A       TXT"), b"hi\nyo\n")

    def test_interactive(self):
        # 端末で打った文字が、入力を続けている間に画面に現れる
        with tempfile.TemporaryDirectory() as d:
            sd = pathlib.Path(d) / "sd.img"
            sd.write_bytes(mksdimg.make_image({}))
            # テスト中に音を鳴らさないよう、受け取った音を捨てるだけの pacat に差し替える
            pacat = pathlib.Path(d) / "pacat"
            pacat.write_text("#!/bin/sh\nexec cat >/dev/null\n")
            pacat.chmod(0o755)
            pid, fd = pty.fork()
            if pid == 0:
                os.environ["PATH"] = f"{d}:{os.environ['PATH']}"
                os.execl(EMU / "emu.sh", "emu.sh", sd)
            try:
                for expected, keys in ((b"\n> ", b"hi"), (b"\n> hi", b"\x04")):
                    out = b""
                    while expected not in out:
                        out += os.read(fd, 4096)
                    os.write(fd, keys)
                while os.read(fd, 4096):
                    pass
            except OSError:  # 子プロセスが終了した
                pass
            os.close(fd)
            _, status = os.waitpid(pid, 0)
        self.assertEqual(status, 0)
        self.assertIn(b"\n> hi", out)


if __name__ == "__main__":
    unittest.main()
