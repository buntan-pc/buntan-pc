int ai_turn = 2;
int ai_limit_ms = 200;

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

// 空きマスと自石の間にある相手石の列を、両向きまとめて数える。
int count_playable_line(unsigned int *row, int shift, int shift_step,
                        int row_step, int length, int turn) {
  int count = 0;
  int opponent = 2 - turn;
  int previous = opponent;
  int has_opponent = 0;

  for (int i = 0; i < length; ++i) {
    int cell = (row[0] >> shift) & 3;
    if (cell == opponent) {
      has_opponent = 1;
    } else {
      // 空き (1) と自石 (turn) が相手石の列の両端にあれば打てる。
      if (has_opponent && previous + cell == turn + 1) {
        ++count;
      }
      previous = cell;
      has_opponent = 0;
    }
    row += row_step;
    shift += shift_step;
  }

  return count;
}

// 石を置けるマスの数を数える（近似値）
int count_playable_cells(unsigned int *board, int turn) {
  int count = 0;
  for (int i = 0; i < 8; ++i) {
    // 左から右
    count += count_playable_line(board + i, 0, 2, 0, 8, turn);
    // 上から下
    count += count_playable_line(board, 2*i, 0, 1, 8, turn);
  }

  // 角から反対側の角へ
  count += count_playable_line(board, 0, 2, 1, 8, turn);
  count += count_playable_line(board, 14, -2, 1, 8, turn);
  for (int i = 1; i <= 5; ++i) {
    // 左上から右下
    count += count_playable_line(board + i, 0, 2, 1, 8 - i, turn);
    count += count_playable_line(board, 2*i, 2, 1, 8 - i, turn);
    // 右上から左下
    count += count_playable_line(board + i, 14, -2, 1, 8 - i, turn);
    count += count_playable_line(board, 14 - 2*i, -2, 1, 8 - i, turn);
  }
  return count;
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

    eval += 2 * count_playable_cells(board, ai_turn);
    eval -= 2 * count_playable_cells(board, 2 - ai_turn);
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
