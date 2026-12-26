// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 *
 * MCU と sericon を接続した、BuntanPC 全体のエミュレータ
 */
#include "system.h"
#include "sericon.h"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <poll.h>
#include <unistd.h>

namespace {

const char kUsage[] =
  "usage: buntanpc [--fast] PMEM_HEX DMEM_HEX SD_IMAGE [KEY | @MS | -]...\n"
  "\n"
  "PMEM_HEX と DMEM_HEX をメモリに書き込み、SD_IMAGE を SD カードとして起動する。\n"
  "続く引数を順に処理した後の、画面とカーソル位置（左上が 1;1）を出力する。\n"
  "出力先が端末なら、途中の画面も随時表示する。\n"
  "SD_IMAGE には、動作中の書き込みがそのまま反映される。\n"
  "--fast を付けると、MCU を C++ の実装で動かす高速版を使う。\n"
  "\n"
  "KEY はキーを押して離す（50 ミリ秒）。形式は sericon の引数と同じ。\n"
  "@MS は実機の時間で MS ミリ秒待つ。\n"
  "- は、1 行に 1 つずつ書かれた KEY や @MS を標準入力から随時読んで処理する。\n"
  "入力が無い間も動作を続け、入力が閉じられたら次の引数に進む。\n"
  "この間は、実機より速く動かないように調整する。\n";

struct Step {
  enum { kKey, kWait, kStdin } kind;
  uint64_t key;
  int ms;
};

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

Step parse_step(const std::string& s) {
  if (s == "-") {
    return {Step::kStdin, 0, 0};
  }
  if (s[0] == '@') {
    return {Step::kWait, 0, parse_ms(s.substr(1))};
  }
  return {Step::kKey, parse_key(s), 0};
}

// 標準入力が届くのを待たずに、行単位で読む
class StdinReader {
public:
  // 1 行を読めたら true を返す
  bool read_line(std::string& line) {
    pollfd fd = {STDIN_FILENO, POLLIN, 0};
    if (buf_.find('\n') == std::string::npos && !closed_ && poll(&fd, 1, 0) > 0) {
      char data[256];
      const ssize_t n = read(STDIN_FILENO, data, sizeof(data));
      if (n > 0) {
        buf_.append(data, n);
      } else {
        closed_ = true;
      }
    }
    const size_t end = buf_.find('\n');
    if (end == std::string::npos) {
      return false;
    }
    line = buf_.substr(0, end);
    buf_.erase(0, end + 1);
    return true;
  }

  bool closed() const { return closed_; }

private:
  std::string buf_;
  bool closed_ = false;
};

// 対話操作の間、実機の速さを超えないように調整する。
// 全速で動かすと、時間を計るアプリが速く進みすぎ、キー入力を待つだけの間もパソコンの CPU を使い切ってしまう。
class Pacer {
public:
  // 実機の時間で 1 ミリ秒分動かすたびに呼ぶ
  void wait_1ms() {
    next_ += std::chrono::milliseconds(1);
    const auto now = Clock::now();
    if (now < next_) {
      std::this_thread::sleep_until(next_);
    } else if (now - next_ > kMaxDelay) {
      next_ = now; // 小さな遅れは後で取り戻すが、大きく遅れたら諦める
    }
  }

private:
  using Clock = std::chrono::steady_clock;
  static constexpr std::chrono::milliseconds kMaxDelay{100};

  Clock::time_point next_ = Clock::now();
};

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
    for (int line = 0; line < Screen::kLines; ++line) {
      print_line(screen.line_text(line),
                 screen.cursor_visible && line == screen.cursor_line ? screen.cursor_column : -1);
    }
    std::cout << shown_.substr(shown_.rfind("cursor: "));
    std::cout << "\x1b[?7h" << std::flush;
  }

private:
  // cursor_column（0 以上の場合）の文字を反転表示する
  static void print_line(const std::string& text, int cursor_column) {
    int column = 0;
    for (size_t i = 0; i < text.size(); ++column) {
      size_t end = i + 1;
      while (end < text.size() && (text[end] & 0xc0) == 0x80) { // UTF-8 の後続バイト
        ++end;
      }
      print_cell(text.substr(i, end - i), column == cursor_column);
      i = end;
    }
    for (; column <= cursor_column; ++column) {
      print_cell(" ", column == cursor_column);
    }
    std::cout << "\x1b[K\n"; // 前回の表示の残りを消す
  }

  static void print_cell(const std::string& c, bool reverse) {
    if (reverse) {
      std::cout << "\x1b[7m" << c << "\x1b[m";
    } else {
      std::cout << c;
    }
  }

  std::string shown_;
};

} // namespace

int main(int argc, char** argv) {
  const bool fast = argc >= 2 && std::string(argv[1]) == "--fast";
  if (fast) {
    --argc;
    ++argv;
  }
  if (argc < 4) {
    std::cerr << kUsage;
    return 1;
  }
  try {
    std::vector<Step> steps;
    for (int i = 4; i < argc; ++i) {
      steps.push_back(parse_step(argv[i]));
    }

    constexpr int kViewIntervalMs = 10;
    const bool live = isatty(STDOUT_FILENO);
    LiveView view;
    const std::unique_ptr<System> system =
      (fast ? make_fast_system : make_rtl_system)(argv[1], argv[2], argv[3]);

    int elapsed_ms = 0;
    Pacer* pacer = nullptr; // 速さを調整する間だけ設定する
    auto run = [&](int ms) {
      for (int t = 0; t < ms; ++t) {
        if (live && elapsed_ms++ % kViewIntervalMs == 0) {
          view.update(system->screen());
        }
        system->run_1ms();
        if (pacer) {
          pacer->wait_1ms();
        }
      }
    };

    auto process = [&](const Step& step) {
      if (step.kind == Step::kKey) {
        system->key_report(step.key);
        run(10);
        system->key_report(0);
        run(40);
      } else {
        run(step.ms);
      }
    };

    StdinReader input;
    for (const Step& step : steps) {
      if (step.kind != Step::kStdin) {
        process(step);
        continue;
      }
      Pacer stdin_pacer;
      pacer = &stdin_pacer;
      while (!input.closed()) {
        std::string line;
        if (input.read_line(line)) {
          process(parse_step(line));
        } else {
          run(1);
        }
      }
      pacer = nullptr;
    }

    if (live) {
      view.update(system->screen());
    } else {
      system->screen().print(std::cout);
    }
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 1;
  }
}
