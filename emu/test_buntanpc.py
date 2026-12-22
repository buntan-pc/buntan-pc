#!/usr/bin/python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Kota UCHIDA
"""MCU と sericon を接続したエミュレータで、DOS の動作を確認する。"""
import pathlib
import subprocess
import unittest

EMU = pathlib.Path(__file__).resolve().parent
BUNTANPC = EMU / "obj_dir/buntanpc/buntanpc"
DOS = EMU.parent / "dos"


class BuntanPCTest(unittest.TestCase):
    def test_boot(self):
        # 起動メッセージは電源投入後 500 ミリ秒以内に表示される
        out = subprocess.run(
            [BUNTANPC, DOS / "dos.pmem.hex", DOS / "dos.dmem.hex", "500"],
            check=True, stdout=subprocess.PIPE).stdout.decode()
        self.assertRegex(out, r"(?m)^BuntanPC DOS build \d+$")


if __name__ == "__main__":
    unittest.main()
