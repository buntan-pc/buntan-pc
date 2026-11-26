// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 */
#include "mmio.h"
#include "delay.h"

char *shift_map = " !\x22#$%&'()*+<=>?" // 0x20: !"#$%&'()*+,-./
                  "0!\x22#$%&'()*+<=>?" // 0x30:0123456789:;<=>?
                  "`ABCDEFGHIJKLMNO"    // 0x40:@ABCDEFGHIJKLMNO
                  "PQRSTUVWXYZ{|}~_"    // 0x50:PQRSTUVWXYZ[¥]^_
                  "`ABCDEFGHIJKLMNO"    // 0x60:`abcdefghijklmno
                  "PQRSTUVWXYZ{|}~\x7f";// 0x70:pqrstuvwxyz{|}~

int uart_getc() {
  while ((uart3_flag & 0x01) == 0);
  return uart3_data;
}

void uart_putc(char c) {
  while ((uart3_flag & 0x04) == 0);
  uart3_data = c;
}

void uart_puts(char *s) {
  while (*s) {
    uart_putc(*s++);
  }
}

void uart_cursor_at_col(int col) {
  uart_puts("\x1B["); // CSI
  if (col < 10) {
    uart_putc('1' + col);
  } else {
    uart_putc('1');
    uart_putc('0' + (col - 10));
  }
  uart_putc('G');
}

// カーソル上の文字を消す
void uart_del_char() {
  uart_puts("\x1B[X");
}

int getc(int wait) {
  while (1) {
    if ((uart3_flag & 0x01) != 0) {
      break;
    }
    if (!wait) {
      return -1;
    }
  }

  char c = uart_getc();
  if (c != 0x1b) {
    return c;
  } else { // escape sequence
    c = uart_getc();
    if (c != '[') {
      return c;
    } else { // CSI
      c = uart_getc();
      if ('A' <= c & c <= 'D') {
        return 0x1c + c - 'A';
      }
      return c;
    }
  }
}

void putc(unsigned int c) {
  if (c <= 0x7e) {
    uart_putc(c);
  } else if (c <= 0x7ff) {
    uart_putc(0xc0 | (c >> 6));
    uart_putc(0x80 | (c & 0x3f));
  } else {
    uart_putc(0xe0 | (c >> 12));
    uart_putc(0x80 | ((c >> 6) & 0x3f));
    uart_putc(0x80 | (c & 0x3f));
  }
}

void puts(char *s) {
  while (*s) {
    putc(*s++);
  }
}

void putsn(char *s, int n) {
  while (n-- > 0) {
    putc(*s++);
  }
}

void cursor_at_col(int col) {
  uart_cursor_at_col(col);
}

void del_char() {
  uart_del_char();
}

void assert_cs() {
  spi_ctl = 0;
}

void deassert_cs() {
  spi_ctl = 2;
}

void wait_spi_ready() {
  while ((spi_ctl & 1) == 0);
}

void send_spi(int v) {
  spi_dat = v;
  wait_spi_ready();
}

int recv_spi_16() {
  int v;
  send_spi(0xff);
  v = spi_dat << 8;
  send_spi(0xff);
  v = spi_dat | v;
  return v;
}

// SD の R1 レスポンスは最上位ビットが 0
//
// 戻り値
// >=0: SD からのレスポンス
// <0:  レスポンス受信がタイムアウト
int wait_sd_response() {
  int i;
  int resp = spi_dat;
  for (i = 0; i < 8; i++) {
    if ((resp & 0x80) == 0) {
      return resp;
    }
    send_spi(0xff);
    resp = spi_dat;
  }
  return -resp;
}

int wait_sd_r1() {
  int r1 = wait_sd_response();
  send_spi(0xff);
  return r1;
}

int wait_sd_r1_32(int *high, int *low) {
  int r1 = wait_sd_response();
  *high = recv_spi_16();
  *low = recv_spi_16();
  send_spi(0xff);
  return r1;
}

// 先頭 0 の数を返す
int int2hex(int val, char *s, int n) {
  int i;
  for (i = 0; i < n; i++) {
    int v = val & 0xf;
    val = val >> 4;
    if (v >= 10) {
      v += 'A' - 10;
    } else {
      v += '0';
    }
    s[n - 1 - i] = v;
  }
  for (i = 0; s[i] == '0'; ++i);
  return i;
}

/* 整数を長さ n の 10 進数文字列へ変換する。先頭の 0 は空白文字で埋められる。
 *
 * @param val 文字列へ変換する整数
 * @param s   文字列バッファ
 * @param n   s の文字数
 * @return 先頭の 0 の数。val=0 の場合は n-1 を返す。
 */
int int2dec(int val, char *s, int n) {
  int i;
  int dec_arr[6];
  int digit;
  dec_arr[0] = 1;
  for (i = 1; i < n; i++) {
    dec_arr[i] = dec_arr[i - 1] * 10;
  }

  for (i = 0; i < n; i++) {
    int dec = dec_arr[n - i - 1];
    int digit = 0;
    while (val >= dec) {
      val -= dec;
      digit++;
    }
    s[i] = digit + '0';
  }
  for (i = 0; i < n - 1 & s[i] == '0'; ++i) {
    s[i] = ' ';
  }
  return i;
}

#include "int2dec.h"

int buntan_printf(char *fmt, ...) {
  int len = 0;
  int c;
  char s[6];
  va_list ap;
  va_start(ap, fmt);

  while ((c = *fmt++) != 0) {
    if (c != '%' || (c = *fmt++) == '%') {
      putc(c);
      ++len;
      continue;
    }
    if (c == 'c') {
      s[0] = va_arg(ap, int);
      putsn(s, 1);
      ++len;
    } else if (c == 'd') {
      int nzero = int2dec(va_arg(ap, int), s, 5);
      int digit = 5 - nzero;
      putsn(s + nzero, digit);
      len += digit;
    } else if (c == 'X') {
      int nzero = int2hex(va_arg(ap, int), s, 4);
      int digit = 4 - nzero;
      putsn(s + nzero, digit);
      len += digit;
    }
  }
  return len;
}

void send_sd_cmd(char cmd, int arg_high, int arg_low, char crc) {
  send_spi(0x40 + cmd);
  send_spi(arg_high >> 8);
  send_spi(arg_high & 0xff);
  send_spi(arg_low >> 8);
  send_spi(arg_low & 0xff);
  send_spi(crc); // CRC-7 + stop bit
}

