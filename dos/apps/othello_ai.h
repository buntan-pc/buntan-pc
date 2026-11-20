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

// AI から見た盤面評価値を計算
int eval_board(unsigned int *board) {
  int eval = 0;

  // 四隅
  eval += st2ev(get_stone(board, 0, 0)) * 3;
  eval += st2ev(get_stone(board, 7, 0)) * 3;
  eval += st2ev(get_stone(board, 0, 7)) * 3;
  eval += st2ev(get_stone(board, 7, 7)) * 3;

  // 辺
  for (int i = 1; i < 7; ++i) {
    eval += st2ev(get_stone(board, i, 0)) * 2;
    eval += st2ev(get_stone(board, i, 7)) * 2;
    eval += st2ev(get_stone(board, 0, i)) * 2;
    eval += st2ev(get_stone(board, 7, i)) * 2;
  }

  // その他
  for (int y = 1; y < 7; ++y) {
    for (int x = 1; x < 7; ++x) {
      eval += st2ev(get_stone(board, x, y));
    }
  }

  return eval;
}

// depth だけ先読み有りで現在の盤面の評価値を計算
// stone: 最後に打った手番
// depth: 探索深さ。あとどれだけ深く探索するか。
//        0なら、その手を打った際の評価値をそのまま返す。
int eval_board_rec(unsigned int *board, int stone, int depth) {
  //fprintf(stderr, "eval_board_rec: %d,%d stone=%d depth=%d\n", x, y, stone, depth);

  if (depth <= 0) {
    int ev = eval_board(board);
    //fprintf(stderr, "eval_board_rec(%d,%d,stone=%d): eval_board -> %d\n", x, y, stone, ev);
    return ev;
  } else { // depth > 0
    unsigned int board_next[8];
    int os = 2 - stone; // opponent's stone

    // 相手のターン
    int max_ev = -30000;
    int min_ev = 30000;
    for (int oy = 0; oy < 8; ++oy) {
      for (int ox = 0; ox < 8; ++ox) {
        for (int i = 0; i < 8; ++i) {
          board_next[i] = board[i];
        }
        if (put_stone(board_next, ox, oy, os) == 0) {
          // ここは石を置けない場所だった
          continue;
        }
        int ev = eval_board_rec(board_next, os, depth - 1);
        if (ev == -30000) {
          continue;
        }
        if (max_ev < ev) {
          max_ev = ev;
        }
        if (min_ev > ev) {
          min_ev = ev;
        }
      }
    }

    if (max_ev == -30000) {
      // 自分は石を置けるが相手が石を置けない
      // そういうときは、現状のボードの評価値を返す
      return eval_board(board_next);
      // バグあり。AIが白か黒かによって打つ手が変わっちゃう
    }

    if (stone == ai_turn) {
      // AI の手番の評価
      // 相手は評価値が最低になるように打つと考える
      return min_ev;
    } else {
      // 相手の手番の評価
      // 自分は評価値が最高になるように打つ
      return max_ev;
    }
  }
}

int score_min(unsigned int *board, int depth, int max_ev);

// 評価値が最大となる手を打ったときの評価値を返す
// min_ev: 現時点で見つかっている評価値の最小（αβの足切り用）
// move: 評価値が最大となる手
int score_max(unsigned int *board, int depth, int min_ev, int *move) {
  if (depth <= 0) {
    return eval_board(board);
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
      int ev = score_min(board_next, depth - 1, max_ev);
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
  return eval_board(board);
}

// 評価値が最小となる手を打ったときの評価値を返す
// max_ev: 現時点で見つかっている評価値の最大（αβの足切り用）
int score_min(unsigned int *board, int depth, int max_ev) {
  if (depth <= 0) {
    return eval_board(board);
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
      int ev = score_max(board_next, depth - 1, min_ev, 0);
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
  return eval_board(board);
}

// 打ち手を y * 8 + x で返す。合法手が無ければ -1。
int choose_ai_move(unsigned int *board) {
  int move;
  score_max(board, 2, 30000, &move);
  return move;
}
