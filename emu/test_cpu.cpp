// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 *
 * 高速版 CPU（cpu.h）が cpu/cpu.sv と同じ動作をすることを、1 命令ごとに確認する。
 *
 * 両者に同じ状態を設定して 1 命令を実行し、実行後の状態とメモリアクセスを比べる。
 * IP と、割り込み要求の検出状態だけは設定せず、前の命令の結果を引き継ぐ。
 */
#include "cpu.h"

#include "Vcpu.h"
#include "Vcpu___024root.h"
#include "verilated.h"

#include <cstdint>
#include <cstdio>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace {

struct Access {
  bool ren = false, wen = false, byt = false, pmem_wenh = false, pmem_wenl = false;
  uint16_t addr = 0, data = 0;
};

struct TestBus {
  uint32_t insn;
  uint16_t rdata;
  bool irq_before, irq_after;
  Access access;

  uint32_t fetch(uint16_t) { return insn; }
  uint16_t read(uint16_t addr) {
    access.ren = true;
    access.addr = addr;
    return rdata;
  }
  void write(uint16_t addr, uint16_t data, bool byte) {
    access.wen = true;
    access.addr = addr;
    access.data = data;
    access.byt = byte;
  }
  void write_pmem_high(uint16_t data) {
    access.pmem_wenh = true;
    access.data = data;
  }
  void write_pmem_low(uint16_t addr, uint16_t data) {
    access.pmem_wenl = true;
    access.addr = addr;
    access.data = data;
  }
  bool irq(int phase) { return phase == 3 ? irq_after : irq_before; }
};

class RtlCpu {
public:
  RtlCpu() {
    top_.clk = 0;
    top_.rst = 0;
    top_.eval();
    top_.rst = 1;
    top_.eval();
    top_.rst = 0;
    tick(); // リセット直後は最後のクロックなので、命令の先頭まで進める
  }
  ~RtlCpu() { top_.final(); }

  Vcpu___024root& regs() { return *top_.rootp; }

  Access step(const TestBus& in) {
    Access access;

    // Fetch
    top_.irq = in.irq_before;
    top_.pmem_rdata = in.insn;
    tick();

    // Decode
    top_.pmem_rdata = 0;
    tick();

    // Exec：書き込みの内容と、アドレスを記録する
    access.wen = top_.dmem_wen;
    access.pmem_wenh = top_.pmem_wenh;
    access.pmem_wenl = top_.pmem_wenl;
    const uint16_t addr = top_.dmem_addr; // pmem_addr も同じ値
    if (access.wen) {
      access.data = top_.dmem_wdata;
      access.byt = top_.dmem_byt;
    } else if (access.pmem_wenh || access.pmem_wenl) {
      access.data = top_.pmem_wdata;
    }
    tick();

    // RdMem：フェーズ 2 のアドレスに対するデータを与える
    top_.irq = in.irq_after;
    top_.dmem_rdata = in.rdata;
    top_.eval();
    access.ren = top_.dmem_ren;
    tick();

    // アドレスは、使われる場合だけ比較の対象にする
    if (access.ren || access.wen || access.pmem_wenl) {
      access.addr = addr;
    }
    return access;
  }

private:
  Vcpu top_;

  void tick() {
    top_.clk = 0;
    top_.eval();
    top_.clk = 1;
    top_.eval();
  }
};

// 比較する値の一覧。どちらの CPU からも同じ順序で作る。
using Values = std::vector<uint16_t>;

std::string value_name(size_t i) {
  static const char* const kNames[] = {
    "fp", "gp", "ip", "isr", "fpmin", "ien",
    "ren", "wen", "byt", "pmem_wenh", "pmem_wenl", "addr", "data"};
  constexpr size_t kNumNames = std::size(kNames);
  if (i < kNumNames) {
    return kNames[i];
  }
  i -= kNumNames;
  return (i < CpuStack::kDepth ? "stack[" : "cstack[") + std::to_string(i % CpuStack::kDepth) + "]";
}

Values make_values(uint16_t fp, uint16_t gp, uint16_t ip, uint16_t isr, uint16_t fpmin, bool ien,
                   const Access& a) {
  return {fp, gp, ip, isr, fpmin, ien,
          a.ren, a.wen, a.byt, a.pmem_wenh, a.pmem_wenl, a.addr, a.data};
}