void show_sd_cmd_error(char cmd, int r1, char *msg) {
  char buf[3];
  int digit10 = 0;
  while (cmd >= 10) {
    digit10++;
    cmd -= 10;
  }

  puts("CMD");
  if (digit10 > 0) {
    putc('0' + digit10);
  }
  putc('0' + cmd);
  puts(" -> ");

  if (r1 < 0) {
    puts("timeout");
  } else {
    int2hex(r1, buf, 2);
    buf[2] = '\0';
    puts(buf);
  }
  putc('\n');

  puts(msg);
}

// return minus value on error
// bit 0: V2 (0: SDv1, 1: SDv2 or later)
// bit 1: CCS (Card Capacity Status)
int sd_init() {
  int i;
  int r1;
  int hi; // response high 16 bits
  int lo; // response low 16 bits
  int sdv; // 1 => SDSC, 2 => SDHC/SDXC or later

  deassert_cs(); // CS = 1
  for (i = 0; i < 10; i++) {
    send_spi(0xff);
  }

  assert_cs(); // CS = 0
  send_sd_cmd(0, 0, 0, 0x95); // CMD0
  r1 = wait_sd_r1();
  deassert_cs(); // CS = 1

  if (r1 != 0x01) { // 正常に Idle State にならなかった
    show_sd_cmd_error(0, r1, "FAILED");
    return -1;
  }

  assert_cs(); // CS = 0
  send_sd_cmd(8, 0x0000, 0x01aa, 0x87); // CMD8
  // CMD8 は CRC を正しくしないとエラーになる
  r1 = wait_sd_r1_32(&hi, &lo);
  deassert_cs(); // CS = 1
  if (r1 < 0) {
    show_sd_cmd_error(0, r1, "FAILED");
    return -1;
  } else if (r1 & 4) { // illegal command => SDSC か、あるいは SD ではない何か
    sdv = 1;
  } else if ((r1 & 0xfe) == 0) { // SDHC/SDXC or later
    sdv = 2;
  } else {
    show_sd_cmd_error(0, r1, "FAILED");
    return -1;
  }

  if (sdv >= 2) {
    if (r1 != 0x01) { // 正常に Idle State にならなかった
      show_sd_cmd_error(8, r1, "FAILED");
      return -1;
    }
    if (lo != 0x01aa) {
      show_sd_cmd_error(8, r1, "FAILED (01AA)");
      return -1;
    }
  }

  for (i = 0; i < 200; i++) {
    assert_cs(); // CS = 0
    send_sd_cmd(55, 0, 0, 0); // CMD55
    r1 = wait_sd_r1();
    deassert_cs(); // CS = 1

    if (r1 != 1) {
      show_sd_cmd_error(55, r1, "FAILED");
      return -1;
    }

    assert_cs(); // CS = 0
    hi = (sdv >= 2) << 14; // HCS=1 if sd version >= 2
    send_sd_cmd(41, hi, 0, 0);
    r1 = wait_sd_r1();
    deassert_cs(); // CS = 1
    if (r1 == 0x01) {        // In Idle State
      delay_ms(10);
      continue;
    } else if (r1 == 0x00) { // Idle State を抜けた
      break;
    } else {                 // その他の状態
      show_sd_cmd_error(41, r1, "FAILED");
      return -1;
    }
  }

  if (r1 != 0) {
    return -1;
  }

  assert_cs();
  send_sd_cmd(58, 0, 0, 0); // Read OCR
  r1 = wait_sd_r1_32(&hi, &lo);
  deassert_cs();

  int res;
  res = 0;
  if (sdv >= 2) {
    res = res | 0x0001;
  }
  if ((hi & 0xc000) == 0xc000) {
    res = res | 0x0002;
  }
  return res;
}

int sd_get_read_bl_len(int *csd) {
  return csd[2] & 0x000f; // [83:80]
}

int sd_get_capacity_mib_csdv1(unsigned int *csd) {
  int c_size;
  int c_size_mult;
  int read_bl_len;
  int shift;

  c_size = (csd[3] & 0x03ff) << 2;        // [73:64]
  c_size = c_size | (csd[4] >> 14); // [63:62]
  c_size_mult = (csd[4] & 3) << 1;                  // [49:48]
  c_size_mult = c_size_mult | (csd[5] >> 15); // [47]
  read_bl_len = sd_get_read_bl_len(csd);

  // memory capacity = (C_SIZE + 1) * 2^(C_SIZE_MULT + 2 + READ_BL_LEN)
  shift =
    20                  // 1MiB == 2^20
    - read_bl_len       // ブロック数（の指数）
    - (c_size_mult + 2);// 計数（の指数）
  // read_bl_len == 10
  // c_size_mult == 7
  // shift == 1
  // c_size == 0x0f02 == 3842
  //
  // BLOCK_LEN = 1024
  // MULT = 512
  // BLOCKNR = 3843 * MULT = 1921.5 KiB
  // cap = BLOCKNR * BLOCK_LEN = 1921.5 MiB

  if (shift >= 0) {
    return (c_size + 1) >> shift;
  } else {
    return (c_size + 1) << -shift;
  }
}

int sd_get_capacity_mib_csdv2(unsigned int *csd) {
  unsigned int c_size_h;
  unsigned int c_size_l;
  int cap_mib;

  // C_SIZE: [69:48]
  // csd[0] = [127:112]
  // csd[3] = [79:64]
  // csd[4] = [63:48]
  c_size_h = (csd[3] & 0x003f); // [69:64]
  c_size_l = csd[4];            // [63:48]

  cap_mib = c_size_l >> 1;
  cap_mib = cap_mib | (c_size_h << 15);
  return cap_mib;
}

// CSD レジスタを取得する
int sd_read_csd(unsigned int *csd) {
  int i;
  int r1;

  assert_cs();
  send_sd_cmd(9, 0, 0, 0); // CMD9 (SEND_CSD)
  r1 = wait_sd_r1();
  if (r1 != 0) {
    return -1;
  }

  while (spi_dat != 0xfe) { // Start Block トークンを探す
    send_spi(0xff);
  }
  for (i = 0; i < 9; i++) {
    csd[i] = recv_spi_16();
  }
  deassert_cs();
  return 0;
}

// MiB 単位の容量
int sd_get_capacity_mib(unsigned int *csd) {
  int csdv;

  csdv = csd[0] >> 14;
  if (csdv == 0) { // Ver.1
    return sd_get_capacity_mib_csdv1(csd);
  } else if (csdv >= 1) { // Ver.2 or Ver.3
    return sd_get_capacity_mib_csdv2(csd);
  }
  return -1;
}

