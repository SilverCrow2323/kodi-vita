/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

/* Aggiornamento all'avvio: repository, add-on, dipendenze e codice Python, prima che Kodi si apra.
 * Cosi' durante l'uso non resta niente da fare in sottofondo. Si sceglie dal menu SELECT. */
namespace VITA
{
void StartupUpdate();       // prima di caricare la skin
void StartupUpdateFinish(); // dopo l'avvio dei servizi: aspetta i canali TV
} // namespace VITA
