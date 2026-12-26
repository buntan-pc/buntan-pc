// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 */
#pragma once

#include <cstdint>
#include <deque>

// UART の 1 方向の通信路。1 バイトずつ、実機と同じ時間をかけて届ける。
// 時刻の単位はクロック。
class UartLine {
public:
  explicit UartLine(int byte_clocks) : byte_clocks_(byte_clocks) {}

  bool ready(uint64_t now) const { return now >= ready_at_; }

  // 前のバイトを送信中なら、value は捨てられる
  void send(uint64_t now, uint8_t value) {
    if (ready(now)) {
      ready_at_ = now + byte_clocks_;
      bytes_.push_back({ready_at_, value});
    }
  }

  // 届いたバイトがあれば取り出して true を返す
  bool receive(uint64_t now, uint8_t& value) {
    if (bytes_.empty() || now < bytes_.front().arrive_at) {
      return false;
    }
    value = bytes_.front().value;
    bytes_.pop_front();
    return true;
  }

private:
  struct Byte {
    uint64_t arrive_at;
    uint8_t value;
  };

  int byte_clocks_;
  uint64_t ready_at_ = 0;
  std::deque<Byte> bytes_;
};