int sd_set_block_len_512() {
  int r1;

  assert_cs(); // CS = 0
  send_sd_cmd(16, 0, 512, 0); // CMD16
  r1 = wait_sd_r1();
  deassert_cs(); // CS = 1
  if (r1 != 0) {
    show_sd_cmd_error(16, r1, "FAILED");
    return -1;
  }
  return 0;
}

int sd_ccs;

// buf へ 1 ブロック読み込み
int sd_read_block(unsigned char *buf, int block_addr) {
  int i;
  int r1;

  int addr_hi;
  int addr_lo;
  if (sd_ccs) {
    addr_lo = block_addr;
    addr_hi = 0;
  } else {
    // バイトアドレスに変換
    addr_lo = block_addr << 9;
    addr_hi = block_addr >> (16 - 9);
  }

  assert_cs();
  send_sd_cmd(17, addr_hi, addr_lo, 0); // CMD17 (READ_SINGLE_BLOCK)
  r1 = wait_sd_r1();
  if (r1 != 0) {
    show_sd_cmd_error(17, r1, "FAILED");
    deassert_cs();
    return -1;
  }

  while (spi_dat != 0xfe) { // Start Block トークンを探す
    send_spi(0xff);
  }
  for (i = 0; i < 512; i++) {
    send_spi(0xff);
    buf[i] = spi_dat;
  }
  deassert_cs();
  return 0;
}

// SD へ 1 ブロック書き込み
int sd_write_block(unsigned char *buf, int block_addr) {
  int i;
  int r1;

  int addr_hi;
  int addr_lo;
  if (sd_ccs) {
    addr_lo = block_addr;
    addr_hi = 0;
  } else {
    // バイトアドレスに変換
    addr_lo = block_addr << 9;
    addr_hi = block_addr >> (16 - 9);
  }

  assert_cs();
  send_sd_cmd(24, addr_hi, addr_lo, 0); // CMD24 (WRITE_BLOCK)
  r1 = wait_sd_r1();
  if (r1 != 0) {
    show_sd_cmd_error(24, r1, "FAILED");
    deassert_cs();
    return -1;
  }

  // 1 バイト以上空ける
  send_spi(0xff);

  // Start Block トークン
  send_spi(0xfe);

  // データ本体を送る
  for (i = 0; i < 512; i++) {
    send_spi(buf[i]);
  }

  // ダミーの CRC（2 バイト）
  send_spi(0x00);
  send_spi(0x00);

  // ステータスを受け取る
  send_spi(0xff);
  deassert_cs();

  int data_resp = spi_dat & 0x1f;
  if ((data_resp & 1) == 0) {
    show_sd_cmd_error(24, r1, "RESP INVALID");
    return -1;
  } else if (data_resp == 0x0b) {
    show_sd_cmd_error(24, r1, "CRC ERROR");
    return -1;
  } else if (data_resp == 0x0d) {
    show_sd_cmd_error(24, r1, "WRITE ERROR");
    return -1;
  } else if (data_resp == 0x05) {
    // ビジー状態が解除されるのを待つ
    assert_cs();
    send_spi(0xff);
    while (spi_dat == 0) {
      send_spi(0xff);
    }
    deassert_cs();
    return 0;
  }
  return 0;
}

int has_signature_55AA(unsigned char *block_buf) {
  return block_buf[510] == 0x55 & block_buf[511] == 0xAA;
}

int is_valid_PBR(unsigned char *block_buf) {
  return (block_buf[0] == 0xEB && block_buf[2] == 0x90)
      || (block_buf[0] == 0xE9);
}

unsigned int BPB_BytsPerSec;
unsigned int BPB_SecPerClus;
unsigned int BPB_ResvdSecCnt;
unsigned int BPB_NumFATs;
unsigned int BPB_RootEntCnt;
unsigned int BPB_FATSz16;
unsigned int RootEntSector;
unsigned int FirstDataSector;
unsigned int PartitionSector;

void set_bpb_values(unsigned char *block_buf) {
  BPB_BytsPerSec = block_buf[11] | (block_buf[12] << 8);
  BPB_SecPerClus = block_buf[13];
  BPB_ResvdSecCnt = block_buf[14] | (block_buf[15] << 8);
  BPB_NumFATs = block_buf[16];
  BPB_RootEntCnt = block_buf[17] | (block_buf[18] << 8);
  BPB_FATSz16 = block_buf[22] | (block_buf[23] << 8);
  FirstDataSector =
    PartitionSector
    + BPB_ResvdSecCnt
    + BPB_NumFATs*BPB_FATSz16
    + (BPB_RootEntCnt >> 4);
}

unsigned int clus_to_sec(unsigned int clus) {
  return FirstDataSector + (clus - 2)*BPB_SecPerClus;
}

int load_exe(unsigned int pmem_addr, unsigned int dmem_addr, unsigned int exe_lba) {
  int i;
  char buf[5];
  int *head = dmem_addr;
  char *block_buf = dmem_addr + 512;

  if (sd_read_block(head, exe_lba) < 0) {
    return -1;
  }
  int pmem_len = head[0]; // # of words
  int dmem_len = head[1]; // # of bytes

  int num_dmem_block = (dmem_len + 511) >> 9;
  int pmem_lba = exe_lba + num_dmem_block;

  int byte_index = 512;
  for (i = 0; i < pmem_len; ++i) { // insn[0]=0~2, insn[169]=507~509
    if (byte_index >= 510) { // のこり 3 バイト未満なので、次のブロックを読む
      char insn_buf0 = block_buf[510];
      char insn_buf1 = block_buf[511];
      if (sd_read_block(block_buf, pmem_lba++) < 0) {
        return -1;
      }
      if (byte_index == 512) {
        byte_index = 0;
      } else {
        if (byte_index == 510) {
          __builtin_write_pmem(pmem_addr, block_buf[0], insn_buf0 | (insn_buf1 << 8));
          byte_index = 1;
        } else { // byte_index == 511
          __builtin_write_pmem(pmem_addr, block_buf[1], insn_buf1 | (block_buf[0] << 8));
          byte_index = 2;
        }
        ++pmem_addr;
        //++i;
        continue;
      }
    }
    __builtin_write_pmem(pmem_addr, block_buf[byte_index+2],
                         (block_buf[byte_index+1] << 8) | block_buf[byte_index]);
    ++pmem_addr;
    byte_index += 3;
  }

  for (i = 1; i < num_dmem_block; ++i) {
    if (sd_read_block(block_buf, exe_lba + i) < 0) {
      return -1;
    }
    block_buf += 512;
  }

  return 0;
}

