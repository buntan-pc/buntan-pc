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
#include <vector>

class Vsericon;

struct Screen {
  static constexpr int kLines = 37;
  static constexpr int kColumns = 128;

  std::array<std::array<uint8_t, kColumns>, kLines> cells;
  int cursor_line, cursor_column; // 左上を 0, 0 とする
  bool cursor_visible;
  bool statusline;             // 最上段がステータスラインかどうか
  uint32_t color_fg, color_bg; // 0xRRGGBB

  // 表示できない文字は Unicode の制御文字用記号に置き換え、行末の空白は除く
  std::string line_text(int line) const;

  // 全行とカーソル位置（左上が 1;1）を出力する
  void print(std::ostream& out) const;
};

// "04" や "02+04"（修飾キー+キーコード、16 進）を、USB キーボードのレポートに変換する
uint64_t parse_key(const std::string& s);

// "00+04+05"（修飾キー+キーコード... 、16 進、キーは 6 個まで）を、USB キーボードのレポートに変換する
uint64_t parse_report(const std::string& s);

// sericon の RTL を動かす
//
// UART で接続する方法は 2 つあり、片方だけを使う。
// - 信号：tick() で 1 クロックずつ動かし、UART の回路も含めて再現する。
// - バイト単位：1 バイトの受信やキー入力のたびに、その処理に必要な分だけ動かす。
class Sericon {
public:
  static constexpr int kClockHz = 27'000'000;
  static constexpr int kBaud = 9600;

  Sericon();
  ~Sericon();

  // 信号で接続する
  void tick(bool uart_rx);
  bool uart_tx() const;

  // USB キーボードの 8 バイトのレポートを与える（先頭バイトが最下位）
  void key_report(uint64_t report);

  // バイト単位で接続する。どちらも処理が終わるまで RTL を動かす。
  void receive_byte(uint8_t value);
  std::vector<uint8_t> key_report_to_bytes(uint64_t report); // sericon が送信するバイト列を返す

  Screen screen() const;

private:
  std::unique_ptr<Vsericon> top_;
};
