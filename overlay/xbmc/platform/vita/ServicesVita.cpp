/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

/* Servizi di sistema: CPU, GPU, memoria, rete, dischi, energia, GUID. */
#include "ServicesVita.h"

#include "BootLog.h"
#include "ServiceBroker.h"
#include "platform/MessagePrinter.h"
#include "network/Network.h"
#include "powermanagement/IPowerSyscall.h"
#include "storage/IStorageProvider.h"
#include "storage/discs/IDiscDriveHandler.h"
#include "utils/CPUInfo.h"
#include "utils/GpuInfo.h"
#include "utils/MemUtils.h"
#include "utils/StringUtils.h"

#include <array>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ostream>
#include <stdexcept>
#include <vector>

#include <crossguid/guid.hpp>
#include <malloc.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/rng.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/net/netctl.h>
#include <psp2/power.h>
#include <sys/statvfs.h>

namespace
{
class CCPUInfoVita : public CCPUInfo
{
public:
  CCPUInfoVita()
  {
    m_cpuCount = 3; // il quarto core e' riservato al sistema
    m_cpuModel = "ARM Cortex-A9 (PS Vita)";
    m_cpuVendor = "ARM";
    m_cpuHardware = "CXD5315GG";
    m_cpuFeatures = CPU_FEATURE_NEON;
    m_lastUsedPercentage = 0;
    for (int i = 0; i < m_cpuCount; i++)
    {
      CoreInfo core;
      core.m_id = i;
      m_cores.push_back(core);
    }
  }
  bool SupportsCPUUsage() const override { return false; }
  int GetUsedPercentage() override { return 0; }
  float GetCPUFrequency() override { return static_cast<float>(scePowerGetArmClockFrequency()); }
  bool GetTemperature(CTemperature& temperature) override { return false; }
};

class CGPUInfoVita : public CGPUInfo
{
  bool GetGPUPlatformTemperature(CTemperature& temperature) const override { return false; }
  bool GetGPUTemperatureFromCommand(CTemperature& temperature, const std::string& cmd) const override
  {
    return false;
  }
};

std::string NetInfo(int code)
{
  SceNetCtlInfo info;
  std::memset(&info, 0, sizeof(info));
  if (sceNetCtlInetGetInfo(code, &info) < 0)
    return "";
  switch (code)
  {
    case SCE_NETCTL_INFO_GET_IP_ADDRESS:
      return info.ip_address;
    case SCE_NETCTL_INFO_GET_NETMASK:
      return info.netmask;
    case SCE_NETCTL_INFO_GET_DEFAULT_ROUTE:
      return info.default_route;
    case SCE_NETCTL_INFO_GET_PRIMARY_DNS:
      return info.primary_dns;
    case SCE_NETCTL_INFO_GET_SECONDARY_DNS:
      return info.secondary_dns;
    default:
      return "";
  }
}

class CNetworkInterfaceVita : public CNetworkInterface
{
public:
  bool IsEnabled() const override { return true; }
  bool IsConnected() const override
  {
    int state = 0;
    return sceNetCtlInetGetState(&state) >= 0 && state == SCE_NETCTL_STATE_CONNECTED;
  }
  std::string GetMacAddress() const override
  {
    char m[6];
    GetMacAddressRaw(m);
    const auto* u = reinterpret_cast<const unsigned char*>(m);
    return StringUtils::Format("{:02X}:{:02X}:{:02X}:{:02X}:{:02X}:{:02X}", u[0], u[1], u[2], u[3],
                               u[4], u[5]);
  }
  void GetMacAddressRaw(char rawMac[6]) const override
  {
    SceNetEtherAddr mac{};
    sceNetGetMacAddress(&mac, 0);
    std::memcpy(rawMac, mac.data, 6);
  }
  bool GetHostMacAddress(unsigned long host, std::string& mac) const override { return false; }
  std::string GetCurrentIPAddress() const override { return NetInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS); }
  std::string GetCurrentNetmask() const override { return NetInfo(SCE_NETCTL_INFO_GET_NETMASK); }
  std::string GetCurrentDefaultGateway() const override
  {
    return NetInfo(SCE_NETCTL_INFO_GET_DEFAULT_ROUTE);
  }
};