class Tester {
public:
  // 一致しなければ false を返す
  bool run(uint32_t insn, bool irq_before, bool irq_after) {
    set_random_state();
    const Values before = cpu_values({});
    TestBus bus{insn, random_value(), irq_before, irq_after, {}};
    const Values expected = rtl_values(rtl_.step(bus));
    cpu_.step(bus);
    const Values actual = cpu_values(bus.access);
    if (expected == actual) {
      return true;
    }
    std::printf("mismatch: insn=%05x irq=%d,%d rdata=%04x\n", insn, irq_before, irq_after, bus.rdata);
    std::printf("%-10s before  RTL   C++\n", "");
    for (size_t i = 0; i < expected.size(); ++i) {
      std::printf("%-10s  %04x   %04x  %04x%s\n", value_name(i).c_str(),
                  before[i], expected[i], actual[i], expected[i] == actual[i] ? "" : "  <--");
    }
    return false;
  }

  uint32_t random_bits() { return rng_(); }

private:
  std::mt19937 rng_;
  RtlCpu rtl_;
  Cpu cpu_;

  // シフト量や比較の結果が偏らないよう、小さい値と符号の境界も選ぶ
  uint16_t random_value() {
    const uint32_t r = rng_();
    const uint16_t value = r >> 16;
    switch (r & 3) {
    case 0: return value % 18;
    case 1: return 0x7fff + value % 3;
    default: return value;
    }
  }

  void set_random_state() {
    auto& r = rtl_.regs();
    r.cpu__DOT__fp = cpu_.fp = random_value();
    r.cpu__DOT__gp = cpu_.gp = random_value();
    r.cpu__DOT__isr = cpu_.isr = random_value();
    r.cpu__DOT__fpmin = cpu_.fpmin = random_value();
    r.cpu__DOT__ien = cpu_.ien = rng_() & 1;
    for (int i = 0; i < CpuStack::kDepth; ++i) {
      r.cpu__DOT__stack__DOT__data[i] = cpu_.stack[i] = random_value();
      r.cpu__DOT__cstack__DOT__data[i] = cpu_.cstack[i] = random_value();
    }
    cpu_.ip = r.cpu__DOT__ip;
  }

  Values rtl_values(const Access& access) {
    auto& r = rtl_.regs();
    Values v = make_values(r.cpu__DOT__fp, r.cpu__DOT__gp, r.cpu__DOT__ip, r.cpu__DOT__isr,
                           r.cpu__DOT__fpmin, r.cpu__DOT__ien, access);
    for (int i = 0; i < CpuStack::kDepth; ++i) {
      v.push_back(r.cpu__DOT__stack__DOT__data[i]);
    }
    for (int i = 0; i < CpuStack::kDepth; ++i) {
      v.push_back(r.cpu__DOT__cstack__DOT__data[i]);
    }
    return v;
  }

  Values cpu_values(const Access& access) {
    Values v = make_values(cpu_.fp, cpu_.gp, cpu_.ip, cpu_.isr, cpu_.fpmin, cpu_.ien, access);
    for (int i = 0; i < CpuStack::kDepth; ++i) {
      v.push_back(cpu_.stack[i]);
    }
    for (int i = 0; i < CpuStack::kDepth; ++i) {
      v.push_back(cpu_.cstack[i]);
    }
    return v;
  }
};

} // namespace

int main() {
  Tester tester;

  // 即値無し命令は状態だけで結果が決まるので、状態を変えて何度も実行する
  for (int i = 0; i < 100; ++i) {
    for (uint32_t insn = 0x1c000; insn < 0x1c900; ++insn) {
      if (!tester.run(insn, false, false)) {
        return 1;
      }
    }
  }
  // 全ての命令コード（未定義の命令を含む）
  for (uint32_t insn = 0; insn < 1 << 18; ++insn) {
    if (!tester.run(insn, false, false)) {
      return 1;
    }
  }
  // 割り込み。要求が変化する時期と、割り込み許可を変える命令との組み合わせを確認する。
  for (int i = 0; i < 100'000; ++i) {
    const uint32_t r = tester.random_bits();
    const uint32_t insn = r & 4 ? 0x1c812 /* IRET */ : 0x1c000 /* NOP */;
    if (!tester.run(insn, r & 1, r & 2)) {
      return 1;
    }
  }
  std::puts("test_cpu: OK");
  return 0;
}
