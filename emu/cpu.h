// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 *
 * cpu/cpu.sv を C++ で置き換えた高速版 CPU
 */
#pragma once

#include <array>
#include <cstdint>

// cpu/stack.sv に対応する。溢れた値は捨てられ、空になった段は 0 になる。
class CpuStack {
public:
  static constexpr int kDepth = 16;

  uint16_t& operator[](int i) { return data_[(top_ + i) % kDepth]; }
  void push(uint16_t value) {
    top_ = (top_ + kDepth - 1) % kDepth;
    data_[top_] = value;
  }
  uint16_t pop() {
    const uint16_t value = data_[top_];
    data_[top_] = 0;
    top_ = (top_ + 1) % kDepth;
    return value;
  }

private:
  std::array<uint16_t, kDepth> data_{};
  unsigned top_ = 0;
};

// 1 命令ずつ実行する。どの命令も 4 クロックかかる。
//
//   フェーズ  0: フェッチ  1: デコード  2: 実行（書き込み）  3: データメモリ読み込み
//
// step() に渡す Bus は次の関数を持つ。アドレスは 14 ビットで、データは RTL の信号と同じ形式
// （アドレスが奇数なら、読み書きする 1 バイトは上位 8 ビットにある）。
//
//   uint32_t fetch(uint16_t addr)
//   uint16_t read(uint16_t addr)
//   void write(uint16_t addr, uint16_t data, bool byte)
//   void write_pmem_high(uint16_t data)
//   void write_pmem_low(uint16_t addr, uint16_t data)
//   bool irq(int phase)   フェーズ phase（上記の 0～3）での割り込み信号
class Cpu {
public:
  static constexpr int kClocksPerInsn = 4;
  static constexpr uint16_t kAddrMask = 0x3fff;

  uint16_t fp = 0x4000, gp = 0x0100, ip = 0, isr = 0, fpmin = 0x4000;
  bool ien = true;
  CpuStack stack, cstack;

  template <class Bus>
  void step(Bus& bus) {
    // 割り込み信号の立ち上がりを検出する。書き込み命令は、最後のクロックの信号に影響する。
    const bool irq_before = ien && bus.irq(2);
    if (irq_before && !irq_prev_) {
      irq_pend_ = true;
    }

    if (irq_do_) { // 命令の代わりに割り込み処理を行う
      cstack.push(ip);
      ip = isr;
      ien = false;
    } else {
      const uint32_t insn = bus.fetch(ip & kAddrMask);
      ++ip;
      execute(insn, bus);
    }

    const bool irq_after = ien && bus.irq(3);
    irq_do_ = irq_pend_;
    irq_pend_ = irq_after && !irq_before; // 次の次の命令の前に割り込む
    irq_prev_ = irq_after;
  }

private:
  bool irq_prev_ = false, irq_pend_ = false, irq_do_ = false;

  // cpu/alu.sv に対応する
  static uint16_t alu(uint16_t a, uint16_t b, int sel) {
    const int16_t sa = a, sb = b;
    switch (sel) {
    case 0x00: case 0x01: case 0x02: case 0x03: return a + sel;
    case 0x04: return ~a;
    case 0x05: return a ^ 0x8000;
    case 0x06: return a | (a & 0x80 ? 0xff00 : 0);
    case 0x07: return a - 1;
    case 0x08: case 0x09: case 0x0a: case 0x0b:
    case 0x0c: case 0x0d: case 0x0e: case 0x0f: return b;
    case 0x10: return b & a;
    case 0x11: return b | a;
    case 0x12: case 0x13: return b ^ a;
    case 0x14: return a < 16 ? b >> a : 0;
    case 0x15: return sb >> (a < 16 ? a : 15);
    case 0x16: return a < 16 ? b << a : 0;
    case 0x20: return b + a;
    case 0x21: return b - a;
    case 0x22: return static_cast<uint32_t>(b) * a;
    case 0x28: return b == a;
    case 0x29: return b != a;
    case 0x2a: return sb < sa;
    case 0x2b: return sb <= sa;
    case 0x2c: return b < a;
    case 0x2d: return b <= a;
    }
    if (sel >= 0x30) { // ADDZ, ADDNZ
      return (a & 1) == (sel & 1) ? b + a : a;
    }
    return 0;
  }

  void load_fp(uint16_t value) {
    fp = value;
    if (fp < fpmin) {
      fpmin = fp;
    }
  }

  template <class Bus>
  void load(Bus& bus, uint16_t addr, bool byte) {
    const uint16_t data = bus.read(addr & kAddrMask);
    stack.push(!byte ? data : addr & 1 ? data >> 8 : data & 0xff);
  }

  template <class Bus>
  void store(Bus& bus, uint16_t addr, uint16_t data, bool byte) {
    bus.write(addr & kAddrMask, addr & 1 ? data << 8 : data, byte);
  }

