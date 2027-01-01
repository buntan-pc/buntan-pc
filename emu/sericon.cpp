// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 */
#include "sericon.h"

#include "Vsericon.h"
#include "Vsericon___024root.h"
#include "verilated.h"

#include <cstdio>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string_view>

// Verilator の警告表示を置き換える（VL_USER_WARN で有効化）。
// フォントは使わず、データメモリの初期値は board.cpp が書き込むので、
// これらのファイルを読み込めないという警告は無視する。
void vl_warn(const char* filename, int linenum, const char*, const char* msg) {
  const std::string_view name(filename ? filename : "");
  if (name == "../hankaku.hex" || name == "./ipl.dmem_lo.hex" || name == "./ipl.dmem_hi.hex") {
    return;
  }
  std::fprintf(stderr, "%%Warning: %s:%d: %s\n", filename ? filename : "", linenum, msg);
}

namespace {

// 1 バイトの受信や 1 回のキー入力の処理に十分なクロック数。
// 最長は、押していた 6 キーが別の 6 キーに入れ替わるときの約 280 クロック。
constexpr int kEventClocks = 512;

// ScreenMemory はリングバッファなので、画面上の行をメモリ上の行に変換する。
// 計算式は scrn_mem.veryl の mem_line_dvi と同じ。
int memory_line(int line, int bottom_line) {
  const int last = Screen::kLines - 1;
  return bottom_line + (line < last - bottom_line ? line + 1 : line - last);
}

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

} // namespace

uint64_t parse_key(const std::string& s) {
  const size_t plus = s.find('+');
  if (plus == std::string::npos) {
    return static_cast<uint64_t>(parse_hex_byte(s)) << 16;
  }
  return static_cast<uint64_t>(parse_hex_byte(s.substr(plus + 1))) << 16
    | parse_hex_byte(s.substr(0, plus));
}

uint64_t parse_report(const std::string& s) {
  uint64_t report = 0;
  std::istringstream in(s);
  std::string byte;
  for (int i = 0; std::getline(in, byte, '+'); ++i) {
    if (i > 6) {
      throw std::runtime_error("too many keys: " + s);
    }
    report |= static_cast<uint64_t>(parse_hex_byte(byte)) << (i == 0 ? 0 : 8 * (i + 1));
  }
  return report;
}

std::string Screen::line_text(int line) const {
  std::string text;
  size_t length = 0;
  for (uint8_t cell : cells[line]) {
    const uint8_t c = cell & 0x7f; // フォントは 128 文字分しかない
    if (c == 0 || c == ' ') {
      text += ' ';
      continue;
    }
    if (c < 0x20 || c == 0x7f) {
      // U+2400 からの制御文字用記号
      text += "\xe2\x90";
      text += static_cast<char>(c == 0x7f ? 0xa1 : 0x80 + c);
    } else {
      text += static_cast<char>(c);
    }
    length = text.size();
  }
  text.resize(length);
  return text;
}

void Screen::print(std::ostream& out) const {
  for (int line = 0; line < kLines; ++line) {
    out << line_text(line) << "\n";
  }
  out << "cursor: " << cursor_line + 1 << ";" << cursor_column + 1
      << (cursor_visible ? "" : " (hidden)") << "\n";
}

Sericon::Sericon()
  : top_(std::make_unique<Vsericon>()) {
  top_->sys_clk = 0;
  top_->rst_n_raw = 1;
  top_->eval();
  top_->rst_n_raw = 0;
  top_->sw_n_raw = 1;
  for (int i = 0; i < 4; ++i) {
    tick(1);
  }
  top_->rst_n_raw = 1;
  for (int i = 0; i < 4; ++i) {
    tick(1);
  }
}

Sericon::~Sericon() {
  top_->final();
}

void Sericon::tick(bool uart_rx) {
  top_->uart3_rx = uart_rx;
  top_->uart3b_rx = 1;
  top_->sys_clk = 0;
  top_->eval();
  top_->sys_clk = 1;
  top_->eval();
}

bool Sericon::uart_tx() const {
  return top_->uart3_tx;
}

void Sericon::key_report(uint64_t report) {
  auto& r = *top_->rootp;
  r.controller_top__DOT__usb_inst__DOT__emu_key_report = report;
  r.controller_top__DOT__usb_inst__DOT__emu_key_report_v = 1;
  tick(1);
  r.controller_top__DOT__usb_inst__DOT__emu_key_report_v = 0;
}

void Sericon::receive_byte(uint8_t value) {
  auto& r = *top_->rootp;
  r.controller_top__DOT__uart3b__DOT__rx_data = value;
  r.controller_top__DOT__uart3b__DOT__rx_full = 1;
  for (int i = 0; i < kEventClocks; ++i) {
    tick(1);
  }
  if (r.controller_top__DOT__scrn_recv_state != 0) { // 0 = idle
    throw std::logic_error("sericon: kEventClocks is too small for a received byte");
  }
}

std::vector<uint8_t> Sericon::key_report_to_bytes(uint64_t report) {
  auto& r = *top_->rootp;
  std::vector<uint8_t> bytes;
  key_report(report);
  for (int i = 0; i < kEventClocks; ++i) {
    tick(1);
    if (r.controller_top__DOT__uart_wr) {
      bytes.push_back(r.controller_top__DOT__uart_tx_data);
    }
  }
  if (r.controller_top__DOT__usb_inst__DOT__detect_key_press__DOT__phase != 0) { // 0 = Init
    throw std::logic_error("sericon: kEventClocks is too small for a key report");
  }
  return bytes;
}

Screen Sericon::screen() const {
  const auto& r = *top_->rootp;
  const bool ext = r.controller_top__DOT__use_extscrn;
  const auto& mem = ext ? r.controller_top__DOT__scrn_ext__DOT__mem
                        : r.controller_top__DOT__scrn_main__DOT__mem;
  const int bottom_line = ext ? r.controller_top__DOT__scrn_ext__DOT__bottom_line
                              : r.controller_top__DOT__scrn_main__DOT__bottom_line;

  Screen s;
  for (int line = 0; line < Screen::kLines; ++line) {
    const int base = memory_line(line, bottom_line) * Screen::kColumns;
    for (int column = 0; column < Screen::kColumns; ++column) {
      s.cells[line][column] = mem[base + column];
    }
  }

  // ステータスラインは、標準バッファの最上段に重ねて表示される
  s.statusline = !ext && r.controller_top__DOT__statusline_is_active;
  if (s.statusline) {
    for (int column = 0; column < Screen::kColumns; ++column) {
      s.cells[0][column] = r.controller_top__DOT__scrn_status__DOT__mem[column];
    }
  }

  s.cursor_line = r.controller_top__DOT__scrn_wr_pos_line[ext];
  s.cursor_column = r.controller_top__DOT__scrn_wr_pos_offset[ext];
  s.cursor_visible = !ext; // 代替バッファではカーソルが描画されない
  s.color_fg = r.controller_top__DOT__color_fg;
  s.color_bg = r.controller_top__DOT__color_bg;
  return s;
}
