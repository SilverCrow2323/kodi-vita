/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once
#include "platform/posix/PlatformPosix.h"

class CPlatformVita : public CPlatformPosix
{
public:
  bool InitStageOne() override;
  bool IsConfigureAddonsAtStartupEnabled() override { return false; }
};
