// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 */
#pragma once

#include <memory>
#include <string>

class Vboard;

// BuntanPC Board Rev.2 の RTL を 1 クロックずつ動かす
class Board {
public:
  static constexpr int kClockHz = 27'000'000;

  // uas が出力した HEX ファイルをメモリに書き込んだ状態で起動する
  Board(const std::string& pmem_hex, const std::string& dmem_hex);
  ~Board();

  void tick(bool uart3_rx);
  bool uart3_tx() const;

private:
  std::unique_ptr<Vboard> top_;
};
