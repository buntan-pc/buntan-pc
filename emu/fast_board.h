// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 */
#pragma once

#include "board.h"
#include "cpu.h"
#include "sdcard.h"
#include "uart_line.h"

#include <array>
#include <cstdint>
#include <deque>
#include <string>

// MCU（cpu/mcu_rev2.sv）を C++ で置き換えた高速版
//
// 何も接続されていない周辺機能のうち、UART1、UART2、I2C は送信だけでき、応答は無い。
// ADC とユーザーフラッシュは、常に 0 が読める。
class FastBoard {
public:
  FastBoard(const std::string& pmem_hex, const std::string& dmem_hex, const std::string& sd_image);

  // 1 命令を実行する
  void step();

  // 起動からのクロック数
  uint64_t clock() const { return clock_; }

  // 圧電スピーカの信号（GPIO の bit 6）
  bool beep() const { return dmem_[0x82 >> 1] >> 6 & 1; }

  // UART3 の送信（MCU から外へ）と受信。送受信が完了した時刻に、相手がバイトを受け取れるようになる。
  UartLine uart3_tx, uart3_rx;

private:
  // CPU から見たバス
  friend class Cpu;
  uint32_t fetch(uint16_t addr) { return pmem_[addr]; }
  uint16_t read(uint16_t addr);
  void write(uint16_t addr, uint16_t data, bool byte);
  void write_pmem_high(uint16_t data) { pmem_high_ = data & 3; }
  void write_pmem_low(uint16_t addr, uint16_t data) { pmem_[addr] = pmem_high_ << 16 | data; }
  bool irq(int phase) const;

  uint16_t read_io(uint16_t addr);
  void write_io(uint16_t addr, uint16_t data);

  Cpu cpu_;
  std::array<uint32_t, kPmemWords> pmem_{};
  std::array<uint16_t, kDmemWords> dmem_{};
  uint8_t pmem_high_ = 0;

  // 以下、_at_ は、その状態になる時刻（クロック）
  uint64_t clock_ = 0;

  uint64_t timer_start_at_ = 0, timer_end_at_ = 0;
  uint16_t timer_count_ = 0; // タイマに書かれた値
  bool timer_ie_ = false;

  // 送信中なら、_ready_at_ は未来の時刻になる
  uint64_t uart1_ready_at_ = 0, uart2_ready_at_ = 0, spi_ready_at_ = 0;
  bool uart1_ie_ = false, uart23_ie_ = false;

  std::deque<uint8_t> uart3_rx_queue_;

  SdCard sd_;
  bool spi_cs_ = true;
  uint8_t spi_rx_ = 0;
};
