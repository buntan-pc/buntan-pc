int ai_turn = 2;

int get_stone(unsigned int *board, int x, int y) {
  return (board[y] >> 2*x) & 3;
}

void set_stone(unsigned int *board, int x, int y, int stone) {
  board[y] = (board[y] & ~(3 << 2*x)) | (stone << 2*x);
}

// 指定された場所に石を置く。置ければ 1 を返し、置けない場所なら 0 を返す。
int put_stone(unsigned int *board, int cx, int cy, int stone) {
  if (get_stone(board, cx, cy) != 1) {
    return 0;
  }

  int rev_cnt = 0;
  for (int dir = 0; dir < 8; ++dir) {
    int dx = 0;
    if (dir <= 1 || dir == 7) {
      dx = 1;
    } else if (3 <= dir && dir <= 5) {
      dx = -1;
    }
    int dy = 0;
    if (1 <= dir && dir <= 3) {
      dy = -1;
    } else if (dir >= 5) {
      dy = 1;
    }

    int x = cx + dx;
    int y = cy + dy;
    if (x < 0 || 7 < x || y < 0 || 7 < y) {
      continue;
    }
    int prev_st = get_stone(board, x, y);
    if (prev_st == 1 || prev_st == stone) {
      // 隣に石が無いか、自分の石があるなら、ひっくり返せない
      continue;
    }

    x += dx;
    y += dy;

    int i = 1;

    while (0 <= x && x <= 7 && 0 <= y && y <= 7) {
      int st = get_stone(board, x, y);
      if (st == 1) {
        break;
      } else if (st == stone) {
        rev_cnt += i;
        int putx = x - dx;
        int puty = y - dy;
        for (int j = 0; j < i; ++j) {
          set_stone(board, putx, puty, stone);
          putx = putx - dx;
          puty = puty - dy;
        }
        break;
      }
      x += dx;
      y += dy;
      ++i;
    }
  }

  if (rev_cnt > 0) {
    set_stone(board, cx, cy, stone);
    return 1;
  }

  return 0;
}

// もし AI が黒番 => return black=+1, white=-1
// もし AI が白番 => return black=-1, white=+1
int st2ev(int stone) {
  return (ai_turn - 1) * (stone - 1);
}

// turnで置ける場所を探す。戻り値は次のstate
int detect_playable_cell(int state, int cell, int turn, int *nplayable) {
  if (state == 0) { // 空きマス待ち
    if (cell == 1) {
      state = 1;
    }
  } else if (state == 1) { // 相手の石待ち
    if (cell == 2 - turn) {
      state = 2;
    } else if (cell == turn) {
      state = 0;
    }
  } else if (state == 2) { // 自分の石待ち
    if (cell == turn) {
      state = 0;
      ++(*nplayable);
    } else if (cell == 1) {
      state = 1;
    }
  }

  return state;
}

// AIが石を置けるマスの数を数える（近似値）
int calc_playable_cells(unsigned int *board, int turn) {
  // state==空きマス待ち:
  //   空きマス発見: state=相手の石待ち
  // state==相手の石待ち:
  //   相手の石発見: state=自分の石待ち
  //   自分の石発見: state=空きマス待ち
  // state==自分の石待ち:
  //   自分の石発見: state=空きマス待ち <put可能>
  //   空きマス発見: state=相手の石待ち

  int nplayable = 0;
  int state;

  for (int i = 0; i < 8; ++i) {
    // 左から右
    state = 0;
    for (int j = 0; j < 8; ++j) {
      state = detect_playable_cell(state, get_stone(board, j, i), turn, &nplayable);
    }

    // 右から左
    state = 0;
    for (int j = 7; j >= 0; --j) {
      state = detect_playable_cell(state, get_stone(board, j, i), turn, &nplayable);
    }

    // 上から下
    state = 0;
    for (int j = 0; j < 8; ++j) {
      state = detect_playable_cell(state, get_stone(board, i, j), turn, &nplayable);
    }

    // 下から上
    state = 0;
    for (int j = 7; j >= 0; --j) {
      state = detect_playable_cell(state, get_stone(board, i, j), turn, &nplayable);
    }

    // 左上から右下
    state = 0;
    for (int j = 0; j < 8 - i; ++j) {
      state = detect_playable_cell(state, get_stone(board, j, j + i), turn, &nplayable);
    }
    if (i > 0) {
      state = 0;
      for (int j = 0; j < 8 - i; ++j) {
        state = detect_playable_cell(state, get_stone(board, j + i, j), turn, &nplayable);
      }
    }

    // 右下から左上
    state = 0;
    for (int j = 7; j >= i; --j) {
      state = detect_playable_cell(state, get_stone(board, j - i, j), turn, &nplayable);
    }
    if (i > 0) {
      state = 0;
      for (int j = 7; j >= i; --j) {
        state = detect_playable_cell(state, get_stone(board, j, j - i), turn, &nplayable);
      }
    }

    // 右上から左下
    state = 0;
    for (int j = 0; j < 8 - i; ++j) {
      state = detect_playable_cell(state, get_stone(board, 7 - j, j + i), turn, &nplayable);
    }
    if (i > 0) {
      state = 0;
      for (int j = 0; j < 8 - i; ++j) {
        state = detect_playable_cell(state, get_stone(board, 7 - j - i, j), turn, &nplayable);
      }
    }

    // 左下から右上
    state = 0;
    for (int j = 7; j >= i; --j) {
      state = detect_playable_cell(state, get_stone(board, 7 - j, j - i), turn, &nplayable);
    }
    if (i > 0) {
      state = 0;
      for (int j = 7; j >= i; --j) {
        state = detect_playable_cell(state, get_stone(board, 7 - j + i, j), turn, &nplayable);
      }
    }
  }

  return nplayable;
}

