// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 *
 * MCU と sericon を接続した、BuntanPC 全体のエミュレータ
 */
#include "board.h"
#include "sericon.h"

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

const char kUsage[] =
  "usage: buntanpc PMEM_HEX DMEM_HEX MS\n"
  "\n"
  "PMEM_HEX と DMEM_HEX をメモリに書き込んだ状態で起動し、\n"
  "実機の時間で MS ミリ秒動かした後の画面とカーソル位置（左上が 1;1）を出力する。\n";

int parse_ms(const std::string& s) {
  size_t used = 0;
  int value = -1;
  try {
    value = std::stoi(s, &used);
  } catch (const std::logic_error&) {
  }
  if (value < 0 || used != s.size()) {
    throw std::runtime_error("invalid time: " + s);
  }
  return value;
}

} // namespace

int main(int argc, char** argv) {
  if (argc != 4) {
    std::cerr << kUsage;
    return 1;
  }
  try {
    const int64_t clocks = int64_t{parse_ms(argv[3])} * (Board::kClockHz / 1000);
    Board board(argv[1], argv[2]);
    Sericon sericon;

    static_assert(Board::kClockHz == Sericon::kClockHz);
    for (int64_t i = 0; i < clocks; ++i) {
      const bool to_sericon = board.uart3_tx();
      const bool to_board = sericon.uart_tx();
      board.tick(to_board);
      sericon.tick(to_sericon);
    }

    sericon.screen().print(std::cout);
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 1;
  }
}