int strcmp(char *a, char *b) {
  while (1) {
    int v = *a - *b;
    if (v != 0 | *a == 0) {
      return v;
    }
    ++a;
    ++b;
  }
  return 0;
}

int strncmp(char *a, char *b, int n) {
  int i;
  for (i = 0; i < n; i++) {
    int v = a[i] - b[i];
    if (v != 0 | a[i] == 0) {
      return v;
    }
  }
  return 0;
}

int chartoi(char c) {
  if ('0' <= c & c <= '9') {
    return c - '0';
  }
  if (c >= 'a') {
    c -= 0x20;
  }
  if ('A' <= c & c <= 'F') {
    return c - 'A' + 10;
  }
  return -1;
}

int strtoi(char *s, char **endptr, int base) {
  int v = 0;
  int i;
  while (1) {
    i = chartoi(*s);
    if (i < 0 | i >= base) {
      break;
    }
    ++s;
    v = base*v + i;
  }
  *endptr = s;
  return v;
}

void strcpy(char *dst, char *src) {
  while (*src) {
    *dst++ = *src++;
  }
  *dst = 0;
}

int toupper(int c) {
  if ('a' <= c & c <= 'z') {
    return c - 0x20;
  } else {
    return c;
  }
}

int strlen(char *s) {
  int n = 0;
  while (*s++) {
    n++;
  }
  return n;
}

void memcpy_int(int *dst, int *src, int n) {
  while (n--) {
    *dst++ = *src++;
  }
}

/*
 * ルートディレクトリエントリを走査する。
 *
 * @param block_buf  作業用バッファ（セクタサイズ以上のメモリ領域）
 * @param entry_sec  最後に処理したエントリが存在するセクタ番号
 * @param proc_entry ディレクトリエントリを受け取って処理する関数
 * @param arg        proc_entry の引数に渡す値
 */
int foreach_dir_entry(char *block_buf, unsigned int *entry_sec,
                      int (*proc_entry)(char *, char *), void *arg) {
  int find_loop;
  for (find_loop = 0; find_loop < BPB_RootEntCnt >> 4; ++find_loop) {
    if (entry_sec) {
      *entry_sec = RootEntSector + find_loop;
    }
    if (sd_read_block(block_buf, RootEntSector + find_loop) < 0) {
      puts("failed to read block\n");
      return 0;
    }
    for (int i = 0; i < 16; ++i) {
      char *dir_entry = block_buf + (i << 5);
      if (*dir_entry == 0x00) { // これ以降、有効なエントリは無い
        return 0;
      }
      int res = proc_entry(dir_entry, arg);
      if (res != 0) {
        return res;
      }
    }
  }
  return 0;
}

void print_filename_trimspace(char *name, char *end) {
  while (*end == ' ') {
    --end;
  }
  putsn(name, end - name + 1);
}

unsigned int read16(char *buf) {
  return *buf | (buf[1] << 8);
}

int print_file_name(char *dir_entry, void *dummy) {
  if (*dir_entry == 0xe5 || *dir_entry == 0x00 || (dir_entry[11] & 0x0e) != 0) {
    return 0;
  }
  int is_dir = dir_entry[11] & 0x10;

  print_filename_trimspace(dir_entry, dir_entry + 7);
  if (strncmp(dir_entry + 8, "   ", 3) != 0) { // 拡張子あり
    putc('.');
    print_filename_trimspace(dir_entry + 8, dir_entry + 10);
  }
  if (is_dir) {
    putc('/');
  }

  // ファイルサイズ表示
  cursor_at_col(13);
  unsigned int siz_lo = read16(dir_entry + 28);
  unsigned int siz_hi = read16(dir_entry + 30);
  char buf[6];
  if (siz_hi == 0) {
    int2dec(siz_lo, buf, 5);
    buf[5] = 0;
    puts(buf);
    putc('B');
  } else {
    puts("TOOBIG");
  }
  putc('\n');

  return 0;
}

char *find_file(char *dir_entry, char *fn83) {
  if (*dir_entry == 0xe5 || *dir_entry == 0x00) {
    return 0;
  }

  if (strncmp(fn83, dir_entry, 11) == 0) {
    return dir_entry;
  }
  return 0;
}

void filename_to_fn83(char *filename, char *fn83) {
  int i;
  for (i = 0; i < 11; ++i) {
    fn83[i] = ' ';
  }

  char *p = filename;
  char *q = fn83;
  for (i = 0; i < 8 & *p != 0; ++i) {
    char c = *p++;
    if (c == '.') {
      break;
    } else {
      *q++ = toupper(c);
    }
  }
  if (i == 8) {
    while (*p != 0) {
      if (*p++ == '.') {
        break;
      }
    }
  }
  q = fn83 + 8;
  for (i = 0; i < 3 & *p != 0; ++i) {
    *q++ = toupper(*p++);
  }
}

int load_exe_by_filename(int (*app_main)(), char *app_dmem, char *filename) {
  char fn83[11];
  filename_to_fn83(filename, fn83);

  char *file_entry = foreach_dir_entry(app_dmem, 0, find_file, fn83);
  if (file_entry == 0 && fn83[8] == ' ') {
    fn83[8]  = 'E';
    fn83[9]  = 'X';
    fn83[10] = 'E';
    file_entry = foreach_dir_entry(app_dmem, 0, find_file, fn83);
  }

  if (file_entry == 0) {
    puts("No such file\n");
    return -1;
  } else {
    unsigned int exe_clus = read16(file_entry + 26);
    unsigned int exe_lba = clus_to_sec(exe_clus);
    if (load_exe(app_main, app_dmem, exe_lba) < 0) {
      puts("failed to load app\n");
      return -1;
    }

    puts("File loaded\n");
  }
  return 0;
}

int build_argv(char *cmd, char **argv, int n) {
  int argc = 0;

  while (1) {
    while (*cmd == ' ') {
      ++cmd;
    }
    if (*cmd == '\0') {
      return argc;
    }
    *argv++ = cmd;
    ++argc;
    while (*cmd != ' ') {
      if (*cmd == '\0') {
        return argc;
      }
      ++cmd;
    }
    *cmd++ = '\0';
  }
  return argc;
}

