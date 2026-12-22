// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 *
 * BuntanPC Board Rev.2 の RTL のうち、エミュレータでは動かさない部分の代替部品
 */

// ADC 用クロック。ADC は動かさないので停止させる。
module Gowin_OSC(output oscout);
assign oscout = 1'b0;
endmodule

// ユーザーフラッシュ。使うソフトウェアが無いので、常に 0 が読めるだけとする。
module FLASH608K(
  input  [8:0] XADR,
  input  [5:0] YADR,
  input  XE, YE, SE, ERASE, PROG, NVSTR,
  input  [31:0] DIN,
  output [31:0] DOUT
);
assign DOUT = 32'd0;
endmodule
