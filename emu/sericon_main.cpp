// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 *
 * sericon 単体のエミュレータ
 */
#include "sericon.h"

#include <cstdint>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include <unistd.h>

namespace {

constexpr int kBitClocks = Sericon::kClockHz / Sericon::kBaud;
constexpr int kByteClocks = kBitClocks * 10;

const char kUsage[] =
  "usage: sericon [KEY...] < UART_RX_BYTES\n"
  "\n"
  "標準入力のバイト列を sericon に受信させ、続いて KEY を順に押し、\n"
  "最終画面、カーソル位置（左上が 1;1）、sericon が送信したバイト列を出力する。\n"
  "\n"
  "KEY は USB HID のキーコード（16 進）。修飾キーは MOD+KEY の形で付ける。\n"
  "  例: 04 = a、02+04 = Shift+a、01+16 = Ctrl+s、52 = 上矢印\n";

// sericon の UART に接続された相手を演じる
class UartPeer {
public:
  explicit UartPeer(Sericon& sericon) : sericon_(sericon) {}

  void send(uint8_t value) {
    const int frame = value << 1 | 0x200; // スタートビットとストップビットを付加
    for (int i = 0; i < 10; ++i) {
      run(kBitClocks, frame >> i & 1);
    }
  }

  void run(int clocks, bool rx = true) {
    for (int i = 0; i < clocks; ++i) {
      sericon_.tick(rx);
      receive();
    }
  }

  const std::vector<uint8_t>& received() const { return received_; }

private:
  void receive() {
    if (timer_ == 0) {
      if (!sericon_.uart_tx()) {
        timer_ = 1;
      }
      return;
    }
    ++timer_;
    if (timer_ % kBitClocks == kBitClocks / 2) { // 各ビットの中央
      const int bit = timer_ / kBitClocks;
      if (1 <= bit && bit <= 8) {
        shift_ = shift_ >> 1 | sericon_.uart_tx() << 7;
      } else if (bit == 9) {
        received_.push_back(shift_);
        timer_ = 0;
      }
    }
  }

  Sericon& sericon_;
  std::vector<uint8_t> received_;
  int timer_ = 0; // スタートビットの検出からの経過クロック数
  uint8_t shift_ = 0;
};

uint8_t parse_hex_byte(const std::string& s) {
  size_t used = 0;
  unsigned long value = 0x100;
  try {
    value = std::stoul(s, &used, 16);
  } catch (const std::logic_error&) {
  }
  if (value > 0xff || used != s.size()) {
    throw std::runtime_error("invalid key: " + s);
  }
  return value;
}

uint64_t parse_key(const std::string& s) {
  const size_t plus = s.find('+');
  if (plus == std::string::npos) {
    return static_cast<uint64_t>(parse_hex_byte(s)) << 16;
  }
  return static_cast<uint64_t>(parse_hex_byte(s.substr(plus + 1))) << 16
    | parse_hex_byte(s.substr(0, plus));
}

void print_screen(const Screen& screen) {
  for (int line = 0; line < Screen::kLines; ++line) {
    std::cout << screen.line_text(line) << "\n";
  }
  std::cout << "cursor: " << screen.cursor_line + 1 << ";" << screen.cursor_column + 1
            << (screen.cursor_visible ? "" : " (hidden)") << "\n";
}

} // namespace

int main(int argc, char** argv) {
  try {
    std::vector<uint64_t> keys;
    for (int i = 1; i < argc; ++i) {
      const std::string arg = argv[i];
      if (arg == "-h" || arg == "--help") {
        std::cout << kUsage;
        return 0;
      }
      keys.push_back(parse_key(arg));
    }

    Sericon sericon;
    UartPeer uart(sericon);
    uart.run(kByteClocks);

    if (!isatty(STDIN_FILENO)) { // 端末なら受信バイト列は無しとする
      for (std::istreambuf_iterator<char> it(std::cin), end; it != end; ++it) {
        uart.send(*it);
      }
    }
    uart.run(kByteClocks);

    for (uint64_t key : keys) {
      sericon.key_report(key);
      uart.run(kByteClocks * 2); // 送信が終わるまで待つ
      sericon.key_report(0);
      uart.run(kByteClocks);
    }

    print_screen(sericon.screen());
    std::cout << "uart_tx:" << std::hex << std::setfill('0');
    for (uint8_t value : uart.received()) {
      std::cout << " " << std::setw(2) << static_cast<int>(value);
    }
    std::cout << "\n";
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 1;
  }
}
