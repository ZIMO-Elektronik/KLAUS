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
 * Update backend
 *
 * \file    ui/update_backend.cpp
 * \author  Jonas Gahlert
 * \date    25.06.2026
 */

#include "ui/update_backend.hpp"
#include <tinyfiledialogs/tinyfiledialogs.h>
#include "process/decup_ein/update.hpp"
#include "ui/helper/firmware_fetcher.hpp"

namespace ui {

/**
 * CTor
 *
 * \param pManager ProcessManager pointer
 */
UpdateBackend::UpdateBackend(std::shared_ptr<ProcessManager> pManager)
  : _pManager{pManager} {}

/**
 * Connect (UI)
 *
 * \param window UI handle
 */
void UpdateBackend::connect(slint::ComponentHandle<AppWindow> window) {
  _weakUi = slint::ComponentWeakHandle<AppWindow>{window};

  window->on_choose_file([this]() { this->choose_firmware(); });
  window->on_fetch_firmware([this]() { this->fetch_firmware(); });
  window->on_select_firmware(
    [this](DecoderType type) { this->select_firmware(type); });
  window->on_start_process([this]() { this->start_update(); });
  window->on_can_drop(
    [this](slint::DataTransfer transfer) { return can_drop(transfer); });
  window->on_dropped([this](slint::DataTransfer transfer) {
    if (!can_drop(transfer)) return false;

    this->_path = transfer.file_paths()->front();
    open_file(true);
    return true;
  });

  auto model{window->get_firmwares()};
  if (model == nullptr) { // Create model if it does not exist
    model = std::make_shared<slint::VectorModel<FirmwareAdapter>>();
    window->set_firmwares(model);
  }

  auto const has_file{this->_path.has_filename()};
  if (has_file) {
    window->set_has_file(true);
    window->set_decoder_type(_zsu->firmwares().front().type() == 1 ||
                                 _zsu->firmwares().front().type() == 2
                               ? DecoderType::MX
                               : DecoderType::MSMNFS);
  } else {
    window->set_has_file(false);
  }
}

/**
 * Choose file (UI)
 *
 * \details
 * Starts a blocking native file dialog and handles the result
 *
 */
void UpdateBackend::choose_firmware() {
  std::array<char const*, 1> filter_patterns{"*.zsu"};

  char const* c_path{tinyfd_openFileDialog(
    "Select a Firmware file",            // Dialog-Title
    "",                                  // Standard-path (empty == cwd)
    filter_patterns.size(),              // Filter count
    filter_patterns.data(),              // Filter array
    "Firmware collection files (*.zsu)", // Filter description
    0                                    // 0 = Only one file selectable
    )};

  // Check if the user has aborted the selection
  if (!c_path) {
    std::cout << "Selection aborted." << std::endl;
    return;
  }

  _path = std::filesystem::path{c_path};

  open_file(true);
}

/**
 * Fetches latest firmware file and open
 */
void UpdateBackend::fetch_firmware() {
  try {
    helper::FirmwareFetcher::fetch(true);
  } catch (std::exception const& e) {
    std::cerr << "Unable to fetch file. " << e.what() << std::endl;
  }
}

/**
 * Selects the downloaded firmware and opens it
 *
 * \param type Decoder type
 */
void UpdateBackend::select_firmware(DecoderType type) {
  try {
    _path = helper::FirmwareFetcher::select(type);
    open_file(false);
  } catch (std::exception const& e) {
    std::cerr << "Unable to select file. " << e.what() << std::endl;
  }
}

/**
 * Start process (UI)
 *
 * \details
 * Creates and starts a the selected process
 *
 */
void UpdateBackend::start_update() {
  /// Careful, we can only pass an empty list while the underlying process sends
  /// an entry on ID 0 in that case.
  auto decoder_ids{prepare_selected_firmware_list<true>()};

  auto const type{_zsu->firmwares().front().type()};

  if (type == 1 || type == 2) {
    // MX Firmware
    if (_pManager->emplace<process::decup_ein::Update>(_zsu))
      _pManager->execute();
    else std::cerr << "Manager is busy" << std::endl;
  } else if (type == 3) {
    // MS MN FS firmware
    EntryType entry_type{EntryType::MDU};

    if (auto ui{_weakUi.lock()}) { entry_type = (*ui)->get_entry_type(); }

    if (_pManager->emplace<process::mdu_ein::Update>(
          _zsu,
          entry_type == EntryType::MDU ? type::MDUEntryType::MDU
                                       : type::MDUEntryType::DCC_ZSU,
          std::move(decoder_ids)))
      _pManager->execute();
    else std::cerr << "Manager is busy" << std::endl;
  } else {
    std::cerr << "Unknown decoder type" << std::endl;
  }
}

/**
 * Opens and reads the file at _path
 *
 * \param local Update file is local
 */
void UpdateBackend::open_file(bool local) {
  _zsu = std::make_shared<libulf::ZSU>(_path);
  if (!_zsu->valid()) {
    // Cant read file
    std::cerr << "Unable to read file";
    _zsu.reset();
    return;
  }

  create_update_info(local);
  create_firmware_list();

  if (auto ui{_weakUi.lock()}) {
    (*ui)->set_has_file(true);
    (*ui)->set_decoder_type(_zsu->firmwares().front().type() == 1 ||
                                _zsu->firmwares().front().type() == 2
                              ? DecoderType::MX
                              : DecoderType::MSMNFS);
  }

  return;
}

/**
 * Checks if the DataTransfer contains an update file path
 *
 * \param transfer DataTransfer
 *
 * \retval true   Update file
 * \retval false  Something else
 */
bool UpdateBackend::can_drop(slint::DataTransfer transfer) {
  return (transfer.has_file_paths() && transfer.file_paths()->size() == 1 &&
          transfer.file_paths()->front().extension() == ".zsu");
}

/**
 * Creates update info and updates UI
 *
 * \param local Update file is local
 *
 * \todo In theory we could iterate since MX zsu files may supply different
 *       versions
 */
void UpdateBackend::create_update_info(bool local) {
  auto firmwares{_zsu->firmwares()};
  auto firmware{firmwares.front()};
  UpdateInfo info{};

  info.file_type = local ? FileType::Local : FileType::Online;
  info.file_name = slint::SharedString{_path.filename().u8string()};
  info.firmware_type = firmware.type() == 1   ? FirmwareType::MX
                       : firmware.type() == 2 ? FirmwareType::MX
                       : firmware.type() == 3 ? FirmwareType::MSMNFS
                                              : FirmwareType::Unknown;
  info.version_major = std::stoi(firmware.versionMajor().data());
  info.version_minor = std::stoi(firmware.versionMinor().data());

  if (auto ui{_weakUi.lock()}) { (*ui)->set_update_info(info); }
}

/**
 * Creates firmware list and updates UI
 *
 * \details
 * This iterates through all available firmwares in the ZSU file and creates a
 * lexicographically sorted list.
 *
 */
void UpdateBackend::create_firmware_list() {
  using std::operator""sv;

  auto model{std::make_shared<slint::VectorModel<FirmwareAdapter>>()};

  auto firmwares{_zsu->firmwares()};
  for (auto firmware : firmwares) {
    auto id_model{std::make_shared<slint::VectorModel<int>>()};
    auto const id{firmware.id()};

    for (uint8_t i{0u}; i < sizeof(uint32_t); i++) {
      int byte_val = static_cast<int>((id >> (i * 8)) & 0xFF);
      id_model->push_back(byte_val);
    }

    auto const type{firmware.type()};
    model->push_back(FirmwareAdapter{
      .decoder_name =
        type == 1 || type == 2 ? firmware.name()
        : type == 3
          ? firmware.name().substr(0, firmware.name().find_first_of("-") + 2uz)
          : ""sv,
      .decoder_id = id_model,
      .major_version = firmware.versionMajor(),
      .minor_version = firmware.versionMinor()});
  }

  auto filter_model{std::make_shared<slint::SortModel<FirmwareAdapter>>(
    model, [](FirmwareAdapter const& lhs, FirmwareAdapter const& rhs) {
      return std::lexicographical_compare(
        std::string_view(lhs.decoder_name).begin(),
        std::string_view(lhs.decoder_name).end(),
        std::string_view(rhs.decoder_name).begin(),
        std::string_view(rhs.decoder_name).end(),
        [](unsigned char c1, unsigned char c2) {
          return std::tolower(c1) < std::tolower(c2);
        });
    })};

  if (auto ui{_weakUi.lock()}) {
    (*ui)->set_firmwares(model);
    (*ui)->set_filtered_firmwares(filter_model);
  }
}

} // namespace ui
