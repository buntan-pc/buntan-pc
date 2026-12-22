// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 *
 * MCU と sericon を接続した、BuntanPC 全体のエミュレータ
 */
#include "board.h"
#include "sericon.h"

#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

#include <unistd.h>

namespace {

const char kUsage[] =
  "usage: buntanpc PMEM_HEX DMEM_HEX MS\n"
  "\n"
  "PMEM_HEX と DMEM_HEX をメモリに書き込んだ状態で起動し、\n"
  "実機の時間で MS ミリ秒動かした後の画面とカーソル位置（左上が 1;1）を出力する。\n"
  "出力先が端末なら、途中の画面も随時表示する。\n";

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

// 端末に画面を表示する。前回から変化があれば、同じ場所に画面全体を描き直す。
class LiveView {
public:
  void update(const Screen& screen) {
    std::ostringstream out;
    screen.print(out);
    if (out.str() == shown_) {
      return;
    }
    if (!shown_.empty()) {
      std::cout << "\x1b[" << Screen::kLines + 1 << "A"; // 表示の先頭に戻る（+ 1 は "cursor: ..." の行）
    }
    shown_ = out.str();
    std::cout << "\x1b[?7l"; // 端末の幅を超える行を折り返さない
    for (char c : shown_) {
      if (c == '\n') {
        std::cout << "\x1b[K"; // 前回の表示の残りを消す
      }
      std::cout << c;
    }
    std::cout << "\x1b[?7h" << std::flush;
  }

private:
  std::string shown_;
};

} // namespace

int main(int argc, char** argv) {
  if (argc != 4) {
    std::cerr << kUsage;
    return 1;
  }
  try {
    constexpr int kViewIntervalMs = 10;
    const int ms = parse_ms(argv[3]);
    const bool live = isatty(STDOUT_FILENO);
    LiveView view;
    Board board(argv[1], argv[2]);
    Sericon sericon;

    static_assert(Board::kClockHz == Sericon::kClockHz);
    for (int t = 0; t < ms; ++t) {
      if (live && t % kViewIntervalMs == 0) {
        view.update(sericon.screen());
      }
      for (int i = 0; i < Board::kClockHz / 1000; ++i) {
        const bool to_sericon = board.uart3_tx();
        const bool to_board = sericon.uart_tx();
        board.tick(to_board);
        sericon.tick(to_sericon);
      }
    }

    if (live) {
      view.update(sericon.screen());
    } else {
      sericon.screen().print(std::cout);
    }
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 1;
  }
}
