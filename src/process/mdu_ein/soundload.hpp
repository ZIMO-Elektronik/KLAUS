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
 * SoundLoad process
 *
 * \file    process/mdu_ein/soundload.hpp
 * \author  Jonas Gahlert
 * \date    21.09.2026
 */

#pragma once

#include <functional>
#include <ulf/cpp/libulf.hpp>
#include <vector>
#include "process/base.hpp"
#include "type/load_code.hpp"
#include "type/step.hpp"

namespace process::mdu_ein {

/**
 * SoundLoad process
 *
 * \details
 * This class handles the MDU SoundLoad as a background process. Each stage of
 * the process is represented by a pair of *Action and *Result methods. Each
 * Action sets its corresponding Result handler, where the Resulthandler is
 * called from the LibULF callback after each transfer.
 *
 * The process can be started using \ref SoundLoad::execute and aborted using
 * \ref SoundLoad::abort, which will quit the event loop AFTER the next result
 * is available. To change this behaviour, the LibULF interface needs to be
 * extended with an abort function.
 *
 * \note
 * The process itself is designed as an eventloop. The Action starts a transfer,
 * Result handles the result once it is available and either calls the next
 * Action or exits.
 *
 * \todo SoundLoad needs to be able to take a ZPP instance by shared_ptr.
 *
 */
struct SoundLoad : public Base {
  SoundLoad(std::filesystem::path path, std::optional<type::LoadCode> lc);
  SoundLoad(std::shared_ptr<libulf::ZPP> zpp, std::optional<type::LoadCode> lc);
  virtual ~SoundLoad();

  virtual bool execute() override;

private:
  void load();

  void mode();
  void enter();
  void config();
  void search();
  void programLc();
  void init();
  void erase();
  void write();
  void end();
  void exit();

  void lifeSign();

  void checkAbort();

  std::shared_ptr<libulf::ZPP> _zpp; ///< ZPP instance
  std::optional<std::array<uint8_t, 4u>> _lc{};

  int _err_cnt{0}; ///< Consecutive error counter
};

} // namespace process::mdu_ein
