// SPDX-License-Identifier: MIT
/*
 * Copyright (c) 2026 Kota UCHIDA
 */
#include "sdcard.h"

#include <stdexcept>

namespace {

constexpr uint8_t kStartToken = 0xfe;
constexpr uint32_t kCapacityUnit = 512 * 1024; // CSD Version 2.0 の仕様で決まっている容量の単位（変更不可）

// R1 レスポンスのビット
constexpr uint8_t kIdle = 0x01;
constexpr uint8_t kIllegalCommand = 0x04;
constexpr uint8_t kParameterError = 0x40;

} // namespace

SdCard::SdCard(const std::string& image_path)
  : image_(image_path, std::ios::in | std::ios::out | std::ios::binary | std::ios::ate) {
  if (!image_) {
    throw std::runtime_error("cannot open: " + image_path);
  }
  const std::streamoff size = image_.tellg();
  if (size <= 0 || size % kCapacityUnit != 0) {
    throw std::runtime_error("image size must be a multiple of 512 KiB: " + image_path);
  }
  num_blocks_ = size / kBlockSize;
}

void SdCard::select(bool selected) {
  selected_ = selected;
  out_.clear();
  in_.clear();
  state_ = kCommand;
}

uint8_t SdCard::output() const {
  return out_.empty() ? 0xff : out_.front();
}

void SdCard::input(uint8_t value) {
  if (!selected_) {
    return;
  }
  if (!out_.empty()) {
    out_.pop_front();
  }

  switch (state_) {
  case kCommand:
    if (in_.empty() && (value & 0xc0) != 0x40) {
      break; // コマンドの先頭ではない
    }
    in_.push_back(value);
    if (in_.size() == 6) {
      execute_command();
      in_.clear();
    }
    break;
  case kWaitToken:
    if (value == kStartToken) {
      state_ = kData;
    }
    break;
  case kData:
    in_.push_back(value);
    if (in_.size() == kBlockSize + 2) { // + 2 は CRC（検査しない）
      write_block();
      in_.clear();
      state_ = kCommand;
    }
    break;
  }
}

void SdCard::execute_command() {
  const int cmd = in_[0] & 0x3f;
  const uint32_t arg = in_[1] << 24 | in_[2] << 16 | in_[3] << 8 | in_[4];
  auto respond = [this](uint8_t error, std::initializer_list<uint8_t> rest = {}) {
    out_ = {0xff, static_cast<uint8_t>(error | (idle_ ? kIdle : 0))};
    out_.insert(out_.end(), rest);
  };

  switch (cmd) {
  case 0: // GO_IDLE_STATE
    idle_ = true;
    return respond(0);
  case 8: // SEND_IF_COND
    return respond(0, {0, 0, in_[3], in_[4]});
  case 41: // SD_SEND_OP_COND（ACMD41）。直前の CMD55 は確認しない。
    idle_ = false;
    return respond(0);
  case 55: // APP_CMD
    return respond(0);
  case 58: // READ_OCR。初期化後は、初期化完了と SDHC を示す上位 2 ビットが 1 になる。
    return respond(0, {static_cast<uint8_t>(idle_ ? 0x00 : 0xc0), 0xff, 0x80, 0x00});
  }
  if (idle_) { // 以降は初期化後にだけ使えるコマンド
    return respond(kIllegalCommand);
  }

  switch (cmd) {
  case 9: // SEND_CSD
    respond(0);
    return send_data(csd());
  case 16: // SET_BLOCKLEN。SDHC のブロック長は 512 バイト固定。
    return respond(0);
  case 17: // READ_SINGLE_BLOCK
  case 24: // WRITE_BLOCK
    if (arg >= num_blocks_) {
      return respond(kParameterError);
    }
    respond(0);
    if (cmd == 24) {
      write_addr_ = arg;
      state_ = kWaitToken;
    } else {
      std::vector<uint8_t> block(kBlockSize);
      image_.seekg(static_cast<std::streamoff>(arg) * kBlockSize);
      if (!image_.read(reinterpret_cast<char*>(block.data()), kBlockSize)) {
        throw std::runtime_error("failed to read the disk image");
      }
      send_data(block);
    }
    return;
  }
  respond(kIllegalCommand);
}

void SdCard::send_data(const std::vector<uint8_t>& data) {
  out_.push_back(0xff);
  out_.push_back(kStartToken);
  out_.insert(out_.end(), data.begin(), data.end());
  out_.insert(out_.end(), 2, 0x00); // CRC（計算しない）
}

std::vector<uint8_t> SdCard::csd() const {
  const uint32_t c_size = num_blocks_ / (kCapacityUnit / kBlockSize) - 1;
  std::vector<uint8_t> csd(16);
  csd[0] = 0x40; // CSD Version 2.0
  csd[5] = 0x09; // READ_BL_LEN = 9（512 バイト）
  csd[7] = c_size >> 16 & 0x3f;
  csd[8] = c_size >> 8;
  csd[9] = c_size;
  return csd;
}

void SdCard::write_block() {
  image_.seekp(static_cast<std::streamoff>(write_addr_) * kBlockSize);
  image_.write(reinterpret_cast<const char*>(in_.data()), kBlockSize);
  if (!image_.flush()) {
    throw std::runtime_error("failed to write the disk image");
  }
  out_ = {0x05}; // 書き込み成功。ビジー期間は無いものとする。
}
