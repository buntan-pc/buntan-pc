// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 *
 * MCU と sericon を接続した、BuntanPC 全体のエミュレータ
 */
#include "system.h"
#include "sericon.h"
#include "speaker.h"

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace {

const char kUsage[] =
  "usage: buntanpc [--fast] PMEM_HEX DMEM_HEX SD_IMAGE [KEY | =REPORT | @MS | -]...\n"
  "\n"
  "PMEM_HEX と DMEM_HEX をメモリに書き込み、SD_IMAGE を SD カードとして起動する。\n"
  "続く引数を順に処理した後の、画面とカーソル位置（左上が 1;1）を出力する。\n"
  "出力先が端末なら、途中の画面も随時表示する。\n"
  "SD_IMAGE には、動作中の書き込みがそのまま反映される。\n"
  "--fast を付けると、MCU を C++ の実装で動かす高速版を使う。\n"
  "\n"
  "KEY はキーを押して離す（50 ミリ秒）。形式は sericon の引数と同じ。\n"
  "=REPORT は押しているキーの組を MOD+KEY+KEY... の形で指定する。次の =REPORT まで押し続ける。\n"
  "  例: =00+04 =00+04+05 =00 は、a を押し、b も押し、両方を離す。\n"
  "@MS は実機の時間で MS ミリ秒待つ。\n"
  "- は、1 行に 1 つずつ書かれた KEY、=REPORT、@MS を標準入力から随時読んで処理する。\n"
  "入力が無い間も動作を続け、入力が閉じられたら次の引数に進む。\n"
  "この間は、実機より速く動かないように調整する。\n"
  "さらに、圧電スピーカの音を pacat コマンドで鳴らす。\n";

struct Step {
  enum { kKey, kReport, kWait, kStdin } kind;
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
  if (s[0] == '=') {
    return {Step::kReport, parse_report(s.substr(1)), 0};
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

// 圧電スピーカの音を pacat コマンドで鳴らす。pacat が使えなければ何もしない。
class SoundPlayer {
public:
  SoundPlayer() {
    std::signal(SIGPIPE, SIG_IGN); // pacat が終了していても、エミュレータは動作を続ける
    const std::string command = "exec pacat --raw --format=s16ne --channels=1 --latency-msec=50 --rate="
      + std::to_string(Speaker::kSampleRate) + " >/dev/null 2>&1";
    pipe_ = popen(command.c_str(), "w");
    if (pipe_) {
      fcntl(fileno(pipe_), F_SETFL, O_NONBLOCK); // 音の再生が滞っても、エミュレータを止めない
    }
  }

  ~SoundPlayer() {
    if (pipe_) {
      pclose(pipe_);
    }
  }

  SoundPlayer(const SoundPlayer&) = delete;
  SoundPlayer& operator=(const SoundPlayer&) = delete;

  void play(const std::vector<int16_t>& samples) {
    if (!pipe_) {
      return;
    }
    // pacat の起動待ちなどで再生が遅れているときは、無音の部分を省いて追いつく
    int queued_bytes = 0;
    ioctl(fileno(pipe_), FIONREAD, &queued_bytes);
    if (queued_bytes > kMaxQueuedBytes) {
      const bool silent = std::all_of(samples.begin(), samples.end(), [](int16_t v) { return v == 0; });
      if (silent) {
        return;
      }
    }
    // 書き込めなかった音は捨てる
    [[maybe_unused]] const ssize_t n =
      write(fileno(pipe_), samples.data(), samples.size() * sizeof(samples[0]));
  }

private:
  static constexpr int kMaxQueuedBytes = Speaker::kSampleRate / 1000 * sizeof(int16_t) * 20; // 20 ミリ秒分

  FILE* pipe_;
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
    // 対話操作の間だけ用意する
    std::optional<Pacer> pacer;
    std::optional<SoundPlayer> player;
    auto run = [&](int ms) {
      for (int t = 0; t < ms; ++t) {
        if (live && elapsed_ms++ % kViewIntervalMs == 0) {
          view.update(system->screen());
        }
        system->run_1ms();
        if (player) {
          player->play(system->sound());
        }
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
      } else if (step.kind == Step::kReport) {
        system->key_report(step.key);
        run(10);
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
      player.emplace();
      pacer.emplace();
      while (!input.closed()) {
        std::string line;
        if (input.read_line(line)) {
          process(parse_step(line));
        } else {
          run(1);
        }
      }
      pacer.reset();
      player.reset();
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
