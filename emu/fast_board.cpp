// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 */
#include "fast_board.h"

#include <algorithm>

namespace {

constexpr int kMsClocks = Board::kClockHz / 1000;
constexpr int kUart1ByteClocks = Board::kClockHz / 115'200 * 10;
constexpr int kUartBitClocks = Board::kClockHz / 9600;
constexpr int kUartByteClocks = kUartBitClocks * 10;
constexpr int kSpiByteClocks = Board::kClockHz / 100'000 * 8;
constexpr size_t kUart3RxQueueDepth = 4;

} // namespace

FastBoard::FastBoard(const std::string& pmem_hex, const std::string& dmem_hex,
                     const std::string& sd_image)
  : sd_(sd_image) {
  const auto pmem = read_hex(pmem_hex, kPmemWords);
  std::copy(pmem.begin(), pmem.end(), pmem_.begin());
  const auto dmem = read_hex(dmem_hex, kDmemWords - kDmemGvarStart);
  std::copy(dmem.begin(), dmem.end(), dmem_.begin() + kDmemGvarStart);
}

// 命令の最後のクロックで、1 命令をまとめて実行する。
// したがって命令の実行中は、clock_ - 1 が最後のクロック（読み込みを行い、書き込みの結果が現れる）の時刻になる。
void FastBoard::tick(bool uart3_rx) {
  receive_uart3(uart3_rx);
  ++clock_;
  if (clock_ % Cpu::kClocksPerInsn == 0) {
    cpu_.step(*this);
  }
}

bool FastBoard::uart3_tx() const {
  if (clock_ >= uart3_ready_at_) {
    return true;
  }
  return uart3_tx_frame_ >> ((clock_ - uart3_tx_start_at_) / kUartBitClocks) & 1;
}

// UART の信号（ビット単位）から、各ビットの中央の値を取り出す
void FastBoard::receive_uart3(bool rx) {
  if (uart3_rx_bit_ < 0) {
    if (!rx) { // スタートビット
      uart3_rx_bit_ = 0;
      uart3_rx_sample_at_ = clock_ + kUartBitClocks * 3 / 2;
    }
    return;
  }

  if (clock_ < uart3_rx_sample_at_) {
    return;
  }

  uart3_rx_sample_at_ += kUartBitClocks;
  if (uart3_rx_bit_ < 8) {
    uart3_rx_shift_ = uart3_rx_shift_ >> 1 | rx << 7;
    ++uart3_rx_bit_;
  } else { // ストップビット
    if (uart3_rx_queue_.size() < kUart3RxQueueDepth) {
      uart3_rx_queue_.push_back(uart3_rx_shift_);
    }
    uart3_rx_bit_ = -1;
  }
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
  auto uart_flag = [now](uint64_t ready_at, bool ie, bool rx_full) {
    return (now >= ready_at) << 2 | ie << 1 | rx_full;
  };

  switch (addr) {
  case 0x02: { // カウントダウンタイマ
    const uint64_t elapsed_ms = (now - timer_start_at_) / kMsClocks;
    return elapsed_ms < timer_count_ ? timer_count_ - elapsed_ms : 0;
  }
  case 0x04:
    return timer_ie_ << 1 | (timer_count_ > 0 && now >= timer_end_at_);
  case 0x08: return uart_flag(uart1_ready_at_, uart1_ie_, false);
  case 0x20: return spi_rx_;
  case 0x22: return spi_cs_ << 1 | (now >= spi_ready_at_);
  case 0x2a: return 0b1010; // I2C：送信可能、ACK 無し
  case 0x2e: return uart_flag(uart2_ready_at_, uart23_ie_, false);
  case 0x30: {
    if (uart3_rx_queue_.empty()) {
      return 0;
    }
    const uint8_t value = uart3_rx_queue_.front();
    uart3_rx_queue_.pop_front();
    return value;
  }
  case 0x32: return uart_flag(uart3_ready_at_, uart23_ie_, !uart3_rx_queue_.empty());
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
  case 0x30:
    if (start(uart3_ready_at_, kUartByteClocks)) {
      uart3_tx_start_at_ = now;
      uart3_tx_frame_ = (data & 0xff) << 1 | 0x200;
    }
    break;
  }
}
