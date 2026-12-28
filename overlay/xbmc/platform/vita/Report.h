/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <string>

namespace VITA
{
constexpr const char* REPORT = "ux0:data/kodi-spdw/report.txt";

/* One file with everything that helps to find a problem, without addresses, names of files and passwords. */
bool SaveReport();
std::string CleanLine(const std::string& line);
} // namespace VITA
