/*
 * Kodi Vita: offer to get the Widevine module when it is missing.
 *
 * Copyright 2026 Kodi Vita contributors
 * Licensed under the GNU General Public License version 2.
 */
#pragma once

#include <string>

namespace vitacdm
{

/**
 * Called as a stream that needs Widevine is opened, on the player's thread.
 * Where dir has no module, ask the user whether to download Google's
 * (runtime/cdm_fetch.h), and show how far it is until it is there.
 *
 * Nothing is downloaded unless the user says yes. If they stop it, what was
 * downloaded is kept, and the next time carries on from there.
 *
 * \param[out] downloaded set where it was downloaded just now
 * \return whether the module is there
 */
bool GetModule(std::string dir, bool& downloaded);

/**
 * For a module just downloaded that does not load: memory for it is kept
 * only as Kodi starts (cdm_reserve.h).
 */
void SayRestart();

} // namespace vitacdm
