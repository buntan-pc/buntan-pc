// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 */
#include "fast_board.h"

#include <algorithm>

namespace {

constexpr int kMsClocks = kBoardClockHz / 1000;
constexpr int kUart1ByteClocks = kBoardClockHz / 115'200 * 10;
constexpr int kUartByteClocks = kBoardClockHz / 9600 * 10;
constexpr int kSpiByteClocks = kBoardClockHz / 100'000 * 8;
constexpr size_t kUart3RxQueueDepth = 4;

} // namespace

FastBoard::FastBoard(const std::string& pmem_hex, const std::string& dmem_hex,
                     const std::string& sd_image)
  : uart3_tx(kUartByteClocks), uart3_rx(kUartByteClocks), sd_(sd_image) {
  const auto pmem = read_hex(pmem_hex, kPmemWords, 0x3ffff);
  std::copy(pmem.begin(), pmem.end(), pmem_.begin());
  const auto dmem = read_hex(dmem_hex, kDmemWords - kDmemGvarStart, 0xffff);
  std::copy(dmem.begin(), dmem.end(), dmem_.begin() + kDmemGvarStart);
}

// 時刻を先に進めてから、1 命令をまとめて実行する。
// したがって命令の実行中は、clock_ - 1 が最後のクロック（読み込みを行い、書き込みの結果が現れる）の時刻になる。
void FastBoard::step() {
  clock_ += Cpu::kClocksPerInsn;
  uint8_t value;
  if (uart3_rx.receive(clock_ - 1, value) && uart3_rx_queue_.size() < kUart3RxQueueDepth) {
    uart3_rx_queue_.push_back(value);
  }
  cpu_.step(*this);
}

bool FastBoard::irq(int phase) const {
  return timer_ie_ && timer_count_ > 0 &&
    clock_ - Cpu::kClocksPerInsn + phase >= timer_end_at_;
}

uint16_t FastBoard::read(uint16_t addr) {
  return addr < 0x100 ? read_io(addr) : dmem_[addr >> 1];
}

void FastBoard::write(uint16_t addr, uint16_t data, bool byte) {
  uint16_t& word = dmem_[addr >> 1];
  if (!byte) {
    word = data;
  } else if (addr & 1) {
    word = (data & 0xff00) | (word & 0x00ff);
  } else {
    word = (word & 0xff00) | (data & 0x00ff);
  }
  if (addr < 0x80) {
    write_io(addr, data);
  }
}

uint16_t FastBoard::read_io(uint16_t addr) {
  const uint64_t now = clock_ - 1;
  auto uart_flag = [](bool ready, bool ie, bool rx_full) {
    return ready << 2 | ie << 1 | rx_full;
  };

  switch (addr) {
  case 0x02: { // カウントダウンタイマ
    const uint64_t elapsed_ms = (now - timer_start_at_) / kMsClocks;
    return elapsed_ms < timer_count_ ? timer_count_ - elapsed_ms : 0;
  }
  case 0x04:
    return timer_ie_ << 1 | (timer_count_ > 0 && now >= timer_end_at_);
  case 0x08: return uart_flag(now >= uart1_ready_at_, uart1_ie_, false);
  case 0x20: return spi_rx_;
  case 0x22: return spi_cs_ << 1 | (now >= spi_ready_at_);
  case 0x2a: return 0b1010; // I2C：送信可能、ACK 無し
  case 0x2e: return uart_flag(now >= uart2_ready_at_, uart23_ie_, false);
  case 0x30: {
    if (uart3_rx_queue_.empty()) {
      return 0;
    }
    const uint8_t value = uart3_rx_queue_.front();
    uart3_rx_queue_.pop_front();
    return value;
  }
  case 0x32: return uart_flag(uart3_tx.ready(now), uart23_ie_, !uart3_rx_queue_.empty());
  case 0x80: case 0x81: return dmem_[addr >> 1] & 0x00ff; // LED
  case 0x82: case 0x83: return dmem_[addr >> 1] & 0x07ff; // GPIO、FASTIO。ボタンは押されていない。
  case 0x06: case 0x0a: case 0x10: case 0x12: case 0x14: case 0x18: case 0x1a: case 0x1c:
  case 0x1e: case 0x24: case 0x26: case 0x28: case 0x2c:
    return 0;
  }
  return addr < 0x80 ? dmem_[addr >> 1] : 0;
}

void FastBoard::write_io(uint16_t addr, uint16_t data) {
  const uint64_t now = clock_ - 1;
  auto start = [now](uint64_t& ready_at, int clocks) {
    if (now < ready_at) {
      return false; // 送信中の書き込みは無視される
    }
    ready_at = now + clocks;
    return true;
  };

  switch (addr) {
  case 0x02:
    timer_count_ = data;
    timer_start_at_ = now;
    timer_end_at_ = now + static_cast<uint64_t>(data) * kMsClocks;
    break;
  case 0x04: timer_ie_ = data >> 1 & 1; break;
  case 0x06: start(uart1_ready_at_, kUart1ByteClocks); break;
  case 0x08: uart1_ie_ = data >> 1 & 1; break;
  case 0x20: // 送受信の結果はすぐに求めるが、完了したことは所要時間の経過後に伝える
    if (start(spi_ready_at_, kSpiByteClocks)) {
      spi_rx_ = sd_.output();
      sd_.input(data);
    }
    break;
  case 0x22: {
    const bool cs = data >> 1 & 1;
    if (cs != spi_cs_) {
      spi_cs_ = cs;
      sd_.select(!cs);
    }
    break;
  }
  case 0x2c: start(uart2_ready_at_, kUartByteClocks); break;
  case 0x2e: uart23_ie_ = data >> 1 & 1; break;
  case 0x30: uart3_tx.send(now, data); break;
  }
}
