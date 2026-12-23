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
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <unistd.h>

namespace {

const char kUsage[] =
  "usage: buntanpc PMEM_HEX DMEM_HEX SD_IMAGE [KEY | @MS]...\n"
  "\n"
  "PMEM_HEX と DMEM_HEX をメモリに書き込み、SD_IMAGE を SD カードとして起動する。\n"
  "続く引数を順に処理した後の、画面とカーソル位置（左上が 1;1）を出力する。\n"
  "出力先が端末なら、途中の画面も随時表示する。\n"
  "SD_IMAGE には、動作中の書き込みがそのまま反映される。\n"
  "\n"
  "KEY はキーを押して離す（50 ミリ秒）。形式は sericon の引数と同じ。\n"
  "@MS は実機の時間で MS ミリ秒待つ。\n";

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
  if (argc < 4) {
    std::cerr << kUsage;
    return 1;
  }
  try {
    struct Step {
      bool is_key;
      uint64_t key;
      int ms;
    };
    std::vector<Step> steps;
    for (int i = 4; i < argc; ++i) {
      const std::string arg = argv[i];
      if (arg[0] == '@') {
        steps.push_back({false, 0, parse_ms(arg.substr(1))});
      } else {
        steps.push_back({true, parse_key(arg), 0});
      }
    }

    constexpr int kViewIntervalMs = 10;
    const bool live = isatty(STDOUT_FILENO);
    LiveView view;
    Board board(argv[1], argv[2], argv[3]);
    Sericon sericon;

    static_assert(Board::kClockHz == Sericon::kClockHz);
    int elapsed_ms = 0;
    auto run = [&](int ms) {
      for (int t = 0; t < ms; ++t) {
        if (live && elapsed_ms++ % kViewIntervalMs == 0) {
          view.update(sericon.screen());
        }
        for (int i = 0; i < Board::kClockHz / 1000; ++i) {
          const bool to_sericon = board.uart3_tx();
          const bool to_board = sericon.uart_tx();
          board.tick(to_board);
          sericon.tick(to_sericon);
        }
      }
    };

    for (const Step& step : steps) {
      if (step.is_key) {
        sericon.key_report(step.key);
        run(10);
        sericon.key_report(0);
        run(40);
      } else {
        run(step.ms);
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
