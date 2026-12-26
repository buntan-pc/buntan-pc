// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 */
#pragma once

#include "board.h"
#include "cpu.h"
#include "sdcard.h"

#include <array>
#include <cstdint>
#include <deque>
#include <string>

// MCU（cpu/mcu_rev2.sv）を C++ で置き換えた高速版
//
// 何も接続されていない周辺機能のうち、UART1、UART2、I2C は送信だけでき、応答は無い。
// ADC とユーザーフラッシュは、常に 0 が読める。
class FastBoard : public Board {
public:
  FastBoard(const std::string& pmem_hex, const std::string& dmem_hex, const std::string& sd_image);

  void tick(bool uart3_rx) override;
  bool uart3_tx() const override;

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
  void receive_uart3(bool rx);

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
  uint64_t uart1_ready_at_ = 0, uart2_ready_at_ = 0, uart3_ready_at_ = 0, spi_ready_at_ = 0;
  bool uart1_ie_ = false, uart23_ie_ = false;

  uint64_t uart3_tx_start_at_ = 0;
  uint16_t uart3_tx_frame_ = 0; // スタートビットとストップビットを含む 10 ビット
  std::deque<uint8_t> uart3_rx_queue_;
  int uart3_rx_bit_ = -1; // 受信済みのビット数。受信中でなければ -1
  uint8_t uart3_rx_shift_ = 0;
  uint64_t uart3_rx_sample_at_ = 0;

  SdCard sd_;
  bool spi_cs_ = true;
  uint8_t spi_rx_ = 0;
};
