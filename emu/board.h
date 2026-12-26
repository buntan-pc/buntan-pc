// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 */
#pragma once

#include "sdcard.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class Vboard;

// BuntanPC Board Rev.2 を 1 クロックずつ動かす
class Board {
public:
  static constexpr int kClockHz = 27'000'000;
  static constexpr size_t kPmemWords = 1 << 14;
  static constexpr size_t kDmemWords = 1 << 13;
  static constexpr size_t kDmemGvarStart = 0x100 / 2; // mcu_rev2.sv の DMEM_GVAR_START（ワード単位）

  virtual ~Board() = default;
  virtual void tick(bool uart3_rx) = 0;
  virtual bool uart3_tx() const = 0;
};

// uas が出力した、1 行に 1 ワードが書かれた HEX ファイルを読む
std::vector<uint32_t> read_hex(const std::string& path, size_t max_words);

// RTL をそのまま動かす
class RtlBoard : public Board {
public:
  // HEX ファイルをメモリに書き込んだ状態で起動する
  RtlBoard(const std::string& pmem_hex, const std::string& dmem_hex, const std::string& sd_image);
  ~RtlBoard() override;

  void tick(bool uart3_rx) override;
  bool uart3_tx() const override;

private:
  void connect_sd();

  std::unique_ptr<Vboard> top_;
  SdCard sd_;
  bool sd_cs_ = true, sd_sclk_ = false; // 前のクロックでの値
  int sd_bit_ = 0;                      // 送受信済みのビット数
  uint8_t sd_shift_ = 0;                // 受信途中の値
};