void run_app(int (*app_main)(int *), char *block_buf, int argc, char **argv) {
  char buf[5];
  int appinfo[4] = { // アプリに渡す構成情報
    (int)app_main, // 0: .text の開始アドレス
    (int)syscall,  // 1: システムコールのエントリアドレス
    argc,          // 2: argc
    (int)argv,     // 3: argv
  };

  __builtin_set_gp(block_buf);
  int ret_code = app_main(appinfo);
  __builtin_set_gp(0x100);

  int2hex(ret_code, buf, 4);
  buf[4] = 0;
  putc(0x2192); // 右矢印
  puts(buf);
  putc('\n');
}

char uart1_recv_byte() {
  while ((uart_flag & 0x01) == 0);
  return uart_data;
}

unsigned int uart1_recv_word() {
  unsigned int v = uart1_recv_byte();
  return (v << 8) | uart1_recv_byte();
}

// UART からプログラムを受信して app_main と dmem が指すメモリに配置する
void recv_program(int (*app_main)(int *), unsigned int *dmem) {
  char buf[4];

  // 受信バッファを空にする
  while ((uart_flag & 0x01) != 0) {
    uart_data;
  }

  puts("receiving a program from UART1\n");
  unsigned int pmem_len = uart1_recv_word();
  unsigned int dmem_bytes = uart1_recv_word();
  // 受信中に文字列表示などの重たい処理をするとデータを取りこぼす
  unsigned int i;
  unsigned int pmem_addr = app_main;
  for (i = 0; i < pmem_len; ++i) {
    char insn_hi = uart1_recv_byte();
    __builtin_write_pmem(pmem_addr++, insn_hi, uart1_recv_word());
  }

  for (i = 0; i < dmem_bytes; i += 2) {
    *dmem++ = uart1_recv_word();
  }

  // ので、表示処理は後でやる
  int2hex(pmem_len, buf, 4);
  puts("pmem_len:   ");
  putsn(buf, 4);
  int2hex(dmem_bytes, buf, 4);
  puts("\ndmem_bytes: ");
  putsn(buf, 4);
  putc('\n');
}

unsigned int sdinfo;
unsigned int cap_mib;

void print_msg_dec(char *msg, int val) {
  char buf[5];
  puts(msg);
  puts(": ");
  int nzero = int2dec(val, buf, 5);
  putsn(buf + nzero, 5 - nzero);
  putc('\n');
}

void print_sdinfo() {
  char buf[5];
  puts("SDv");
  if (sdinfo & 0x0001) {
    puts("2+");
  } else {
    puts("1 ");
  }
  if (sdinfo & 0x0002) {
    puts("HC");
  } else {
    puts("SC");
  }

  puts(" ");
  int2dec(cap_mib, buf, 4);
  buf[4] = 0;
  puts(buf);
  puts("MB\n");
}

void print_partinfo() {
  print_msg_dec("BPB_BytsPerSec ", BPB_BytsPerSec);
  print_msg_dec("BPB_SecPerClus ", BPB_SecPerClus);
  print_msg_dec("BPB_ResvdSecCnt", BPB_ResvdSecCnt);
  print_msg_dec("BPB_NumFATs    ", BPB_NumFATs);
  print_msg_dec("BPB_RootEntCnt ", BPB_RootEntCnt);
  print_msg_dec("BPB_FATSz16    ", BPB_FATSz16);
  print_msg_dec("FirstDataSector", FirstDataSector);
  print_msg_dec("PartitionSector", PartitionSector);
}

void cat_file(char *filename, char *block_buf) {
  char fn83[11];
  filename_to_fn83(filename, fn83);
  char *file_entry = foreach_dir_entry(block_buf, 0, find_file, fn83);

  if (file_entry == 0) {
    puts("no such file\n");
    return;
  }
  unsigned int siz_lo = read16(file_entry + 28);
  unsigned int siz_hi = read16(file_entry + 30);

  unsigned int clus = read16(file_entry + 26);
  unsigned int lba = clus_to_sec(clus);
  if (sd_read_block(block_buf, lba) < 0) {
    puts("failed to load file\n");
    return;
  }

  int len = siz_lo;
  if (siz_hi > 0 || siz_lo >= 512) {
    len = 512;
  }
  putsn(block_buf, len);
}

void rm_file(char *filename, char *block_buf) {
  char fn83[11];
  filename_to_fn83(filename, fn83);
  unsigned int ent_sec;
  char *file_entry = foreach_dir_entry(block_buf, &ent_sec, find_file, fn83);

  if (file_entry == 0) {
    puts("no such file\n");
    return;
  }
  *file_entry = 0xe5;
  char *next_entry = file_entry + 32;
  if (next_entry < block_buf + 512 && *next_entry == 0) {
    *file_entry = 0;
  }

  if (sd_write_block(block_buf, ent_sec) < 0) {
    puts("failed to write a file entry\n");
    return;
  }

  // FAT からクラスタを消す
  unsigned int clus = read16(file_entry + 26);

  if (sd_read_block(block_buf, PartitionSector + BPB_ResvdSecCnt + (clus >> 8)) < 0) {
    puts("failed to read FAT\n");
    return;
  }
  *((unsigned int *)block_buf + (clus & 255)) = 0;
  if (sd_write_block(block_buf, PartitionSector + BPB_ResvdSecCnt + (clus >> 8)) < 0) {
    puts("failed to write FAT\n");
    return;
  }
}

int hexdigit_to_int(int hexdigit) {
  if (hexdigit >= 'a') {
    return hexdigit - ('a' - 10);
  } else if (hexdigit >= 'A') {
    return hexdigit - ('A' - 10);
  } else {
    return hexdigit - '0';
  }
}

int load_block_by_filename(char *block_buf, char *filename) {
  char fn83[11];
  filename_to_fn83(filename, fn83);

  int *file_entry = foreach_dir_entry(block_buf, 0, find_file, fn83);
  if (file_entry == 0) {
    return -1;
  }

  unsigned int siz_lo = file_entry[14];
  unsigned int siz_hi = file_entry[15];
  if (siz_hi > 0 | siz_lo > 512) {
    siz_lo = 512;
  }

  unsigned int clus = file_entry[13];
  unsigned int sec = clus_to_sec(clus);

  if (sd_read_block(block_buf, sec) < 0) {
    return -2;
  }

  return siz_lo;
}

