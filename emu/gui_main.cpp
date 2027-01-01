// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 *
 * BuntanPC 全体のエミュレータの GUI 版
 */
#include "system.h"
#include "sericon.h"
#include "speaker.h"

#include <SDL.h>

#include <algorithm>
#include <cstdint>
#include <deque>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

const char kUsage[] =
  "usage: buntanpc-gui [--fast] PMEM_HEX DMEM_HEX SD_IMAGE\n"
  "\n"
  "PMEM_HEX と DMEM_HEX をメモリに書き込み、SD_IMAGE を SD カードとして起動する。\n"
  "SD_IMAGE には、動作中の書き込みがそのまま反映される。\n"
  "--fast を付けると、MCU を C++ の実装で動かす高速版を使う。\n";

// sericon のフォント。Makefile が hankaku.txt から生成する。
constexpr int kFontWidth = 8, kFontHeight = 16;
const uint8_t kFont[256 * kFontHeight] = {
#include "font.inc"
};

void check_sdl(bool ok) {
  if (!ok) {
    throw std::runtime_error(std::string("SDL: ") + SDL_GetError());
  }
}

// キーの押下と解放を、USB キーボードのレポートに変換する
class Keyboard {
public:
  void update(SDL_Scancode code, bool pressed) {
    // SDL のスキャンコードは、USB HID のキーコードと同じ値である
    if (code >= SDL_SCANCODE_LCTRL && code <= SDL_SCANCODE_RGUI) {
      const uint8_t bit = 1 << (code - SDL_SCANCODE_LCTRL);
      modifiers_ = pressed ? modifiers_ | bit : modifiers_ & ~bit;
    } else if (code >= SDL_SCANCODE_A && code < SDL_SCANCODE_LCTRL) {
      const auto it = std::find(keys_.begin(), keys_.end(), code);
      if (pressed && it == keys_.end()) {
        keys_.push_back(code);
      } else if (!pressed && it != keys_.end()) {
        keys_.erase(it);
      }
    } else {
      return;
    }

    uint64_t report = modifiers_;
    for (size_t i = 0; i < keys_.size() && i < 6; ++i) { // レポートに入るのは 6 キーまで
      report |= static_cast<uint64_t>(keys_[i]) << 8 * (i + 2);
    }
    reports_.push_back(report);
  }

  // 実機の時間で 1 ミリ秒ごとに呼ぶ。
  // 短い間に続いた変化を取りこぼさないよう、間隔を空けて 1 つずつ送る。
  void send_1ms(System& system) {
    if (wait_ms_ > 0) {
      --wait_ms_;
    } else if (!reports_.empty()) {
      system.key_report(reports_.front());
      reports_.pop_front();
      wait_ms_ = kReportIntervalMs - 1;
    }
  }

private:
  static constexpr int kReportIntervalMs = 10;

  uint8_t modifiers_ = 0;
  std::vector<uint8_t> keys_; // 押されているキー（押した順）
  std::deque<uint64_t> reports_;
  int wait_ms_ = 0;
};

// sericon の描画回路（top.veryl の pixel_color など）と同じ画像を作り、ウィンドウに表示する
class Window {
public:
  Window() {
    window_ = SDL_CreateWindow("BuntanPC", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
                               kWidth, kHeight, SDL_WINDOW_RESIZABLE);
    check_sdl(window_);
    renderer_ = SDL_CreateRenderer(window_, -1, 0);
    check_sdl(renderer_);
    check_sdl(SDL_RenderSetLogicalSize(renderer_, kWidth, kHeight) == 0); // 縦横比を保って拡大縮小する
    texture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING,
                                 kWidth, kHeight);
    check_sdl(texture_);
  }

  // 残りの資源は SDL_Quit() が解放する
  Window(const Window&) = delete;
  Window& operator=(const Window&) = delete;

  void draw(const Screen& screen, bool cursor_on) {
    std::fill(pixels_.begin(), pixels_.end(), screen.color_bg);
    for (int line = 0; line < Screen::kLines; ++line) {
      // ステータスラインは上端に詰めて表示し、下に区切り線を引く
      const int y = line == 0 && screen.statusline ? 0 : kTopMargin + kFontHeight * line;
      for (int column = 0; column < Screen::kColumns; ++column) {
        // 最上段のカーソルは、描画回路と同様に表示しない
        const bool cursor = cursor_on && screen.cursor_visible && line > 0
          && line == screen.cursor_line && column == screen.cursor_column;
        draw_cell(kFontWidth * column, y, screen.cells[line][column], cursor, screen.color_fg);
      }
    }
    if (screen.statusline) {
      std::fill_n(pixels_.begin() + kWidth * (kFontHeight + 1), kWidth, screen.color_fg);
    }

    SDL_UpdateTexture(texture_, nullptr, pixels_.data(), kWidth * sizeof(pixels_[0]));
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
    SDL_RenderCopy(renderer_, texture_, nullptr, nullptr);
    SDL_RenderPresent(renderer_);
  }

