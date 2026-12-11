/**
 * Copyright (C) 2026 ZIMO Elektronik
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published
 * by the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://gnu.org>.
 *
 *
 *
 *
 *
 * DECUP_EIN SoundLoad process
 *
 * \file    process/decup_ein/soundload.cpp
 * \author  Jonas Gahlert
 * \date    18.11.2026
 */

#include "soundload.hpp"
#include <iostream>
#include <thread>
#include "process/process_error.hpp"
#include "type/step.hpp"

namespace process::decup_ein {

SoundLoad::SoundLoad(std::filesystem::path path)
  : _zpp{std::make_shared<libulf::ZPP>(path)} {}

SoundLoad::SoundLoad(std::shared_ptr<libulf::ZPP> zpp) : _zpp{zpp} {}

SoundLoad::~SoundLoad() { disconnect(); }

bool SoundLoad::execute() {
  if (_zpp == nullptr || !_zpp->valid() || !connect()) { return false; }

  _process = std::async([this]() { return this->load(); });
  return true;
}

void SoundLoad::load() {
  try {
    try {
      ping();
      mode();
      enter();
      setup();
      erase();
      write();
      writeCVs();
    } catch (process_error const& e) {
      std::cerr << e.what() << std::endl;
      _abort = true;
      pushUI(static_cast<type::ProcessUpdate>(e));
    }
    end();
    reset();
  } catch (libulf::ulf_error const& u) {
    // We catch the timeout seperately because of a bug with the KLUG
    std::cerr << u.what() << std::endl;

    if (!_abort) pushUI({.id = type::MessageID::Done, .payload = true});

  } catch (std::exception const& e) {
    std::cerr << e.what() << std::endl;
    pushUI({.id = type::MessageID::AbortUnresponsive, .payload = true});
  }
}

void SoundLoad::mode() {
  checkAbort();

  pushUI({.id = type::MessageID::Start});

  if (!_lib.com().decup_ein() || (_lib.setRTS(true) != libulf::Error::ok) ||
      (_lib.setDTR(true) != libulf::Error::ok))
    throw process_error{{.id = type::MessageID::AbortInit, .payload = true},
                        "Unable to change mode"};
}

void SoundLoad::enter() {
  checkAbort();

  pushUI({.id = type::MessageID::Init});

  if (!_lib.decup_ein().enterZPP())
    throw process_error{{.id = type::MessageID::AbortInit, .payload = true},
                        "Unable to reset decoder"};
}

void SoundLoad::setup() {
  checkAbort();

  try {
    for (int i{0}; i < 2; i++) _lib.decup_ein().cvRead(7u);
    for (int i{0}; i < 2; i++) _lib.decup_ein().zppDecoderId();
    for (int i{0}; i < 2; i++) _lib.decup_ein().cvRead(6u);
  } catch (libulf::ulf_error const& e) {
    std::cerr << e.what() << std::endl;
    throw process_error{
      {.id = type::MessageID::AbortDecoderSearch, .payload = true},
      "No response from decoder"};
  }
}

void SoundLoad::erase() {
  checkAbort();

  pushUI({.id = type::MessageID::EraseFlash});

  if (!_lib.decup_ein().zppEraseFlash())
    throw process_error{
      {.id = type::MessageID::AbortFlashErase, .payload = true},
      "Unable to erase decoder flash"};
}

void SoundLoad::write() {
  auto const block_count{_zpp->blockCount()};

  for (unsigned int index{0u}; index < block_count; index++) {
    checkAbort();

    pushUI({.id = type::MessageID::WriteFlash,
            .progress = static_cast<double>(index + 1.0) /
                        static_cast<double>(block_count)});

    int tries{0};
    do { // Retry up to 3 times
      if (_lib.decup_ein().zppWriteFlash(*_zpp, static_cast<uint32_t>(index)))
        break;
    } while (++tries < 3);

    if (tries >= 3)
      throw process_error{
        {.id = type::MessageID::AbortFlashWrite, .payload = true},
        "Max retries reached"};
  }
}

void SoundLoad::writeCVs() {
  auto const cvs{_zpp->cvs()};
  for (auto const cv : cvs)
    if (!_lib.decup_ein().cvWrite(cv.address, cv.value))
      throw process_error{
        {.id = type::MessageID::AbortFlashWrite, .payload = true},
        "Unable to write CVs"};
}

void SoundLoad::end() {
  _lib.setRTS(false);
  _lib.setDTR(false);
}

void SoundLoad::checkAbort() {
  if (_abort)
    throw process_error{{.id = type::MessageID::Abort, .payload = true},
                        "Process Aborted"};
}

} // namespace process::decup_ein
