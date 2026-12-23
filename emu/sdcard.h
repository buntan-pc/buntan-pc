// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 */
#pragma once

#include <cstdint>
#include <deque>
#include <fstream>
#include <string>
#include <vector>

// SPI モードの SD カード（SDHC）。ディスクイメージを読み書きする。
// 1 バイトの送受信は、output() の値を読んだ後に input() を呼ぶことで行う。
class SdCard {
public:
  explicit SdCard(const std::string& image_path);

  void select(bool selected);        // CS の変化
  uint8_t output() const;            // 次の 1 バイトの期間にカードが出力する値
  void input(uint8_t value);         // 1 バイトの送受信が完了した

private:
  static constexpr int kBlockSize = 512;

  void execute_command();
  void send_data(const std::vector<uint8_t>& data);
  std::vector<uint8_t> csd() const;
  void write_block();

  std::fstream image_;
  uint32_t num_blocks_;
  std::deque<uint8_t> out_;          // カードが出力する予定の値
  std::vector<uint8_t> in_;          // 受信途中のコマンドまたはデータ
  enum { kCommand, kWaitToken, kData } state_ = kCommand;
  uint32_t write_addr_ = 0;
  bool selected_ = false;
  bool idle_ = true;                 // 初期化が済むまで true
};