int load_hex_by_filename(unsigned int pmem_addr, char *block_buf, char *filename) {
  int load_bytes = load_block_by_filename(block_buf, filename);
  if (load_bytes == -1) {
    puts("No such file\n");
    return -1;
  } else if (load_bytes == -2) {
    puts("failed to read file\n");
    return -1;
  }

  char *src = block_buf;
  char *end = block_buf + load_bytes;
  while (src < end) {
    char *p = src;
    while (src < end & *src != '\n') {
      ++src;
    }
    unsigned int len = src - p;
    if (*src == '\n') {
      *src++ = 0;
      unsigned int insn_lo = 0;
      unsigned int insn_hi = 0;
      for (; len >= 5; --len) {
        int v = hexdigit_to_int(*p++);
        insn_hi = (insn_hi << 4) | v;
      }
      for (; len > 0; --len) {
        int v = hexdigit_to_int(*p++);
        insn_lo = (insn_lo << 4) | v;
      }
      __builtin_write_pmem(pmem_addr++, insn_hi, insn_lo);
    }
  }

  puts("hex file is loaded on pmem\n");
  return 0;
}

int set_color_theme(char *theme_id) {
  if (strcmp(theme_id, "0") == 0 || strcmp(theme_id, "default") == 0) {
    puts("\x1B]10;reset\a");
    puts("\x1B]11;reset\a");
  } else if (strcmp(theme_id, "1") == 0 || strcmp(theme_id, "light") == 0) {
    puts("\x1B]10;rgb:00/00/00\a");
    puts("\x1B]11;rgb:FF/FF/FF\a");
  } else if (strcmp(theme_id, "2") == 0 || strcmp(theme_id, "dark") == 0) {
    puts("\x1B]10;rgb:FF/FF/FF\a");
    puts("\x1B]11;rgb:00/00/00\a");
  } else if (strcmp(theme_id, "3") == 0 || strcmp(theme_id, "funny") == 0) {
    puts("\x1B]10;rgb:FF/FF/00\a");
    puts("\x1B]11;rgb:CC/00/CC\a");
  } else if (strcmp(theme_id, "4") == 0 || strcmp(theme_id, "blue") == 0) {
    puts("\x1B]10;rgb:00/FF/FF\a");
    puts("\x1B]11;rgb:00/00/66\a");
  }
  return 0;
}

void proc_cmd(char *cmd_orig, char *block_buf, int (*app_main)(int *), char *app_dmem) {
  char cmd[64];
  memcpy_int(cmd, cmd_orig, 32);
  if (strncmp(cmd, "ls", 3) == 0) {
    foreach_dir_entry(block_buf, 0, print_file_name, 0);
  } else if (strncmp(cmd, "sdinfo", 7) == 0) {
    print_sdinfo();
  } else if (strncmp(cmd, "partinfo", 9) == 0) {
    print_partinfo();
  } else if (strncmp(cmd, "cat ", 4) == 0) {
    cat_file(cmd + 4, block_buf);
  } else if (strncmp(cmd, "recv", 5) == 0) {
    recv_program(app_main, app_dmem);
  } else if (strncmp(cmd, "run", 3) == 0 && (cmd[3] == '\0' | cmd[3] == ' ')) {
    char *argv[8];
    int argc = build_argv(cmd, argv, 8);
    run_app(app_main, app_dmem, argc, argv);
  } else if (strncmp(cmd, "rm ", 3) == 0) {
    rm_file(cmd + 3, block_buf);
  } else if (strncmp(cmd, "hex ", 4) == 0) {
    load_hex_by_filename(app_main, block_buf, cmd + 4);
  } else if (strncmp(cmd, "theme ", 6) == 0) {
    set_color_theme(cmd + 6);
  } else {
    char *argv[8];
    int argc = build_argv(cmd, argv, 8);
    if (load_exe_by_filename(app_main, app_dmem, argv[0]) >= 0) {
      run_app(app_main, app_dmem, argc, argv);
    }
  }
}

// 空クラスタを探し、そのクラスタ番号を返す。
//
// @retval 0 空クラスタが見つからなかった
// @retval 1 空クラスタの検索中に何らかのエラーが発生した
unsigned int find_free_cluster(unsigned int *block_buf) {
  for (int fat_sec_off = 0; fat_sec_off < BPB_FATSz16; ++fat_sec_off) {
    unsigned int fat_sec = PartitionSector + BPB_ResvdSecCnt + fat_sec_off;
    if (sd_read_block(block_buf, fat_sec) < 0) {
      return 1;
    }

    for (int i = 0; i < 256; ++i) {
      if (block_buf[i] == 0) {
        return (fat_sec_off << 8) + i;
      }
    }
  }
  return 0;
}

int uart2_getc() {
  while ((uart2_flag & 0x01) == 0);
  return uart2_data;
}

void uart2_putc(char c) {
  while ((uart2_flag & 0x04) == 0);
  uart2_data = c;
}

char read_co2_cmd[9] = {0xFF, 0x01, 0x86, 0x00, 0x00, 0x00, 0x00, 0x00, 0x79};
int read_co2_concentration() {
  int i = 0;
  char frame[9];

  // flush read buffer
  while (uart2_flag & 0x01) {
    uart2_data;
  }

  // send command
  for (; i < 9; i++) {
    uart2_putc(read_co2_cmd[i]);
  }

  // receive response
  i = 0;
  timer_cnt = 10; // timeout [ms]
  while (i < 9) {
    if (uart2_flag & 0x01) {
      frame[i] = uart2_data;
      i++;
      timer_cnt = 10; // reset timeout
    } else if (timer_cnt == 0) {
      return -(i + 10);
    }
  }

  // decode response
  if (frame[0] != 0xFF) {
    return -1;
  } else if (frame[1] != 0x86) {
    return -2;
  }

  int checksum = 0;
  for (i = 1; i <= 7; i++) {
    checksum += frame[i];
  }
  checksum = (-checksum) & 0xFF;

  if (frame[8] != checksum) {
    return -3;
  }

  return (frame[2] << 8) | frame[3];
}

unsigned int read_term_response(char *buf, unsigned int buf_size) {
  int i = 0;
  while (i < buf_size) {
    int j = 0;
    for (; j < 10000; j++) {
      int c = getc(0); // wait=0 non-blocking mode
      if (c >= 0) {
        buf[i++] = c;
        break;
      }
    }
    if (j == 10000) { // タイムアウト
      return i;
    }
  }
  return i;
}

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

char cmd_history[4][64];
int cmd_history_latest_i; // cmd_history の最新行（現在入力中のコマンド）
int cmd_history_i;      // 履歴をたどる操作中の現在行

