#!/usr/bin/python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Kota UCHIDA
"""BuntanPC 全体のエミュレータで、DOS の起動からアプリでのファイル保存までを確認する。"""
import pathlib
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
        with tempfile.TemporaryDirectory() as d:
            sd = pathlib.Path(d) / "sd.img"
            sd.write_bytes(mksdimg.make_image(
                {"edit.exe": (DOS / "apps/edit.exe").read_bytes()}))
            out = subprocess.run(
                [BUNTANPC, DOS / "dos.pmem.hex", DOS / "dos.dmem.hex", sd,
                 "@1000", *key_args("edit a.txt\r"),
                 "@1200", *key_args("hi\ryo\x13"), "@800"],  # \x13 = Ctrl+S（保存）
                check=True, stdout=subprocess.PIPE).stdout.decode()
            image = sd.read_bytes()
        self.assertIn("File saved: a.txt (6 bytes)", out)
        self.assertEqual(read_file(image, b"A       TXT"), b"hi\nyo\n")


if __name__ == "__main__":
    unittest.main()
