/*
 *  Codi on Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "Report.h"

#include "ServiceBroker.h"
#include "Tweaks.h"
#include "addons/AddonManager.h"
#include "addons/Skin.h"
#include "addons/addoninfo/AddonInfo.h"

#include <cstdio>
#include <vector>

#include <spdlog/spdlog.h>

#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/sysmem.h>

namespace
{
void Tail(FILE* out, const char* title, const char* path, long size)
{
  fprintf(out, "\n\n===== %s =====\n", title);
  FILE* f = fopen(path, "rb");
  if (!f)
  {
    fputs("(none)\n", out);
    return;
  }
  fseek(f, 0, SEEK_END);
  const long all = ftell(f);
  bool cut = all > size;
  fseek(f, cut ? all - size : 0, SEEK_SET);
  if (cut)
    fprintf(out, "(last %ld KB of %ld)\n", size / 1024, all / 1024);
  std::string line;
  int c;
  while ((c = fgetc(f)) != EOF)
  {
    if (c != '\n' && line.size() < 2000)
    {
      if (c != '\r')
        line += static_cast<char>(c);
      continue;
    }
    if (!cut) // the first one is not whole
      fprintf(out, "%s\n", VITA::CleanLine(line).c_str());
    cut = false;
    line = c == '\n' ? "" : std::string(1, static_cast<char>(c));
  }
  if (!line.empty())
    fprintf(out, "%s\n", VITA::CleanLine(line).c_str());
  fclose(f);
}
} // namespace

bool VITA::SaveReport()
{
  spdlog::apply_all([](const std::shared_ptr<spdlog::logger>& l) { l->flush(); });
  FILE* out = fopen(REPORT, "wb");
  if (!out)
    return false;
  SceKernelSystemSwVersion fw{};
  fw.size = sizeof(fw);
  sceKernelGetSystemSwVersion(&fw);
  fprintf(out, "Codi on Vita, build " SPDW_BUILD " (Kodi 21.3)\nFirmware %.7s, model 0x%X\n", fw.versionString,
          static_cast<unsigned>(sceKernelGetModelForCDialog()));
  if (g_SkinInfo)
    fprintf(out, "Skin %s\n", g_SkinInfo->ID().c_str());
  fputs("Addresses, names of files and passwords were taken out. Read it before you share it.\n", out);
  Tail(out, "Settings of the SELECT menu", "ux0:data/kodi-spdw/tweaks.ini", 4096);
  fputs("\n\n===== Add-ons that were installed =====\n", out);
  ADDON::VECADDONS all;
  CServiceBroker::GetAddonMgr().GetInstalledAddons(all);
  for (const auto& a : all)
    if (CServiceBroker::GetAddonMgr().CanUninstall(a))
      fprintf(out, "%s %s%s\n", a->ID().c_str(), a->Version().asString().c_str(),
              CServiceBroker::GetAddonMgr().IsAddonDisabled(a->ID()) ? " (off)" : "");
  Tail(out, "Start and memory, this session", "ux0:data/kodi-spdw/boot.log", 48 * 1024);
  Tail(out, "Start and memory, the session before", "ux0:data/kodi-spdw/boot.old.log", 32 * 1024);
  Tail(out, "Updates", "ux0:data/kodi-spdw/update.log", 8 * 1024);
  Tail(out, "Python and libraries", "ux0:data/kodi-spdw/stderr.log", 8 * 1024);
  Tail(out, "kodi.log, this session", "ux0:data/kodi-spdw/temp/kodi.log", 96 * 1024);
  Tail(out, "kodi.old.log, the session before", "ux0:data/kodi-spdw/temp/kodi.old.log", 48 * 1024);
  return fclose(out) == 0;
}