// latest 行を取得
char *cmd_history_latest() {
  return cmd_history[cmd_history_latest_i];
}

// latest を確定させて履歴に追加。新たな latest を返す
char *cmd_history_commit(int cmd_len) {
  if (cmd_len == 0) {
    cmd_history_i = cmd_history_latest_i;
    return cmd_history_latest();
  }

  if (cmd_history_latest_i != cmd_history_i) {
    // 履歴をコミットする
    char *history = cmd_history[cmd_history_i];
    char *latest = cmd_history_latest();
    memcpy_int(latest, history, 32);
  }

  // 最新行ポインタを更新
  if (++cmd_history_latest_i >= 4) {
    cmd_history_latest_i = 0;
  }
  cmd_history_i = cmd_history_latest_i;
  char *latest = cmd_history_latest();
  *latest = '\0';

  return latest;
}

// 履歴を一つ過去に移動
char *cmd_history_prev() {
  int new_i = cmd_history_i - 1;
  if (new_i < 0) {
    new_i = 3;
  }
  if (cmd_history_latest_i == new_i) {
    // リングバッファを1周しないようにする
    new_i = cmd_history_i;
  }
  return cmd_history[cmd_history_i = new_i];
}

// 履歴を一つ未来に移動
char *cmd_history_next() {
  if (cmd_history_latest_i == cmd_history_i) {
    // リングバッファを1周しないようにする
    return cmd_history_latest();
  }
  int new_i = cmd_history_i + 1;
  if (new_i >= 4) {
    new_i = 0;
  }
  return cmd_history[cmd_history_i = new_i];
}

void cmd_history_leave() {
  cmd_history_i = cmd_history_latest_i;
}

int buntan_main() {
  int i;
  unsigned int block_len;
  char buf[5];
  unsigned int csd[9]; // 末尾は 16 ビットの CRC
  int (*app_main)(int *) = 0x2000;
  unsigned char *app_dmem = 0x2000;
  char block_buf[512];

  play_beep(75,  150);
  play_beep(750, 150);

  // 最初の1行をステータスバーとして使う
  // そのため、スクロール範囲を2行目以降に設定
  puts("\x1b[2r"); // スクロール領域を 2 行目以降に限定

  puts("\x1b[999H"); // カーソルを最下行に設定
  puts("BuntanPC DOS build 20261015");
  putc('\n');

  sdinfo = sd_init();
  if (sdinfo < 0) {
    return 1;
  }
  if (sd_read_csd(csd) < 0) {
    return 1;
  }
  cap_mib = sd_get_capacity_mib(csd);
  block_len = sd_get_read_bl_len(csd);

  print_sdinfo();

  if (block_len != 9) {
    if (sd_set_block_len_512() < 0) {
      return 1;
    }
  }

  // sdinfo bit1 が CCS
  sd_ccs = (sdinfo & 2) != 0;
  if (sd_read_block(block_buf, 0) < 0) {
    return 1;
  }

  // MBR か PBR の判定
  if (!has_signature_55AA(block_buf)) {
    puts("not found 55 AA");
    return 1;
  }
  if (!is_valid_PBR(block_buf)) {
    for (i = 0; i < 4; ++i) {
      int item_offset = 446 + (i << 4);
      if ((block_buf[item_offset] & 0x7f) != 0) {
        continue;
      }
      int part_type = block_buf[item_offset + 4];
      if ((part_type & 0xef) != 0x0e) {
        continue;
      }
      // FAT16 パーティションを見つけたので、PBR を読む

      PartitionSector = block_buf[item_offset + 8] | (block_buf[item_offset + 9] << 8);
      // LBA Start は 4 バイトだが、上位 16 ビットは無視
      // （32MiB までにあるパーティションのみ正常に読める）

      if (sd_read_block(block_buf, PartitionSector) < 0) {
        return 1;
      }
      break;
    }
    if (i == 4) {
      puts("MBR with no FAT16 pt");
      return 1;
    }
  } else {
    puts("Unknown BS");
    return 1;
  }

  if (!is_valid_PBR(block_buf)) {
    puts("no valid PBR");
    return 1;
  }

  set_bpb_values(block_buf);
  if (BPB_BytsPerSec != 512) {
    puts("BPB_BytsPerSec!=512");
    return 1;
  }

  RootEntSector = PartitionSector + BPB_ResvdSecCnt + BPB_NumFATs * BPB_FATSz16;
  char *cmd = cmd_history_latest();
  int cmd_i = 0;
  int walking_cmd_history = 0;

  // AUTOEXEC.SCR を探して、あれば実行する
  char autoexec_block_buf[512];
  int autoexec_bytes = load_block_by_filename(autoexec_block_buf, "AUTOEXEC.SCR");
  if (autoexec_bytes >= 0) {
    char *src = autoexec_block_buf;
    char *end = autoexec_block_buf + autoexec_bytes;
    while (src < end) {
      char *p = src;
      while (src < end & *src != '\n') {
        ++src;
      }
      unsigned int len = src - p;
      if (*src == '\n') {
        *src++ = 0;
        proc_cmd(p, block_buf, app_main, app_dmem);
      }
    }
  }

  puts("> ");

  while (1) {
    int key = getc(0); // 0 = non-blocking mode

    if (key < 0) {
      if (timer_cnt == 0) {
        puts("\x1b" "7"); // カーソル保存
        puts("\x1b[1H"); // 左上（ステータスバー先頭）
        int co2 = read_co2_concentration();
        if (co2 < 0) {
          buntan_printf("co2 = %d ERR   ", -co2);
        } else {
          buntan_printf("co2 = %d ppm   ", co2);
        }
        puts("\x1b" "8"); // カーソル復帰

        timer_cnt = 500; // CO2 センサ読み取り間隔
      }
    } else if (key == '\n') { // Enter
      putc('\n');
      if (cmd_i > 0) {
        cmd[cmd_i] = '\0';
        proc_cmd(cmd, block_buf, app_main, app_dmem);
      }
      walking_cmd_history = 0;
      cmd = cmd_history_commit(cmd_i);
      cmd_i = 0;
      puts("> ");
    } else if (key == '\b') {
      if (walking_cmd_history) {
        walking_cmd_history = 0;
        cmd_history_leave();
        char *latest = cmd_history_latest();
        memcpy_int(latest, cmd, 32);
        cmd = latest;
      }
      if (cmd_i > 0) {
        cmd_i--;
        putc('\b');
        del_char();
      }
    } else if (key == 0x1C) { // Up
      cmd = cmd_history_prev();
      cmd_i = strlen(cmd);
      walking_cmd_history = 1;
      puts("\x1b[3G\x1b[K"); // プロンプトから右側を削除
      puts(cmd);
    } else if (key == 0x1D) { // Down
      if (walking_cmd_history) {
        cmd = cmd_history_next();
        cmd_i = strlen(cmd);
        puts("\x1b[3G\x1b[K"); // プロンプトから右側を削除
        puts(cmd);
        if (cmd == cmd_history_latest()) {
          walking_cmd_history = 0;
        }
      }
    } else if (0x20 <= key & key < 0x80 & cmd_i < 63) {
      if (walking_cmd_history) {
        walking_cmd_history = 0;
        cmd_history_leave();
        char *latest = cmd_history_latest();
        memcpy_int(latest, cmd, 32);
        cmd = latest;
      }

      cmd[cmd_i++] = key;
      putc(key);
    }
  }

  return 0;
}

