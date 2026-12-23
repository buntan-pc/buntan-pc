// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 */
#pragma once

#include "sdcard.h"

#include <cstdint>
#include <memory>
#include <string>

class Vboard;

// BuntanPC Board Rev.2 の RTL を 1 クロックずつ動かす
class Board {
public:
  static constexpr int kClockHz = 27'000'000;

  // uas が出力した HEX ファイルをメモリに書き込んだ状態で起動する
  Board(const std::string& pmem_hex, const std::string& dmem_hex, const std::string& sd_image);
  ~Board();

  void tick(bool uart3_rx);
  bool uart3_tx() const;

private:
  void connect_sd();

  std::unique_ptr<Vboard> top_;
  SdCard sd_;
  bool sd_cs_ = true, sd_sclk_ = false; // 前のクロックでの値
  int sd_bit_ = 0;                      // 送受信済みのビット数
  uint8_t sd_shift_ = 0;                // 受信途中の値
};
