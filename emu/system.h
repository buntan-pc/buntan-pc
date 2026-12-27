// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 */
#pragma once

#include "sericon.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// BuntanPC Board と sericon を UART でつないだ、システム全体
class System {
public:
  virtual ~System() = default;

  // 実機の時間で 1 ミリ秒分動かす
  virtual void run_1ms() = 0;

  // USB キーボードのレポートを sericon に与える
  virtual void key_report(uint64_t report) = 0;

  virtual Screen screen() const = 0;

  // 直前の run_1ms() の間に圧電スピーカが鳴らした波形（Speaker::kSampleRate）
  virtual const std::vector<int16_t>& sound() const = 0;
};

// RTL 忠実版：MCU と sericon の RTL を 1 クロックずつ動かし、UART の信号で接続する。
std::unique_ptr<System> make_rtl_system(
  const std::string& pmem_hex, const std::string& dmem_hex, const std::string& sd_image);

// C++ 高速版：MCU は C++ の実装を使い、sericon の RTL は必要なときだけ動かす。UART はバイト単位で接続する。
std::unique_ptr<System> make_fast_system(
  const std::string& pmem_hex, const std::string& dmem_hex, const std::string& sd_image);
