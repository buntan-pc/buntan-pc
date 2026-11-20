#!/usr/bin/python3
"""Play two Othello games from each starting position, swapping black and white."""

import argparse
import ctypes
import os
from pathlib import Path
import random
import re
import shlex
import subprocess
import tempfile


SOURCE = Path(__file__).resolve().parents[1] / "othello_ai.h"
SOURCE_IN_GIT = "dos/apps/othello_ai.h"
BOARD_ROWS = ctypes.c_uint * 8
BLACK, EMPTY, WHITE = 0, 1, 2
CORNERS = (0, 7, 56, 63)
DIRECTIONS = [(dx, dy) for dy in (-1, 0, 1) for dx in (-1, 0, 1) if dx or dy]
OPENING_MOVES = 8

'''
OPENING_MOVES は AI 思考に切り替えるまでの手数

試合開始から OPENING_MOVES 手（白黒合計の手数）だけランダムに進めてから
AI 思考に切り替え、それ以降は AI により試合を進める。
最初から AI だと毎回同じ盤面になってしまい、勝敗率を計算できないため。
'''


def legal_moves(board, color):
    moves = {}
    for square, cell in enumerate(board):
        if cell != EMPTY:
            continue
        flips = []
        for dx, dy in DIRECTIONS:
            x, y = square % 8 + dx, square // 8 + dy
            line = []
            while 0 <= x < 8 and 0 <= y < 8:
                target = y * 8 + x
                if board[target] == color:
                    flips.extend(line)
                    break
                if board[target] == EMPTY:
                    break
                line.append(target)
                x, y = x + dx, y + dy
        if flips:
            moves[square] = flips
    return moves


def play_move(board, color, square, flips):
    board[square] = color
    for target in flips:
        board[target] = color


def random_opening(rng):
    board = [EMPTY] * 64
    board[28] = board[35] = BLACK
    board[27] = board[36] = WHITE
    color = BLACK
    for _ in range(OPENING_MOVES):
        moves = legal_moves(board, color)
        if not moves:
            color = 2 - color
            moves = legal_moves(board, color)
            if not moves:
                break
        square = rng.choice(list(moves))
        play_move(board, color, square, moves[square])
        color = 2 - color
    return board, color


def greedy_move(_board, moves):
    # Prefer a corner, then the most flips, then the first square in board order.
    return max(moves, key=lambda square: (square in CORNERS, len(moves[square])), default=-1)


def build_ai(source, library):
    compiler = shlex.split(os.environ.get("CC", "cc"))
    subprocess.run(
        [*compiler, "-std=c99", "-O2", "-shared", "-fPIC",
         "-x", "c", "-o", str(library), str(source)],
        check=True,
    )
    engine = ctypes.CDLL(str(library))
    ai_turn = ctypes.c_int.in_dll(engine, "ai_turn")
    choose_ai_move = engine.choose_ai_move
    # Saved headers can predate the stone-count argument.
    signature = re.search(r"\bint\s+choose_ai_move\s*\(([^)]*)\)\s*\{",
                          source.read_text())
    if signature is None:
        raise ValueError(f"Cannot determine choose_ai_move arguments in {source}")
    takes_stone_count = "," in signature[1]
    choose_ai_move.argtypes = [ctypes.POINTER(ctypes.c_uint)]
    if takes_stone_count:
        choose_ai_move.argtypes.append(ctypes.c_int)
    choose_ai_move.restype = ctypes.c_int

    def move(board, _moves):
        rows = BOARD_ROWS(*(sum(board[y * 8 + x] << (2 * x) for x in range(8))
                            for y in range(8)))
        if takes_stone_count:
            return choose_ai_move(rows, len(board) - board.count(EMPTY))
        return choose_ai_move(rows)

    def start_game(color):
        ai_turn.value = color
        return move

    return start_game


def play_game(board, color, players):
    moves_by_player = {side: start_game(side) for side, (_, start_game) in players.items()}
    passes = 0
    while passes < 2 and EMPTY in board:
        moves = legal_moves(board, color)
        square = moves_by_player[color](board, moves)
        if square in moves:
            play_move(board, color, square, moves[square])
            passes = 0
        elif square == -1 and not moves:
            passes += 1
        else:
            name, _ = players[color]
            side = "black" if color == BLACK else "white"
            raise ValueError(f"{name} ({side}) returned illegal move {square}; "
                             f"legal moves: {list(moves)}")
        color = 2 - color
    return board.count(BLACK) - board.count(WHITE)


def report(label, margins):
    wins = sum(margin > 0 for margin in margins)
    draws = margins.count(0)
    losses = len(margins) - wins - draws
    score = (wins + draws / 2) / len(margins)
    print(f"{label}: games={len(margins)} W/D/L={wins}/{draws}/{losses} "
          f"score={score:.1%} mean_disc_diff={sum(margins) / len(margins):+.2f}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--starting-positions", type=int, default=64,
                        help="number of starting positions (two games each, default: 64)")
    parser.add_argument("--seed", type=int, default=0,
                        help="seed for generating starting positions (default: 0)")
    parser.add_argument("--baseline", help="opponent's othello_ai.h path or Git revision (default: corner-first greedy AI)")
    args = parser.parse_args()
    if args.starting_positions < 1:
        parser.error("--starting-positions must be positive")

    with tempfile.TemporaryDirectory(prefix="bench-othello-") as directory:
        work = Path(directory)
        try:
            candidate = "working tree", build_ai(SOURCE, work / "candidate.so")
            opponent = "corner-first greedy", lambda _color: greedy_move
            if args.baseline:
                source = Path(args.baseline)
                if not source.is_file():
                    source = work / "baseline.h"
                    source.write_bytes(subprocess.check_output(
                        ["git", "show", f"{args.baseline}:{SOURCE_IN_GIT}"],
                        cwd=SOURCE.parents[2],
                    ))
                opponent = args.baseline, build_ai(source, work / "baseline.so")

            print(f"opponent={opponent[0]} seed={args.seed} "
                  f"starting_positions={args.starting_positions} "
                  f"opening_moves={OPENING_MOVES}", flush=True)
            rng = random.Random(args.seed)
            black, white = [], []
            for position in range(1, args.starting_positions + 1):
                opening, color = random_opening(rng)
                try:
                    black.append(play_game(opening.copy(), color,
                                           {BLACK: candidate, WHITE: opponent}))
                    white.append(-play_game(opening.copy(), color,
                                            {BLACK: opponent, WHITE: candidate}))
                except ValueError as error:
                    raise ValueError(f"starting position {position}: {error}") from error
        except (AttributeError, OSError, subprocess.CalledProcessError, ValueError) as error:
            parser.exit(1, f"{parser.prog}: {error}\n")

    report("AI as black", black)
    report("AI as white", white)
    report("Total", black + white)


if __name__ == "__main__":
    main()
