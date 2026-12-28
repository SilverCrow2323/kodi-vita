/*
 *  Copyright (C) 2026 SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "SmbVita.h"

#include "FileItem.h"
#include "PasswordManager.h"
#include "URL.h"
#include "guilib/LocalizeStrings.h"
#include "threads/CriticalSection.h"
#include "threads/SystemClock.h"
#include "utils/StringUtils.h"
#include "utils/URIUtils.h"
#include "utils/XTimeUtils.h"
#include "utils/log.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <mutex>
#include <vector>

#include <fcntl.h>
#include <poll.h>

extern "C"
{
#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include <smb2/libsmb2-raw.h>
#include <smb2/libsmb2-dcerpc.h>
#include <smb2/libsmb2-dcerpc-srvsvc.h>
}

using namespace std::chrono_literals;

namespace VITA
{
// A context of libsmb2 is for one thread at a time and one share. It goes back to a list of idle ones when
// nobody has it any more: to connect takes several round trips, and a listing is followed by many calls.
struct SmbConnection
{
  ~SmbConnection()
  {
    if (context)
      smb2_destroy_context(context);
  }
  struct smb2_context* context = nullptr;
  std::string key;
  std::chrono::steady_clock::time_point used;
  bool broken = false;
};

namespace
{
constexpr int TIMEOUT_SECONDS = 15;
constexpr auto KEEP_IDLE = 30s; // some servers drop idle ones after a minute
constexpr size_t MAX_IDLE = 3;
constexpr uint32_t MAX_READ = 256 * 1024;

CCriticalSection idleSection;
std::vector<std::unique_ptr<SmbConnection>> idle;

struct Place
{
  std::string share, path; // the path has no slash at either end
};

Place PlaceOf(const CURL& url)
{
  std::string name = url.GetFileName();
  std::replace(name.begin(), name.end(), '\\', '/');
  StringUtils::Trim(name, "/");
  const size_t slash = name.find('/');
  if (slash == std::string::npos)
    return {name, ""};
  return {name.substr(0, slash), name.substr(slash + 1)};
}

bool IsRefused(uint32_t status)
{
  switch (status)
  {
    case 0xC0000022: // access denied
    case 0xC000006A: // wrong password
    case 0xC000006D: // logon failure
    case 0xC000006E: // account restriction
    case 0xC0000064: // no such user
    case 0xC0000071: // password expired
    case 0xC0000072: // account disabled
      return true;
    default:
      return false;
  }
}

// true: errno-like code says that the connection is gone, and not that the server said no
bool IsLost(int error)
{
  switch (error < 0 ? -error : error)
  {
    case ECONNRESET:
    case ECONNABORTED:
    case EPIPE:
    case ENOTCONN:
    case ETIMEDOUT:
    case EIO:
    case EBADF:
    case ESHUTDOWN:
    case ENETRESET:
      return true;
    default:
      return false;
  }
}

void Return(SmbConnection* connection)
{
  std::unique_ptr<SmbConnection> own(connection);
  if (own->broken)
    return;
  own->used = std::chrono::steady_clock::now();
  std::unique_lock<CCriticalSection> lock(idleSection);
  if (idle.size() >= MAX_IDLE)
    idle.erase(idle.begin());
  idle.push_back(std::move(own));
}

// url has user and password in it. refused: the server wants others
std::shared_ptr<SmbConnection> Connect(const CURL& url, const std::string& share, bool fresh, bool& refused)
{
  refused = false;
  std::string server = url.GetHostName();
  if (url.HasPort())
    server += StringUtils::Format(":{}", url.GetPort());
  const std::string user = url.GetUserName().empty() ? "guest" : url.GetUserName();
  const std::string key =
      server + '\n' + share + '\n' + url.GetDomain() + '\n' + user + '\n' + url.GetPassWord();

  {
    std::vector<std::unique_ptr<SmbConnection>> old; // closed without the lock
    std::unique_lock<CCriticalSection> lock(idleSection);
    const auto now = std::chrono::steady_clock::now();
    for (auto it = idle.begin(); it != idle.end();)
    {
      if (now - (*it)->used > KEEP_IDLE || (fresh && (*it)->key == key))
      {
        old.push_back(std::move(*it));
        it = idle.erase(it);
      }
      else
        ++it;
    }
    const auto it = std::find_if(idle.begin(), idle.end(), [&](const auto& c) { return c->key == key; });
    if (it != idle.end())
    {
      std::shared_ptr<SmbConnection> found((*it).release(), Return);
      idle.erase(it);
      return found;
    }
    lock.unlock();
  }

  auto made = std::make_unique<SmbConnection>();
  made->key = key;
  made->context = smb2_init_context();
  if (!made->context)
    return {};
  smb2_set_timeout(made->context, TIMEOUT_SECONDS);
  smb2_set_security_mode(made->context, SMB2_NEGOTIATE_SIGNING_ENABLED);
  // a guest has no key to sign with, and SMB 3.1.1 wants to see one
  if (url.GetUserName().empty())
    smb2_set_version(made->context, SMB2_VERSION_ANY2);
  smb2_set_user(made->context, user.c_str());
  smb2_set_password(made->context, url.GetPassWord().c_str());
  if (!url.GetDomain().empty())
    smb2_set_domain(made->context, url.GetDomain().c_str());

  const int result = smb2_connect_share(made->context, server.c_str(), share.c_str(), user.c_str());
  if (result != 0)
  {
    const uint32_t status = static_cast<uint32_t>(smb2_get_nterror(made->context));
    refused = IsRefused(status) || result == -EACCES;
    CLog::Log(LOGERROR, "SMB: no connection to \\\\{}\\{}: {} (0x{:08X}): {}", server, share, result, status,
              smb2_get_error(made->context));
    return {};
  }
  return std::shared_ptr<SmbConnection>(made.release(), Return);
}

CURL WithPassword(const CURL& url)
{
  CURL full(url);
  if (full.GetUserName().empty())
    CPasswordManager::GetInstance().AuthenticateURL(full);
  return full;
}

// does something on a share, and once more on a new connection if an idle one was gone
template<typename Work>
int WithShare(const CURL& url, Work work, bool* refused = nullptr)
{
  const CURL full = WithPassword(url);
  const Place place = PlaceOf(url);
  bool no = false;
  int result = -ENOENT;
  if (place.share.empty())
    return result;
  for (int attempt = 0; attempt < 2; attempt++)
  {
    const std::shared_ptr<SmbConnection> connection = Connect(full, place.share, attempt > 0, no);
    if (!connection)
    {
      if (refused)
        *refused = no;
      return no ? -EACCES : -ENOTCONN;
    }
    result = work(connection->context, place.path);
    if (result >= 0 || !IsLost(result))
      break;
    connection->broken = true;
  }
  return result;
}

void Fill(const struct smb2_stat_64& in, struct __stat64* out)
{
  *out = {};
  out->st_mode = in.smb2_type == SMB2_TYPE_DIRECTORY ? _S_IFDIR : _S_IFREG;
  out->st_size = static_cast<int64_t>(in.smb2_size);
  out->st_atime = static_cast<time_t>(in.smb2_atime);
  out->st_mtime = static_cast<time_t>(in.smb2_mtime);
  out->st_ctime = static_cast<time_t>(in.smb2_ctime);
}

CDateTime TimeOf(uint64_t seconds)
{
  KODI::TIME::FileTime utc, local;
  KODI::TIME::TimeTToFileTime(static_cast<int64_t>(seconds), &utc);
  KODI::TIME::FileTimeToLocalFileTime(&utc, &local);
  return CDateTime(local);
}

struct ShareList
{
  bool done = false;
  int status = 0;
  std::vector<std::string> names;
};

void OnShares(struct smb2_context* context, int status, void* data, void* user)
{
  auto* list = static_cast<ShareList*>(user);
  list->done = true;
  list->status = status;
  if (status != 0 || !data)
    return;
  auto* reply = static_cast<struct srvsvc_NetrShareEnum_rep*>(data);
  const auto& level = reply->ses.ShareInfo.Level1;
  for (uint32_t i = 0; level.Buffer && i < level.EntriesRead; i++)
  {
    const auto& share = level.Buffer->share_info_1[i];
    const std::string name = share.netname.utf8 ? share.netname.utf8 : "";
    if ((share.type & 3) == SHARE_TYPE_DISKTREE && !(share.type & SHARE_TYPE_HIDDEN) && !name.empty() &&
        name.back() != '$')
      list->names.push_back(name);
  }
  smb2_free_data(context, data);
}

int ListShares(const CURL& full, std::vector<std::string>& names, bool& refused)
{
  const std::shared_ptr<SmbConnection> connection = Connect(full, "IPC$", true, refused);
  if (!connection)
    return refused ? -EACCES : -ENOTCONN;
  connection->broken = true; // not worth keeping
  struct smb2_context* context = connection->context;
  ShareList list;
  if (smb2_share_enum_async(context, SHARE_INFO_1, OnShares, &list) != 0)
    return -EIO;
  const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(TIMEOUT_SECONDS);
  while (!list.done && std::chrono::steady_clock::now() < until)
  {
    struct pollfd p = {};
    p.fd = smb2_get_fd(context);
    p.events = static_cast<short>(smb2_which_events(context));
    if (poll(&p, 1, 1000) < 0 || smb2_service(context, p.revents) < 0)
      break;
  }
  if (!list.done)
  {
    // the context still knows of list: it goes first
    smb2_destroy_context(connection->context);
    connection->context = nullptr;
    return -ETIMEDOUT;
  }
  if (list.status != 0)
    CLog::Log(LOGERROR, "SMB: {} does not tell its shares: {} {}", full.GetHostName(), list.status,
              smb2_get_error(context));
  names = std::move(list.names);
  return list.status;
}
} // namespace

// ---- files

CSmbFile::~CSmbFile()
{
  CSmbFile::Close();
}

bool CSmbFile::OpenWith(const CURL& url, int flags)
{
  Close();
  const CURL full = WithPassword(url);
  const Place place = PlaceOf(url);
  if (place.share.empty() || place.path.empty())
    return false;
  for (int attempt = 0; attempt < 2; attempt++)
  {
    bool refused;
    m_connection = Connect(full, place.share, attempt > 0, refused);
    if (!m_connection)
      return false;
    m_file = smb2_open(m_connection->context, place.path.c_str(), flags);
    if (m_file)
    {
      struct smb2_stat_64 info = {};
      if (smb2_fstat(m_connection->context, m_file, &info) == 0 && info.smb2_type != SMB2_TYPE_DIRECTORY)
      {
        m_length = static_cast<int64_t>(info.smb2_size);
        m_position = 0;
        m_url = std::make_unique<CURL>(url);
        m_writing = flags != O_RDONLY;
        return true;
      }
      Close();
      return false;
    }
    const uint32_t status = static_cast<uint32_t>(smb2_get_nterror(m_connection->context));
    if (status != 0) // an answer: the connection is good
      break;
    m_connection->broken = true;
  }
  if (flags != O_RDONLY || !m_connection->broken)
    CLog::Log(LOGDEBUG, "SMB: cannot open {}: {}", url.GetRedacted(), smb2_get_error(m_connection->context));
  m_connection.reset();
  return false;
}

bool CSmbFile::Open(const CURL& url)
{
  return OpenWith(url, O_RDONLY);
}

bool CSmbFile::OpenForWrite(const CURL& url, bool overWrite)
{
  return OpenWith(url, O_RDWR | O_CREAT | (overWrite ? O_TRUNC : 0));
}

void CSmbFile::Close()
{
  if (m_file && m_connection && !m_connection->broken && smb2_close(m_connection->context, m_file) != 0)
    m_connection->broken = true;
  m_file = nullptr;
  m_connection.reset();
  m_position = m_length = 0;
}

// after a pause, or Wi-Fi gone for a moment, the film goes on
bool CSmbFile::Reopen()
{
  if (m_writing || !m_url)
    return false;
  const CURL url(*m_url);
  const int64_t position = m_position;
  m_connection->broken = true;
  CLog::Log(LOGINFO, "SMB: connection lost, opening {} again", url.GetRedacted());
  if (!OpenWith(url, O_RDONLY))
    return false;
  m_position = position;
  return true;
}

ssize_t CSmbFile::Read(void* buffer, size_t size)
{
  if (!m_file)
    return -1;
  if (m_position >= m_length || size == 0)
    return 0;
  for (int attempt = 0; attempt < 2; attempt++)
  {
    const uint32_t most = std::min(MAX_READ, smb2_get_max_read_size(m_connection->context));
    const uint32_t count = static_cast<uint32_t>(std::min<size_t>(size, most));
    const int got = smb2_pread(m_connection->context, m_file, static_cast<uint8_t*>(buffer), count,
                               static_cast<uint64_t>(m_position));
    if (got >= 0)
    {
      m_position += got;
      return got;
    }
    CLog::Log(LOGERROR, "SMB: read failed at {}: {} {}", m_position, got,
              smb2_get_error(m_connection->context));
    if (attempt > 0 || !Reopen())
      break;
  }
  return -1;
}

ssize_t CSmbFile::Write(const void* buffer, size_t size)
{
  if (!m_file || !m_writing)
    return -1;
  size_t done = 0;
  while (done < size)
  {
    const uint32_t most = std::min(MAX_READ, smb2_get_max_write_size(m_connection->context));
    const uint32_t count = static_cast<uint32_t>(std::min<size_t>(size - done, most));
    const int put = smb2_pwrite(m_connection->context, m_file, static_cast<const uint8_t*>(buffer) + done,
                                count, static_cast<uint64_t>(m_position));
    if (put <= 0)
      return done > 0 ? static_cast<ssize_t>(done) : -1;
    done += put;
    m_position += put;
    m_length = std::max(m_length, m_position);
  }
  return static_cast<ssize_t>(done);
}

int64_t CSmbFile::Seek(int64_t position, int whence)
{
  if (!m_file)
    return -1;
  if (whence == SEEK_CUR)
    position += m_position;
  else if (whence == SEEK_END)
    position += m_length;
  else if (whence != SEEK_SET)
    return -1;
  if (position < 0 || (!m_writing && position > m_length))
    return -1;
  return m_position = position;
}

int CSmbFile::GetChunkSize()
{
  return m_connection ? std::min(MAX_READ, smb2_get_max_read_size(m_connection->context)) : 0;
}

int CSmbFile::IoControl(XFILE::EIoControl request, void* param)
{
  return request == XFILE::IOCTRL_SEEK_POSSIBLE ? 1 : -1;
}

int CSmbFile::Stat(const CURL& url, struct __stat64* buffer)
{
  struct smb2_stat_64 info = {};
  const int result = WithShare(url, [&](struct smb2_context* c, const std::string& path)
                               { return smb2_stat(c, path.c_str(), &info); });
  if (result != 0)
  {
    errno = result < 0 ? -result : EIO;
    return -1;
  }
  if (buffer)
    Fill(info, buffer);
  return 0;
}

int CSmbFile::Stat(struct __stat64* buffer)
{
  if (!m_file || !buffer)
    return -1;
  struct smb2_stat_64 info = {};
  if (smb2_fstat(m_connection->context, m_file, &info) != 0)
    return -1;
  Fill(info, buffer);
  return 0;
}

bool CSmbFile::Exists(const CURL& url)
{
  struct __stat64 info;
  return Stat(url, &info) == 0 && !S_ISDIR(info.st_mode);
}

bool CSmbFile::Delete(const CURL& url)
{
  return WithShare(url, [](struct smb2_context* c, const std::string& path)
                   { return smb2_unlink(c, path.c_str()); }) == 0;
}

bool CSmbFile::Rename(const CURL& url, const CURL& urlnew)
{
  const Place to = PlaceOf(urlnew);
  if (url.GetHostName() != urlnew.GetHostName() || PlaceOf(url).share != to.share)
    return false; // Kodi copies then
  return WithShare(url, [&](struct smb2_context* c, const std::string& path)
                   { return smb2_rename(c, path.c_str(), to.path.c_str()); }) == 0;
}

// ---- folders

bool CSmbDirectory::GetDirectory(const CURL& url, CFileItemList& items)
{
  if (url.GetHostName().empty())
    return false; // no search for servers

  std::string root = url.Get();
  URIUtils::AddSlashAtEnd(root);
  bool refused = false;
  int result;

  if (PlaceOf(url).share.empty())
  {
    std::vector<std::string> names;
    result = ListShares(WithPassword(url), names, refused);
    for (const std::string& name : names)
    {
      auto item = std::make_shared<CFileItem>(name);
      item->SetPath(root + name + "/");
      item->m_bIsFolder = true;
      items.Add(item);
    }
  }
  else
  {
    result = WithShare(
        url,
        [&](struct smb2_context* c, const std::string& path)
        {
          struct smb2dir* dir = smb2_opendir(c, path.c_str());
          if (!dir)
          {
            const uint32_t status = static_cast<uint32_t>(smb2_get_nterror(c));
            refused = IsRefused(status);
            CLog::Log(LOGERROR, "SMB: cannot list {}: {}", url.GetRedacted(), smb2_get_error(c));
            return status == 0 ? -ECONNRESET : -nterror_to_errno(status);
          }
          while (const struct smb2dirent* entry = smb2_readdir(c, dir))
          {
            const std::string name = entry->name;
            if (name == "." || name == "..")
              continue;
            auto item = std::make_shared<CFileItem>(name);
            item->m_bIsFolder = entry->st.smb2_type == SMB2_TYPE_DIRECTORY;
            item->SetPath(root + name + (item->m_bIsFolder ? "/" : ""));
            if (!item->m_bIsFolder)
              item->m_dwSize = static_cast<int64_t>(entry->st.smb2_size);
            item->m_dateTime = TimeOf(entry->st.smb2_mtime);
            if (name[0] == '.')
              item->SetProperty("file:hidden", true);
            items.Add(item);
          }
          smb2_closedir(c, dir);
          return 0;
        },
        &refused);
  }

  if (result == 0)
    return true;
  if (m_flags & XFILE::DIR_FLAG_ALLOW_PROMPT)
  {
    if (refused)
      RequireAuthentication(WithPassword(url));
    else
      SetErrorDialog(257, result == -ENOENT ? g_localizeStrings.Get(770).c_str() : strerror(-result));
  }
  return false;
}

bool CSmbDirectory::Create(const CURL& url)
{
  const int result = WithShare(url, [](struct smb2_context* c, const std::string& path)
                               { return smb2_mkdir(c, path.c_str()); });
  return result == 0 || result == -EEXIST;
}

bool CSmbDirectory::Remove(const CURL& url)
{
  return WithShare(url, [](struct smb2_context* c, const std::string& path)
                   { return smb2_rmdir(c, path.c_str()); }) == 0;
}

bool CSmbDirectory::Exists(const CURL& url)
{
  if (PlaceOf(url).share.empty())
    return !url.GetHostName().empty();
  struct smb2_stat_64 info = {};
  return WithShare(url, [&](struct smb2_context* c, const std::string& path)
                   { return smb2_stat(c, path.c_str(), &info); }) == 0 &&
         info.smb2_type == SMB2_TYPE_DIRECTORY;
}
} // namespace VITA
