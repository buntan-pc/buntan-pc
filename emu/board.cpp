// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 */
#include "board.h"

#include "Vboard.h"
#include "Vboard___024root.h"
#include "verilated.h"

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace {

constexpr size_t kPmemWords = 1 << 14;
constexpr size_t kDmemWords = 1 << 13;
constexpr size_t kDmemGvarStart = 0x100 / 2; // mcu_rev2.sv の DMEM_GVAR_START（ワード単位）

// 1 行に 1 ワードが書かれた HEX ファイルを読む
std::vector<uint32_t> read_hex(const std::string& path, size_t max_words) {
  std::ifstream file(path);
  if (!file) {
    throw std::runtime_error("cannot open: " + path);
  }
  std::vector<uint32_t> words;
  uint32_t word;
  while (file >> std::hex >> word) {
    words.push_back(word);
  }
  if (!file.eof()) {
    throw std::runtime_error("invalid hex file: " + path);
  }
  if (words.size() > max_words) {
    throw std::runtime_error("too large: " + path);
  }
  return words;
}

} // namespace

Board::Board(const std::string& pmem_hex, const std::string& dmem_hex, const std::string& sd_image)
  : top_(std::make_unique<Vboard>()), sd_(sd_image) {
  top_->sys_clk = 0;
  top_->rst_n_raw = 0;
  top_->sw_n_raw = 1;
  // 何も接続されていない入力
  top_->uart_rx = 1;
  top_->uart2_rx = 1;
  top_->uart3b_rx = 1;
  top_->tf_miso = 1;
  top_->scl = 1;
  top_->sda = 1;
  for (int i = 0; i < 4; ++i) {
    tick(1);
  }

  // RTL の initial 文が済んだ後、リセット中に書き込む
  auto& r = *top_->rootp;
  auto& pmem = r.main__DOT__mcu__DOT__pmem__DOT__mem;
  auto& dmem_lo = r.main__DOT__mcu__DOT__dmem__DOT__mem_lo;
  auto& dmem_hi = r.main__DOT__mcu__DOT__dmem__DOT__mem_hi;

  const auto pmem_words = read_hex(pmem_hex, kPmemWords);
  for (size_t i = 0; i < pmem_words.size(); ++i) {
    pmem[i] = pmem_words[i];
  }
  const auto dmem_words = read_hex(dmem_hex, kDmemWords - kDmemGvarStart);
  for (size_t i = 0; i < dmem_words.size(); ++i) {
    dmem_lo[kDmemGvarStart + i] = dmem_words[i] & 0xff;
    dmem_hi[kDmemGvarStart + i] = dmem_words[i] >> 8;
  }

  top_->rst_n_raw = 1;
}

Board::~Board() {
  top_->final();
}

void Board::tick(bool uart3_rx) {
  top_->uart3_rx = uart3_rx;
  top_->sys_clk = 0;
  top_->eval();
  top_->sys_clk = 1;
  top_->eval();
  connect_sd();
}

// SPI（モード 0、MSB ファースト）の信号と、SdCard のバイト単位の送受信を変換する
void Board::connect_sd() {
  if (top_->tf_cs != sd_cs_) {
    sd_cs_ = top_->tf_cs;
    sd_bit_ = 0;
    sd_.select(!sd_cs_);
  }
  if (top_->tf_sclk != sd_sclk_) {
    sd_sclk_ = top_->tf_sclk;
    if (sd_sclk_) {
      sd_shift_ = sd_shift_ << 1 | top_->tf_mosi;
    } else if (++sd_bit_ == 8) {
      sd_bit_ = 0;
      sd_.input(sd_shift_);
    }
  }
  top_->tf_miso = sd_cs_ || (sd_.output() >> (7 - sd_bit_) & 1);
}

bool Board::uart3_tx() const {
  return top_->uart3_tx;
}
