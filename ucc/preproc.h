// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 */
#pragma once

#define MAX_PATHLEN 256
#define MAX_SRC_LEN (128*1024)

char *PreProc(FILE *input_file, const char *input_dirname);
