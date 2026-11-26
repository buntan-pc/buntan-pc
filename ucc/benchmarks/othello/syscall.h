#include "../../../dos/s2int.h"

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

int sys_put_string(char *s, int n) {
  return n;
}

int sys_get_string(char *s, int n) {
  s[0] = 'A';
  s[1] = '\0';
  return 1;
}

int sys_open_entry_fatsd(char *filename, char *file_entry) {
  return -1;
}

int sys_write_block_fatsd(char *file_entry, char *block_buf, unsigned int off, unsigned int len) {
  return -1;
}

int sys_write_entry_fatsd(char *file_entry, unsigned int mode) {
  return -1;
}

int sys_int2hex(int val, char *s, int n) {
  return int2hex(val, s, n);
}

int sys_int2dec(int val, char *s, int n) {
  return int2dec(val, s, n);
}

int sys_getc_i = 0;
int sys_getc() {
  return " jh qn"[sys_getc_i++];
}

int sys_s2int(char *s) {
  return s2int(s);
}

void init_syscall(int *info) {
}