private:
  static constexpr int kWidth = 1024, kHeight = 600, kTopMargin = 4;
  static_assert(kWidth == kFontWidth * Screen::kColumns);
  static_assert(kHeight >= kTopMargin + kFontHeight * Screen::kLines);

  void draw_cell(int left, int top, uint8_t c, bool cursor, uint32_t color) {
    for (int y = 0; y < kFontHeight; ++y) {
      // 描画回路が使うのは、フォントの前半の 128 文字だけである
      const uint8_t bits = cursor ? 0xff : kFont[(c & 0x7f) * kFontHeight + y];
      for (int x = 0; x < kFontWidth; ++x) {
        if (bits >> (kFontWidth - 1 - x) & 1) {
          pixels_[kWidth * (top + y) + left + x] = color;
        }
      }
    }
  }

  SDL_Window* window_;
  SDL_Renderer* renderer_;
  SDL_Texture* texture_;
  std::vector<uint32_t> pixels_ = std::vector<uint32_t>(kWidth * kHeight);
};

// 圧電スピーカの音を鳴らす。音声デバイスが使えなければ何もしない。
class SoundPlayer {
public:
  SoundPlayer() {
    SDL_AudioSpec spec = {};
    spec.freq = Speaker::kSampleRate;
    spec.format = AUDIO_S16SYS;
    spec.channels = 1;
    spec.samples = 512;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
      device_ = SDL_OpenAudioDevice(nullptr, 0, &spec, nullptr, 0);
    }
    if (device_ == 0) {
      std::cerr << "warning: 音を鳴らせません: " << SDL_GetError() << "\n";
      return;
    }
    SDL_PauseAudioDevice(device_, 0);
  }

  void play(const std::vector<int16_t>& samples) {
    if (device_ == 0) {
      return;
    }
    // 再生が遅れているときは、無音の部分を省いて追いつく。大きく遅れたら音も捨てる。
    const uint32_t queued_ms = SDL_GetQueuedAudioSize(device_) / kBytesPerMs;
    const bool silent = std::all_of(samples.begin(), samples.end(), [](int16_t v) { return v == 0; });
    if (queued_ms < (silent ? 50 : 500)) {
      SDL_QueueAudio(device_, samples.data(), samples.size() * sizeof(samples[0]));
    }
  }

private:
  static constexpr int kBytesPerMs = Speaker::kSampleRate / 1000 * sizeof(int16_t);

  SDL_AudioDeviceID device_ = 0;
};

void run(System& system) {
  constexpr uint64_t kFrameMs = 16;
  constexpr uint64_t kMaxDelayMs = 100;
  constexpr uint64_t kCursorBlinkMs = 500;

  Window window;
  SoundPlayer player;
  Keyboard keyboard;
  SDL_StopTextInput(); // 日本語入力などにキーを奪われないようにする

  uint64_t elapsed_ms = 0;              // 動かした時間（実機の時間）
  uint64_t start_at = SDL_GetTicks64(); // elapsed_ms が 0 になる時刻
  while (true) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      if (event.type == SDL_QUIT) {
        return;
      }
      if ((event.type == SDL_KEYDOWN || event.type == SDL_KEYUP) && !event.key.repeat) {
        keyboard.update(event.key.keysym.scancode, event.type == SDL_KEYDOWN);
      }
    }

    // 現在時刻に追いつくまで動かす。実機より遅い環境でも、画面とキー入力の処理を続ける。
    const uint64_t frame_at = SDL_GetTicks64();
    while (start_at + elapsed_ms < frame_at && SDL_GetTicks64() < frame_at + kFrameMs) {
      keyboard.send_1ms(system);
      system.run_1ms();
      player.play(system.sound());
      ++elapsed_ms;
    }
    if (start_at + elapsed_ms + kMaxDelayMs < frame_at) {
      start_at = frame_at - elapsed_ms; // 小さな遅れは後で取り戻すが、大きく遅れたら諦める
    }

    window.draw(system.screen(), elapsed_ms / kCursorBlinkMs % 2 == 1);

    const uint64_t now = SDL_GetTicks64();
    if (now < frame_at + kFrameMs) {
      SDL_Delay(frame_at + kFrameMs - now);
    }
  }
}

} // namespace

int main(int argc, char** argv) {
  const bool fast = argc >= 2 && std::string(argv[1]) == "--fast";
  if (fast) {
    --argc;
    ++argv;
  }
  if (argc != 4) {
    std::cerr << kUsage;
    return 1;
  }
  int status = 0;
  try {
    const std::unique_ptr<System> system =
      (fast ? make_fast_system : make_rtl_system)(argv[1], argv[2], argv[3]);
    check_sdl(SDL_Init(SDL_INIT_VIDEO) == 0);
    run(*system);
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    status = 1;
  }
  SDL_Quit();
  return status;
}
