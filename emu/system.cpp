// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 */
#include "system.h"

#include "board.h"
#include "fast_board.h"

namespace {

static_assert(kBoardClockHz == Sericon::kClockHz);
constexpr int kMsClocks = kBoardClockHz / 1000;

class RtlSystem : public System {
public:
  RtlSystem(const std::string& pmem_hex, const std::string& dmem_hex, const std::string& sd_image)
    : board_(pmem_hex, dmem_hex, sd_image) {}

  void run_1ms() override {
    for (int i = 0; i < kMsClocks; ++i) {
      const bool to_sericon = board_.uart3_tx();
      const bool to_board = sericon_.uart_tx();
      board_.tick(to_board);
      sericon_.tick(to_sericon);
    }
  }

  void key_report(uint64_t report) override { sericon_.key_report(report); }
  Screen screen() const override { return sericon_.screen(); }

private:
  RtlBoard board_;
  Sericon sericon_;
};

class FastSystem : public System {
public:
  FastSystem(const std::string& pmem_hex, const std::string& dmem_hex, const std::string& sd_image)
    : board_(pmem_hex, dmem_hex, sd_image) {}

  void run_1ms() override {
    run_until_ += kMsClocks;
    while (board_.clock() < run_until_) {
      board_.step();
      uint8_t value;
      if (board_.uart3_tx.receive(board_.clock(), value)) {
        sericon_.receive_byte(value);
      }
    }
  }

  void key_report(uint64_t report) override {
    for (uint8_t value : sericon_.key_report_to_bytes(report)) {
      board_.uart3_rx.send(board_.clock(), value);
    }
  }

  Screen screen() const override { return sericon_.screen(); }

private:
  FastBoard board_;
  Sericon sericon_;
  uint64_t run_until_ = 0;
};

} // namespace

std::unique_ptr<System> make_rtl_system(
  const std::string& pmem_hex, const std::string& dmem_hex, const std::string& sd_image) {
  return std::make_unique<RtlSystem>(pmem_hex, dmem_hex, sd_image);
}

std::unique_ptr<System> make_fast_system(
  const std::string& pmem_hex, const std::string& dmem_hex, const std::string& sd_image) {
  return std::make_unique<FastSystem>(pmem_hex, dmem_hex, sd_image);
}
