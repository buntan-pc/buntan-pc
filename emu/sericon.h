// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 */
#pragma once

#include <array>
#include <cstdint>
#include <iosfwd>
#include <memory>
#include <string>

class Vsericon;

struct Screen {
  static constexpr int kLines = 37;
  static constexpr int kColumns = 128;

  std::array<std::array<uint8_t, kColumns>, kLines> cells;
  int cursor_line, cursor_column; // 左上を 0, 0 とする
  bool cursor_visible;

  // 表示できない文字は Unicode の制御文字用記号に置き換え、行末の空白は除く
  std::string line_text(int line) const;

  // 全行とカーソル位置（左上が 1;1）を出力する
  void print(std::ostream& out) const;
};

// "04" や "02+04"（修飾キー+キーコード、16 進）を、USB キーボードのレポートに変換する
uint64_t parse_key(const std::string& s);

// sericon の RTL を 1 クロックずつ動かす
class Sericon {
public:
  static constexpr int kClockHz = 27'000'000;
  static constexpr int kBaud = 9600;

  Sericon();
  ~Sericon();

  void tick(bool uart_rx);
  bool uart_tx() const;

  // USB キーボードの 8 バイトのレポートを与える（先頭バイトが最下位）
  void key_report(uint64_t report);

  Screen screen() const;

private:
  std::unique_ptr<Vsericon> top_;
};