int syscall(int funcnum, int *args) {
  __builtin_set_gp(0x0100);

  int ret = -1;
  switch (funcnum) {
  case 0: // get OS version
    ret = 1;
    break;
  case 1: // put string to the standard output
    {
      char *s = args[0];
      int len = args[1];
      ret = 0;
      if (len < 0) {
        while (*s) {
          putc(*s++);
          ++ret;
        }
      } else {
        while (ret++ < len) {
          putc(*s++);
        }
      }
    }
    break;
  case 2: // get string from the standard input
    {
      char *s = args[0];
      int len = args[1] - 1;
      int i = 0;
      while (1) {
        int c = getc(1);
        putc(c);
        if (c == '\n') {
          s[i] = '\0';
          break;
        } else if (c == '\b') {
          if (i > 0) {
            --i;
            del_char();
          }
        } else if (i < len) {
          s[i++] = c;
        }
      }
      ret = i;
    }
    break;
  case 3: // open a file in FAT filesystem on the main SD card
    {
      char *filename = args[0];
      unsigned int *file_entry = args[1];
      char block_buf[512];

      // file_entry の先頭 11 バイトを fn83 用バッファとして使う
      filename_to_fn83(filename, file_entry);
      unsigned int *ent = foreach_dir_entry(block_buf, 0, find_file, file_entry);
      if (ent != 0) {
        int i;
        for (i = 0; i < 16; ++i) {
          *file_entry++ = *ent++;
        }
        ret = 0;
      }
    }
    break;
  case 4: // read a block
    {
      char *file_entry = args[0];
      char *block_buf = args[1];  // read buffer (512 バイトの倍数の大きさ)
      unsigned int off = args[2]; // offset in blocks
      unsigned int len = args[3]; // length in blocks

      unsigned int clus = read16(file_entry + 26);
      unsigned int sec = clus_to_sec(clus); // セクタ番号

      if (off + len > BPB_SecPerClus) {
        // 1 クラスタを超える場所の読み込みは未実装
        ret = -2;
        break;
      }

      if (sd_read_block(block_buf, sec + off) < 0) {
        // 読み込みでエラー
        ret = -1;
        break;
      }

      ret = 0;
    }
    break;
  case 5: // write a block
    {
      char *file_entry = args[0];
      char *block_buf = args[1];  // read buffer (512 バイトの倍数の大きさ)
      unsigned int off = args[2]; // offset in blocks
      unsigned int len = args[3]; // length in blocks

      unsigned int clus = read16(file_entry + 26);
      unsigned int sec = clus_to_sec(clus); // セクタ番号

      if (off + len > BPB_SecPerClus) {
        // 1 クラスタを超える場所の書き込みは未実装
        ret = -2;
        break;
      }

      if (sd_write_block(block_buf, sec + off) < 0) {
        // 書き込みエラー
        ret = -1;
        break;
      }

      ret = 0;
    }
    break;
  case 6: // write a file entry
    // 同名ファイルのエントリを上書きするか、新規に作る
    {
      unsigned int *file_entry = args[0];

      /* mode flags
       * 1: 同名ファイルを上書き
       * 2: 新規作成
       */
      unsigned int mode = args[1];

      char block_buf[512];
      unsigned int ent_sec;
      unsigned int *ent = foreach_dir_entry(block_buf, &ent_sec, find_file, file_entry);
      if (ent) {
        if ((mode & 1) == 0) {
          // 上書きフラグが指定されていないのでエラー
          break;
        }
      } else { // 同名のエントリがない
        // このとき、block_buf には必ず 1 つ以上の空エントリがあるはず。
        // なぜなら find_file が「ファイルが無い」ことを確定させるために
        // ent[0] == 0 なエントリに出会うまで検索し続けるから。

        if ((mode & 2) == 0) {
          // 新規作成フラグが指定されていないのでエラー
          break;
        }

        // 空クラスタを探して割り当てる
        unsigned int clus = find_free_cluster(block_buf);
        if (clus <= 1) {
          break;
        }
        *((unsigned int *)block_buf + (clus & 255)) = 0xFFFF;
        if (sd_write_block(block_buf, PartitionSector + BPB_ResvdSecCnt + (clus >> 8)) < 0) {
          break;
        }

        file_entry[10] = 0;    // First cluster high
        file_entry[13] = clus; // First cluster low

        // 改めて空エントリを含むブロックを読み出し、この後の SD 書き込みに備える
        if (sd_read_block(block_buf, ent_sec) < 0) {
          break;
        }
        for (int i = 0; i < 16; ++i) {
          ent = block_buf + (i << 5);
          char c = *(char*)ent;
          if (c == 0xe5 | c == 0x00) { // 空エントリ
            break;
          }
        }
      }

      // ファイルエントリを更新し、ディスクに書き戻す
      for (int i = 0; i < 16; ++i) {
        *ent++ = *file_entry++;
      }
      if (sd_write_block(block_buf, ent_sec) < 0) {
        break;
      }
      ret = 0;
    }
    break;
  case 7:
    ret = int2hex(args[0], args[1], args[2]);
    break;
  case 8:
    ret = int2dec(args[0], args[1], args[2]);
    break;
  case 9:
    ret = getc(1);
    break;
  case 10:
    ret = getc(0);
    break;
  case 11: // int sys_s2int(char *s)
    ret = s2int((char*)args);
    break;
  }
  __builtin_set_gp(0x2000);
  return ret;
}
