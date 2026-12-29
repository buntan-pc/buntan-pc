/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Kota UCHIDA
 *
 * 電子ピアノ
 */

#include "mmio.h"
#include "delay.h"
#include "syscall.h"
#include "printf.h"

//play_beep(10, 1000); // 33kHz
//play_beep(20, 1000); // 17.5kHz
//play_beep(30, 1000); // 12kHz
//play_beep(100, 150); // 3.7kHz
//play_beep(1000,  1000); // 374Hz
void play_beep(int high_factor, int duration_ms) {
  timer_cnt = duration_ms;
  while (timer_cnt > 0) {
    gpio |= 0x40; // bit 6 = beep speaker
    for (int i = 0; i < high_factor; i++);
    gpio &= 0xBF;
    for (int i = 0; i < high_factor; i++);
  }
}

int buntan_main(int *info) {
  init_syscall(info);

  int c;
  while (c = sys_getc()) {
    if (c == 0x18 /* CAN */) {
      break;
    }

    buntan_printf("c=%X\n", c);
  }

  return 0;
}
