#!/usr/bin/python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Kota UCHIDA
"""ファイルを格納した SD カードのディスクイメージ（MBR + FAT16、32 MiB）を作る。

使い方: ./mksdimg.py IMAGE [FILE...]

ファイル名は 8.3 形式に限る。
"""
import pathlib
import struct
import sys

# SD カードの容量
# FAT16 は 2GB まで対応しているが、DOS が扱える上限が 32 MB まで。
SD_SIZE_MB = 32

BPB_BytsPerSec = 512
SD_SECTORS = SD_SIZE_MB * 1024 * 1024 // BPB_BytsPerSec
PartitionSector = 2048
BPB_TotSec16 = SD_SECTORS - PartitionSector
BPB_RsvdSecCnt = 1
BPB_NumFATs = 2
BPB_FATSz16 = 32
BPB_RootEntCnt = 512
BPB_SecPerClus = 8

FirstFATSector = PartitionSector + BPB_RsvdSecCnt
RootEntSector = FirstFATSector + BPB_NumFATs * BPB_FATSz16
FirstDataSector = RootEntSector + BPB_RootEntCnt * 32 // BPB_BytsPerSec
BytsPerClus = BPB_SecPerClus * BPB_BytsPerSec
TotalClusters = (SD_SECTORS - FirstDataSector) // BPB_SecPerClus


def fn83(name):
    stem, _, ext = name.upper().partition(".")
    if not 1 <= len(stem) <= 8 or len(ext) > 3 or "." in ext or not name.isascii():
        raise ValueError(f"8.3 形式のファイル名ではありません: {name}")
    return f"{stem:8}{ext:3}".encode()


def make_image(files):
    """files は {ファイル名: 内容}"""
    if len(files) > BPB_RootEntCnt:
        raise ValueError("ファイル数が多すぎてルートディレクトリに収まりません")
    image = bytearray(SD_SECTORS * BPB_BytsPerSec)

    # MBR。DOS が認識する FAT16（LBA）のパーティションを 1 つ置く。
    struct.pack_into("<B3sB3sII", image, 446,
                     0, b"\xfe\xff\xff", 0x0e, b"\xfe\xff\xff", PartitionSector, BPB_TotSec16)
    image[510:512] = b"\x55\xaa"

    pbr = PartitionSector * BPB_BytsPerSec
    struct.pack_into("<3s8sHBHBHHBHHHII", image, pbr,
                     b"\xeb\x3c\x90", b"BUNTANPC", BPB_BytsPerSec, BPB_SecPerClus, BPB_RsvdSecCnt,
                     BPB_NumFATs, BPB_RootEntCnt, BPB_TotSec16, 0xf8, BPB_FATSz16, 63, 255,
                     PartitionSector, 0)
    struct.pack_into("<BBBI11s8s", image, pbr + 36,
                     0x80, 0, 0x29, 0, b"NO NAME    ", b"FAT16   ")
    image[pbr + 510:pbr + 512] = b"\x55\xaa"

    fat = [0xfff8, 0xffff]
    for i, (name, data) in enumerate(files.items()):
        first = len(fat) if data else 0
        struct.pack_into("<11sB14xHI", image, RootEntSector * BPB_BytsPerSec + i * 32,
                         fn83(name), 0x20, first, len(data))
        if data:
            offset = FirstDataSector * BPB_BytsPerSec + (first - 2) * BytsPerClus
            last = first + (len(data) - 1) // BytsPerClus
            if last >= TotalClusters + 2:
                raise ValueError("ファイルがイメージに収まりません")
            image[offset:offset + len(data)] = data
            fat += [*range(first + 1, last + 1), 0xffff]
    for i in range(BPB_NumFATs):
        struct.pack_into(f"<{len(fat)}H", image, (FirstFATSector + i * BPB_FATSz16) * BPB_BytsPerSec, *fat)
    return image


def main():
    if len(sys.argv) < 2 or sys.argv[1] in ("-h", "--help"):
        print(__doc__.strip())
        return 0 if len(sys.argv) > 1 else 1
    paths = [pathlib.Path(p) for p in sys.argv[2:]]
    try:
        image = make_image({p.name: p.read_bytes() for p in paths})
        pathlib.Path(sys.argv[1]).write_bytes(image)
    except (OSError, ValueError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