int board_score_table[16] = {
//  a    b    c    d
  100, -50,  10,   0, // 1
  -50, -70,  -5, -10, // 2
   10,  -5, -10,  -5, // 3
    0, -10,  -5,   0, // 4
};

// AI から見た盤面評価値を計算
int eval_board(unsigned int *board, int nstone) {
  int eval = 0;

  if (nstone < 60) {
    // 序盤～中盤
    for (int y = 0; y < 8; ++y) {
      for (int x = 0; x < 8; ++x) {
        int ytable = y;
        if (ytable >= 4) {
          ytable = 7 - ytable;
        }
        int xtable = x;
        if (xtable >= 4) {
          xtable = 7 - xtable;
        }
        int ev = board_score_table[4*ytable + xtable];
        eval += st2ev(get_stone(board, x, y)) * ev;
      }
    }

    eval += 2 * calc_playable_cells(board, ai_turn);
    eval -= 2 * calc_playable_cells(board, 2 - ai_turn);
  } else {
    // 終盤
    for (int y = 0; y < 8; ++y) {
      for (int x = 0; x < 8; ++x) {
        eval += st2ev(get_stone(board, x, y));
      }
    }
  }

  return eval;
}

int score_min(unsigned int *board, int nstone, int depth, int max_ev);

// 評価値が最大となる手を打ったときの評価値を返す
// min_ev: 現時点で見つかっている評価値の最小（αβの足切り用）
// move: 評価値が最大となる手
int score_max(unsigned int *board, int nstone, int depth, int min_ev, int *move) {
  if (depth <= 0) {
    return eval_board(board, nstone);
  }

  unsigned int board_next[8];
  int max_ev = -30000;
  int mov = -1;
  for (int i = 0; i < 8; ++i) {
    board_next[i] = board[i];
  }

  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 8; ++x) {
      if (put_stone(board_next, x, y, ai_turn) == 0) {
        // ここは石を置けない場所だった
        continue;
      }
      int ev = score_min(board_next, nstone + 1, depth - 1, max_ev);
      if (min_ev <= ev) {
        return ev;
      }
      if (max_ev < ev) {
        max_ev = ev;
        mov = y * 8 + x;
      }
      for (int i = 0; i < 8; ++i) {
        board_next[i] = board[i];
      }
    }
  }
  if (move) {
    *move = mov;
  }
  if (mov >= 0) {
    return max_ev;
  }
  return eval_board(board, nstone);
}

// 評価値が最小となる手を打ったときの評価値を返す
// max_ev: 現時点で見つかっている評価値の最大（αβの足切り用）
int score_min(unsigned int *board, int nstone, int depth, int max_ev) {
  if (depth <= 0) {
    return eval_board(board, nstone);
  }

  unsigned int board_next[8];
  int min_ev = 30000;
  for (int i = 0; i < 8; ++i) {
    board_next[i] = board[i];
  }

  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 8; ++x) {
      if (put_stone(board_next, x, y, 2 - ai_turn) == 0) {
        // ここは石を置けない場所だった
        continue;
      }
      int ev = score_max(board_next, nstone + 1, depth - 1, min_ev, 0);
      if (ev <= max_ev) {
        return ev;
      }
      if (ev < min_ev) {
        min_ev = ev;
      }
      for (int i = 0; i < 8; ++i) {
        board_next[i] = board[i];
      }
    }
  }
  if (min_ev < 30000) {
    return min_ev;
  }
  return eval_board(board, nstone);
}

// 打ち手を y * 8 + x で返す。合法手が無ければ -1。
// nstone: 現在の盤面上にある石の数
int choose_ai_move(unsigned int *board, int nstone) {
  int move;
  score_max(board, nstone, 2, 30000, &move);
  return move;
}
