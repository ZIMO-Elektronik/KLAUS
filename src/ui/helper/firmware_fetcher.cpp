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
 * Firmware fetch helper
 *
 * \file    ui/helper/firmware_fetcher.cpp
 * \author  Jonas Gahlert
 * \date    24.09.2026
 */

#include "firmware_fetcher.hpp"
#include <algorithm>
#include <format>
#include <fstream>
#include <iostream>
#include <regex>
#include <stdexcept>

namespace ui::helper {

namespace detail {

namespace dsw {

/**
 * Class start pattern, groups to <class>
 */
std::regex class_start_pattern{"^\"(?!/)(?!.*\",\".*)([^\"]*)\"$"};

/**
 * Class end pattern, groups to <class>
 */
std::regex class_end_pattern{"^\"/(?!.*\",\".*)([^\"]*)\"$"};

/**
 * Class field pattern, groups to <key>, <value>
 */
std::regex field_pattern{"^\"([^\"]*)\",\"([^\"]*)\""};

/**
 * Reads a File from given path
 *
 * \param path path to file
 *
 * \return File
 */
File read(std::filesystem::path path) {
  using std::operator""sv;

  if (!exists(path))
    throw std::filesystem::filesystem_error(
      "DSW file does not exist",
      path,
      std::make_error_code(std::errc::file_exists));

  std::ifstream fs{path};
  std::istream& input{fs};

  std::optional<DSW::Group> group{};
  std::string version{};
  std::string date{};
  std::string url{};

  std::string_view path_{url};
  std::string_view name_{url};

  File output{};

  std::string line{};
  while (std::getline(input, line)) {
    if (!line.empty() && line.back() == '\r') { line.pop_back(); }

    std::smatch words{};
    std::regex_search(line, words, class_start_pattern);
    if (!words.empty() && words.size() == 2uz) {
      // Start of a class
      if (group) throw std::format_error("Class begin inside of other class");

      auto iter{++words.begin()};         // Skip whole match
      auto const _class{(iter++)->str()}; // First submatch

      if (_class == "Decodersw"sv) group = DSW::Group::MX;
      else if (_class == "DecoderswMS"sv) group = DSW::Group::MS_MN_FS;
      else throw std::format_error("Unsupported class");

      version = "";
      date = "";
      url = "";

      continue;
    }

    std::regex_search(line, words, field_pattern);
    if (!words.empty() && words.size() == 3uz) {
      // Field of a class
      if (!group) throw std::format_error("Field defined outside of class");

      auto iter{++words.begin()};      // Skip whole match
      auto const key{(iter++)->str()}; // First submatch
      auto value{(iter++)->str()};     // Second submatch

      if (key == "Version"sv) {
        version = value;

      } else if (key == "Datum"sv) {
        date = value;

      } else if (key == "Location"sv) {
        if (!value.starts_with("https")) {
          value.insert(value.find_first_of(':'), 1u, 's');
        }
        url.insert(0uz, value);
        path_ = std::string_view{url}.substr(0uz, value.size());
        name_ = std::string_view{url}.substr(value.size());

      } else if (key == "Datei"sv) {
        url.append(value);
        path_ = std::string_view{url}.substr(0uz, url.size() - value.size());
        name_ = std::string_view{url}.substr(url.size() - value.size());

      } else throw std::format_error("Unsupported key");

      continue;
    }

    std::regex_search(line, words, class_end_pattern);
    if (!words.empty() && words.size() == 2uz) {
      // End of a class
      if (!group) throw std::format_error("Class terminator outside of class");

      auto iter{++words.begin()};         // Skip whole match
      auto const class_{(iter++)->str()}; // First submatch

      switch (*group) {
        case DSW::Group::MX:
          if (class_ != "Decodersw"sv)
            throw std::format_error(
              "Class terminator does not match current class");
          break;

        case DSW::Group::MS_MN_FS:
          if (class_ != "DecoderswMS"sv)
            throw std::format_error(
              "Class terminator does not match current class");
          break;

        default: throw std::format_error("Unsupported class terminator");
      }

      output.dsws.push_back(DSW{
        .group = *group,
        .version = std::move(version),
        .date = std::move(date),
        .url = std::move(url),
        .path = path_,
        .name = name_,
      });
      group.reset();

      continue;
    }

    throw std::format_error("Unrecognized line format");
  }

  return output;
}
} // namespace dsw

namespace curl {

/**
 * CTor
 *
 * \note
 * Initializes a curl handle
 */
Easy::Easy() { curl = curl_easy_init(); }

/**
 * DTor
 *
 * \note
 * Deletes the curl handle
 */
Easy::~Easy() {
  curl_easy_cleanup(curl);
  curl = nullptr;
}

/**
 * Fetches a file from the given url to path
 *
 * \param path  File path
 * \param url   Remote url
 */
void Easy::fetch(std::filesystem::path path, std::string_view url) {
  auto fp = fopen(path.string().data(), "wb");
  if (!fp)
    throw std::runtime_error(
      std::format("Unable to open file [{}]", path.string()));

  curl_easy_setopt(curl, CURLOPT_URL, url.data());
  curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, CURLSSLOPT_NATIVE_CA);
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_fn);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, fp);
  auto const res = curl_easy_perform(curl);
  if (res != CURLE_OK) {
    std::cerr << "Curl error: " << res << std::endl;
    throw std::domain_error{std::format("Unable to fetch URL [{}]", url)};
  }
  fclose(fp);
}