  // cpu/decoder.sv に対応する。未定義の命令も RTL と同じ動作をする。
  template <class Bus>
  void execute(uint32_t insn, Bus& bus) {
    if (insn >> 16 == 3) { // PUSH uimm16
      stack.push(insn);
      return;
    }
    const uint16_t imm12 = insn & 0xfff;
    const uint16_t simm12 = imm12 | (insn & 0x800 ? 0xf000 : 0);
    const uint16_t bases[] = {0, fp, gp, ip};
    const uint16_t base = bases[insn >> 12 & 3];

    switch (insn >> 12) {
    case 0x00: case 0x01: case 0x02: case 0x03: // CALL simm14
      cstack.push(ip);
      // RTL はビット 13 ではなく 11 で符号拡張する。影響は IP の上位 2 ビットだけで、アドレスは変わらない。
      ip += (insn & 0x3fff) | (insn & 0x800 ? 0xc000 : 0);
      return;
    case 0x04: // JMP simm12
      ip += simm12;
      return;
    case 0x05: // ADD FP,simm12
      load_fp(fp + simm12);
      return;
    case 0x06: // JZ simm12
      if (!(stack.pop() & 1)) {
        ip += simm12;
      }
      return;
    case 0x08: case 0x09: case 0x0a: case 0x0b: // LD1 X+uimm12
      load(bus, base + imm12, true);
      return;
    case 0x0c: case 0x0d: case 0x0e: case 0x0f: // ST1 X+uimm12
      store(bus, base + imm12, stack.pop(), true);
      return;
    case 0x10: case 0x11: case 0x12: case 0x13:
      if (insn & 1) { // ST X+uimm12
        store(bus, base + (imm12 & 0xffe), stack.pop(), false);
      } else { // LD X+uimm12
        load(bus, base + imm12, false);
      }
      return;
    case 0x14: // PUSH 0+uimm12（RTL は 0 ではなく stack[0] に加算する）
      stack.push(stack[0] + imm12);
      return;
    case 0x15: case 0x16: case 0x17: // PUSH X+uimm12
      stack.push(base + imm12);
      return;
    case 0x1c: case 0x1d: case 0x1e: case 0x1f:
      if (insn & 0x800) {
        execute_special(insn, bus);
      } else {
        execute_stack(insn);
      }
      return;
    }
  }

  // stack だけを使う演算系命令
  void execute_stack(uint32_t insn) {
    const uint16_t result = alu(stack[0], stack[1], insn & 0x3f);
    if (insn & 0x40) {
      stack.pop();
      stack[0] = result;
    } else if (insn & 0x80) {
      stack.push(result);
    } else {
      stack[0] = result;
    }
  }

  // その他の即値無し命令
  template <class Bus>
  void execute_special(uint32_t insn, Bus& bus) {
    if (insn & 0x10) {
      if (insn & 0x02) { // IRET
        ip = cstack.pop();
        ien = true;
      } else { // INT
        cstack.push(ip);
        ip = isr;
      }
      return;
    }
    if (insn & 0x20) {
      switch (insn & 7) {
      case 0: load_fp(stack.pop()); return;   // POP FP
      case 1: gp = stack.pop(); return;       // POP GP
      case 2: isr = stack.pop(); return;      // POP ISR
      case 4: case 5: {                       // SPHA, SPLA
        const uint16_t addr = stack.pop();
        if (insn & 1) {
          bus.write_pmem_low(addr & kAddrMask, stack[0]);
        } else {
          bus.write_pmem_high(stack[0]);
        }
        stack[0] = addr;
        return;
      }
      }
      return;
    }
    switch (insn & 0xf) {
    case 0x0: ip = cstack.pop(); return;      // RET
    case 0x1:                                 // CALL
      cstack.push(ip);
      ip = stack.pop();
      return;
    case 0x2: load_fp(cstack.pop()); return;  // CPOP FP
    case 0x3: cstack.push(ip); return;        // CPUSH FP（RTL は FP ではなく IP をプッシュする）
    case 0x4:                                 // RDSR
      stack[0] = stack[0] == 0 ? fpmin : 0;
      return;
    case 0x5: stack.pop(); return;            // WRSR（書き込めるレジスタは無い）
    case 0x6:                                 // RSTSR
      if (stack.pop() == 0) {
        fpmin = fp;
      }
      return;
    case 0x8: case 0xa:                       // LDD
    case 0x9: case 0xb:                       // LDD1
      load(bus, stack.pop(), insn & 1);
      return;
    case 0xc: case 0xd:                       // STA, STA1
    case 0xe: case 0xf: {                     // STD, STD1
      const uint16_t addr = stack.pop();
      store(bus, addr, stack[0], insn & 1);
      if (!(insn & 2)) {
        stack[0] = addr;
      }
      return;
    }
    }
  }
};