class CNetworkVita : public CNetworkBase
{
public:
  CNetworkVita() { m_list.push_back(&m_wifi); }
  std::vector<CNetworkInterface*>& GetInterfaceList() override { return m_list; }
  bool PingHost(unsigned long host, unsigned int timeout_ms) override { return false; }
  std::vector<std::string> GetNameServers() override
  {
    std::vector<std::string> out;
    for (int code : {SCE_NETCTL_INFO_GET_PRIMARY_DNS, SCE_NETCTL_INFO_GET_SECONDARY_DNS})
    {
      const std::string s = NetInfo(code);
      if (!s.empty() && s != "0.0.0.0")
        out.push_back(s);
    }
    return out;
  }

private:
  CNetworkInterfaceVita m_wifi;
  std::vector<CNetworkInterface*> m_list;
};

struct Drive
{
  const char* path;
  const char* name;
};
constexpr Drive DRIVES[] = {{"ux0:/", "Memoria principale (ux0)"},
                            {"uma0:/", "Memoria secondaria (uma0)"},
                            {"imc0:/", "Memoria interna (imc0)"},
                            {"xmc0:/", "Memory card (xmc0)"},
                            {"grw0:/", "Scheda gioco (grw0)"}};

bool Present(const char* path)
{
  SceIoStat st;
  return sceIoGetstat(path, &st) >= 0;
}

class CStorageVita : public IStorageProvider
{
public:
  void Initialize() override {}
  void Stop() override {}
  void GetLocalDrives(VECSOURCES& drives) override
  {
    for (const auto& d : DRIVES)
    {
      if (!Present(d.path))
        continue;
      CMediaSource share;
      share.strPath = d.path;
      share.strName = d.name;
      share.m_iDriveType = CMediaSource::SOURCE_TYPE_LOCAL;
      share.m_ignore = true;
      drives.push_back(share);
    }
  }
  void GetRemovableDrives(VECSOURCES& drives) override {}
  bool Eject(const std::string& mountpath) override { return false; }
  std::vector<std::string> GetDiskUsage() override
  {
    std::vector<std::string> out;
    for (const auto& d : DRIVES)
    {
      struct statvfs s;
      if (Present(d.path) && statvfs(d.path, &s) == 0)
        out.push_back(StringUtils::Format(
            "{}: {} / {} MB liberi", d.name,
            static_cast<uint64_t>(s.f_bfree) * s.f_bsize / 1048576,
            static_cast<uint64_t>(s.f_blocks) * s.f_bsize / 1048576));
    }
    return out;
  }
  bool PumpDriveChangeEvents(IStorageEventsCallback* callback) override { return false; }
};

class CDiscDriveVita : public IDiscDriveHandler
{
public:
  DriveState GetDriveState(const std::string& devicePath) override { return DriveState::NONE; }
  TrayState GetTrayState(const std::string& devicePath) override { return TrayState::UNDEFINED; }
  void EjectDriveTray(const std::string& devicePath) override {}
  void CloseDriveTray(const std::string& devicePath) override {}
  void ToggleDriveTray(const std::string& devicePath) override {}
};

class CPowerVita : public CPowerSyscallWithoutEvents
{
public:
  bool Powerdown() override { return scePowerRequestStandby() >= 0; }
  bool Suspend() override
  {
    CPowerSyscallWithoutEvents::Suspend();
    return scePowerRequestSuspend() >= 0;
  }
  bool Hibernate() override { return false; }
  bool Reboot() override { return scePowerRequestColdReset() >= 0; }
  bool CanPowerdown() override { return true; }
  bool CanSuspend() override { return true; }
  bool CanHibernate() override { return false; }
  bool CanReboot() override { return true; }
  int BatteryLevel() override
  {
    const int level = scePowerGetBatteryLifePercent();
    return level < 0 ? 0 : level;
  }
};
} // namespace

void VITA::RegisterServices()
{
  IPowerSyscall::RegisterPowerSyscall([]() -> IPowerSyscall* { return new CPowerVita(); });
}

std::shared_ptr<CCPUInfo> CCPUInfo::GetCPUInfo()
{
  return std::make_shared<CCPUInfoVita>();
}

