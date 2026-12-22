// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 *
 * sericon の RTL のうち、エミュレータでは動かさない部分の代替部品
 */

// 描画用クロック。描画回路は動かさないので停止させる。
module gowin_rpll_fclk(input clkin, output clkout, lock);
assign clkout = 1'b0;
assign lock = 1'b1;
endmodule

module CLKDIV#(
  parameter DIV_MODE = "5",
  parameter GSREN = "false"
) (
  input HCLKIN, RESETN, CALIB,
  output CLKOUT
);
assign CLKOUT = 1'b0;
endmodule

module OSER10#(
  parameter GSREN = "false",
  parameter LSREN = "true"
) (
  input D0, D1, D2, D3, D4, D5, D6, D7, D8, D9, FCLK, PCLK, RESET,
  output Q
);
assign Q = 1'b0;
endmodule

module ELVDS_OBUF(input I, output O, OB);
assign O = I;
assign OB = ~I;
endmodule

// USB 通信を省略するので 48MHz は不要。システムクロックをそのまま使う。
module gowin_rpll_usb(input clkin, output clkout, lock);
assign clkout = clkin;
assign lock = 1'b1;
endmodule

// USB 通信とキーボード認証を省略し、C++ が与えたレポートからキーを検出する。
module controller_usb_host
  import controller_usb::*;
#(
  parameter CLOCK_HZ = 48_000_000
) (
  input  clk, rst_n,
  output [5:0] status_led,
  inout  dp_raw, dm_raw,
  output [15:0] dbg,
  output [7:0] key_ascii,
  output key_req,
  input  skip_key_auth,
  output [7:0] challenge_char,
  output challenge_req,
  output KeyAuthState key_auth_state
);

// C++ から書き込む
logic [63:0] emu_key_report /* verilator public_flat_rw */;
logic emu_key_report_v /* verilator public_flat_rw */; // 1 クロック幅のパルス

controller_detect_key_press detect_key_press(
  .clk(clk),
  .rst_n(rst_n),
  .key_report(emu_key_report),
  .key_report_v(emu_key_report_v),
  .start(emu_key_report_v),
  .done(),
  .key_ascii(key_ascii),
  .key_ascii_req(key_req)
);

assign status_led = 6'd0;
assign dbg = 16'd0;
assign challenge_char = 8'd0;
assign challenge_req = 1'b0;
assign key_auth_state = KeyAuthState_Authorized;

endmodule
