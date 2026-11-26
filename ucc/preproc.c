#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "preproc.h"
#include "token.h"

size_t PreProcSource(const char *input_dirname, FILE *input_file,
                     char *src, size_t src_len);

// ヘッダファイルを読み src 末尾に追加し、新しい src_len を返す
size_t PreProcInclude(const char *src_dirpath, const char *include_filename,
                      char *src, size_t src_len) {
  size_t dirname_len = strlen(src_dirpath);
  char hpath[MAX_PATHLEN];
  strcpy(hpath, src_dirpath);
  strcat(hpath, "/");
  strncat(hpath, include_filename, MAX_PATHLEN - dirname_len - 2);
  FILE *hfile = fopen(hpath, "r");
  if (hfile == NULL) {
    fprintf(stderr, "no such file: '%s'\n", include_filename);
    Locate(include_filename);
    exit(1);
  }
  size_t hlen = PreProcSource(src_dirpath, hfile, src, src_len);
  return src_len + hlen;
}

// ファイルを読み src 末尾に追加し、新しい src_len を返す
size_t PreProcSource(const char *input_dirname, FILE *input_file,
                     char *src, size_t src_len) {
  long input_prev_pos = 0;

  while (fgets(src + src_len, MAX_SRC_LEN - src_len, input_file) != NULL) {
    if (src[src_len] == '#') { // pre-process
      char *p = src + src_len + 1;
      while (*p && isspace(*p)) {
        ++p;
      }
      if (strncmp(p, "include", 7) == 0) {
        p += 7;
        while (*p && isspace(*p)) {
          ++p;
        }
        if (*p == '<') {
          fprintf(stderr, "not implemented #include <...>\n");
          Locate(p);
          exit(1);
        } else if (*p == '"') {
          char *q = p + 1;
          while (*q && *q != '"') {
            ++q;
          }
          if (*q == '\0') {
            fprintf(stderr, "no closing '\"'\n");
            Locate(p);
            exit(1);
          } else { // *q == '"'
            *q = '\0';
            src_len = PreProcInclude(input_dirname, p + 1, src, src_len);
          }
        } else {
          fprintf(stderr, "'\"' is expected after #include\n");
          Locate(p);
          exit(1);
        }
      } else {
        fprintf(stderr, "not implemented pre-process directive\n");
        Locate(p);
        exit(1);
      }
    } else { // normal line
      long read_len = ftell(input_file) - input_prev_pos;
      src_len += read_len;
    }

    input_prev_pos = ftell(input_file);
  }

  return src_len;
}

char *PreProc(FILE *input_file, const char *input_dirname) {
  char *src = malloc(MAX_SRC_LEN);
  size_t src_len = PreProcSource(input_dirname, input_file, src, 0);
  src[src_len] = '\0';
  return src;
}