std::unique_ptr<CGPUInfo> CGPUInfo::GetGPUInfo()
{
  return std::make_unique<CGPUInfoVita>();
}

std::unique_ptr<CNetworkBase> CNetworkBase::GetNetwork()
{
  return std::make_unique<CNetworkVita>();
}

std::unique_ptr<IStorageProvider> IStorageProvider::CreateInstance()
{
  return std::make_unique<CStorageVita>();
}

std::shared_ptr<IDiscDriveHandler> IDiscDriveHandler::CreateInstance()
{
  return std::make_shared<CDiscDriveVita>();
}

extern "C" int _newlib_heap_size_user;

namespace KODI::MEMORY
{
void* AlignedMalloc(size_t s, size_t alignTo)
{
  // nullptr invece di un'eccezione: chi chiama rinuncia a un'immagine o a un pacchetto, Kodi resta aperto
  return memalign(alignTo, s);
}

void AlignedFree(void* p)
{
  free(p);
}

void GetMemoryStatus(MemoryStatus* buffer)
{
  if (!buffer)
    return;
  const struct mallinfo heap = mallinfo();
  buffer->totalPhys = _newlib_heap_size_user;
  buffer->availPhys = _newlib_heap_size_user - heap.uordblks; // spazio libero dello heap di Kodi
}
} // namespace KODI::MEMORY

void CMessagePrinter::DisplayMessage(const std::string& message)
{
  vita_bootlog("%s", message.c_str());
}

void CMessagePrinter::DisplayWarning(const std::string& warning)
{
  vita_bootlog("WARNING: %s", warning.c_str());
}

void CMessagePrinter::DisplayError(const std::string& error)
{
  vita_bootlog("ERROR: %s", error.c_str());
}

void CMessagePrinter::DisplayHelpMessage(const std::vector<std::pair<std::string, std::string>>& help)
{
}

/* crossguid richiede libuuid: qui i GUID v4 nascono dal generatore casuale del kernel. */
namespace xg
{
namespace
{
int Hex(char c)
{
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;
  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;
  return -1;
}
} // namespace

Guid newGuid()
{
  std::array<unsigned char, 16> b;
  sceKernelGetRandomNumber(b.data(), b.size());
  b[6] = (b[6] & 0x0F) | 0x40;
  b[8] = (b[8] & 0x3F) | 0x80;
  return Guid(b);
}

Guid::Guid(const std::array<unsigned char, 16>& bytes) : _bytes(bytes) {}
Guid::Guid(std::array<unsigned char, 16>&& bytes) : _bytes(std::move(bytes)) {}
Guid::Guid(std::string_view s) : _bytes{{0}}
{
  std::array<unsigned char, 16> out{{0}};
  size_t n = 0;
  int high = -1;
  for (char c : s)
  {
    if (c == '-')
      continue;
    const int h = Hex(c);
    if (h < 0 || n >= 16)
      return;
    if (high < 0)
      high = h;
    else
    {
      out[n++] = static_cast<unsigned char>(high << 4 | h);
      high = -1;
    }
  }
  if (n == 16 && high < 0)
    _bytes = out;
}

Guid::Guid() : _bytes{{0}} {}
void Guid::zeroify() { _bytes.fill(0); }
bool operator<(const Guid& lhs, const Guid& rhs) { return lhs._bytes < rhs._bytes; }
std::ostream& operator<<(std::ostream& s, const Guid& guid) { return s << guid.str(); }

std::string Guid::str() const
{
  std::string out;
  static const char* digits = "0123456789abcdef";
  for (size_t i = 0; i < 16; i++)
  {
    if (i == 4 || i == 6 || i == 8 || i == 10)
      out += '-';
    out += digits[_bytes[i] >> 4];
    out += digits[_bytes[i] & 15];
  }
  return out;
}

Guid::operator std::string() const { return str(); }
bool Guid::operator==(const Guid& other) const { return _bytes == other._bytes; }
bool Guid::operator!=(const Guid& other) const { return !(*this == other); }
const std::array<unsigned char, 16>& Guid::bytes() const { return _bytes; }
void Guid::swap(Guid& other) { _bytes.swap(other._bytes); }
bool Guid::isValid() const { return *this != Guid(); }
} // namespace xg
