// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 */
#pragma once

#include "board.h"

#include <cstdint>
#include <vector>

// 圧電スピーカ。信号（0 か 1）を一定間隔でサンプリングし、PCM の波形にする。
class Speaker {
public:
  // サンプリング周波数。
  // 20 kHz までの音を表せ、かつ 1 サンプルの期間が整数になる値を選ぶ。
  // （27 MHz / 45 kHz = 600 クロック）
  static constexpr int kSampleRate = 45'000;

  // 振幅。信号が 1 のときの値。0 のときは 0。最大は 32767。
  // 手元の実験でイヤホンでもうるさくない音量に調整してある。
  static constexpr int kAmplitude = 6000;

  // 時刻 now（クロック）での信号を与える。サンプリングの間隔より十分に短い間隔で呼ぶこと。
  void update(uint64_t now, bool level) {
    if (now >= next_sample_at_) {
      samples_.push_back(level ? kAmplitude : 0);
      next_sample_at_ += kSampleClocks;
    }
  }

  const std::vector<int16_t>& samples() const { return samples_; }
  void clear() { samples_.clear(); }

private:
  static constexpr int kSampleClocks = kBoardClockHz / kSampleRate;

  std::vector<int16_t> samples_;
  uint64_t next_sample_at_ = 0;
};