/**
 * Writes to file buffer
 *
 * \param ptr     Write data
 * \param size    Write data size
 * \param nmemb   Remaining data?
 * \param stream  Stream to write into
 *
 * \return size_t Amount of data written
 */
size_t Easy::write_fn(void* ptr, size_t size, size_t nmemb, FILE* stream) {
  return fwrite(ptr, size, nmemb, stream);
}

} // namespace curl

} // namespace detail

/**
 * Selects the downloaded update mathing the given type
 *
 * \note
 * If no matching update is found, the latest matching is downloaded
 *
 * \param type
 * \return std::filesystem::path
 */
std::filesystem::path FirmwareFetcher::select(DecoderType type) {
  switch (type) {
    case DecoderType::MSMNFS: return selectMS();
    case DecoderType::MX: return selectMX();
    default:
      throw std::runtime_error(
        "Attempted to select an unknown decoder firmware type");
  }
}

/**
 * Fetches all online firmwares
 *
 * \param force_fetch if `true`, re-fetches existing
 */
void FirmwareFetcher::fetch(bool force_fetch) {
  fetchInfo();
  if (force_fetch) {
    selectMS();
    selectMX();
  } else {
    fetchMS();
    fetchMX();
  }
}

/**
 * Sets up the fetcher
 *
 * \note
 * Fancy words for `creates a cache dir`
 */
void FirmwareFetcher::setup() {
  std::filesystem::path cache_dir_path{detail::cache_dir()};
  std::filesystem::create_directory(cache_dir_path);
}

/**
 * Gets the online MS firmware
 *
 * \note
 * If none has been downloaded, the latest firmware is fetched
 *
 * \return Path to firmware file
 */
std::filesystem::path FirmwareFetcher::selectMS() {
  auto const dsw{getInfo(detail::dsw::DSW::Group::MS_MN_FS)};
  std::filesystem::path zsu_path{detail::cache_dir() / dsw.name};

  if (!std::filesystem::exists(zsu_path)) fetchMS();

  return zsu_path;
}

/**
 * Gets the online MX firmware
 *
 * \note
 * If none has been downloaded, the latest firmware is fetched
 *
 * \return Path to firmware file
 */
std::filesystem::path FirmwareFetcher::selectMX() {
  auto const dsw{getInfo(detail::dsw::DSW::Group::MX)};
  std::filesystem::path zsu_path{detail::cache_dir() / dsw.name};

  if (!std::filesystem::exists(zsu_path)) fetchMX();

  return zsu_path;
}

/**
 * Fetches the latest online MS firmware
 *
 * \return Path to firmware file
 */
std::filesystem::path FirmwareFetcher::fetchMS() {
  setup();
  auto const dsw{getInfo(detail::dsw::DSW::Group::MS_MN_FS)};

  std::filesystem::path zsu_path{detail::cache_dir() / dsw.name};

  detail::curl::Easy easy{};

  easy.fetch(zsu_path, dsw.url);

  return zsu_path;
}

/**
 * Fetches the latest online MX firmware
 *
 * \return Path to firmware file
 */
std::filesystem::path FirmwareFetcher::fetchMX() {
  setup();
  auto const dsw{getInfo(detail::dsw::DSW::Group::MX)};

  std::filesystem::path zsu_path{detail::cache_dir() / dsw.name};

  detail::curl::Easy easy{};

  easy.fetch(zsu_path, dsw.url);

  return zsu_path;
}

/**
 * Fetches the online version info
 *
 * \return Path to version info file
 */
std::filesystem::path FirmwareFetcher::fetchInfo() {
  setup();
  std::filesystem::path dsw_file_path{
    detail::dsw_version_path(detail::cache_dir())};

  detail::curl::Easy easy{};

  easy.fetch(dsw_file_path, detail::dsw_version_url);

  return dsw_file_path;
}

/**
 * Gets an info from a version info file
 *
 * \note
 * If none is found, the file is fetched from its url
 *
 * \param group Group to get
 *
 * \throws runtime_error  If the file does not contain the given group
 *
 * \return Selected Info
 */
detail::dsw::DSW FirmwareFetcher::getInfo(detail::dsw::DSW::Group group) {
  std::filesystem::path dsw_file_path{
    detail::dsw_version_path(detail::cache_dir())};

  if (!std::filesystem::exists(dsw_file_path)) fetchInfo();

  auto const file{detail::dsw::read(dsw_file_path)};
  auto const dsw{std::ranges::find_if(
    file.dsws, [group](auto const& dsw) { return dsw.group == group; })};

  if (dsw == file.dsws.end())
    throw std::runtime_error("Fetched file does not contain selected group");

  return *dsw;
}

} // namespace ui::helper
