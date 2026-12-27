/*
 *  Copyright (C) 2026 SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

// smb:// (Windows shares, most NAS) with libsmb2. Kodi's own needs Samba, which the Vita does not have.
// SMB 2 and 3 only, and servers are not looked for: their address has to be given.

#include "filesystem/IDirectory.h"
#include "filesystem/IFile.h"

#include <memory>

struct smb2fh;

namespace VITA
{
struct SmbConnection;

class CSmbFile : public XFILE::IFile
{
public:
  CSmbFile() = default;
  ~CSmbFile() override;

  bool Open(const CURL& url) override;
  bool OpenForWrite(const CURL& url, bool overWrite = false) override;
  bool Exists(const CURL& url) override;
  int Stat(const CURL& url, struct __stat64* buffer) override;
  int Stat(struct __stat64* buffer) override;
  ssize_t Read(void* buffer, size_t size) override;
  ssize_t Write(const void* buffer, size_t size) override;
  int64_t Seek(int64_t position, int whence = SEEK_SET) override;
  void Close() override;
  int64_t GetPosition() override { return m_file ? m_position : -1; }
  int64_t GetLength() override { return m_file ? m_length : -1; }
  int GetChunkSize() override;
  bool Delete(const CURL& url) override;
  bool Rename(const CURL& url, const CURL& urlnew) override;
  int IoControl(XFILE::EIoControl request, void* param) override;

private:
  bool OpenWith(const CURL& url, int flags);
  bool Reopen();

  std::unique_ptr<CURL> m_url;
  std::shared_ptr<SmbConnection> m_connection;
  smb2fh* m_file = nullptr;
  int64_t m_position = 0;
  int64_t m_length = 0;
  bool m_writing = false;
};

class CSmbDirectory : public XFILE::IDirectory
{
public:
  bool GetDirectory(const CURL& url, CFileItemList& items) override;
  bool Create(const CURL& url) override;
  bool Exists(const CURL& url) override;
  bool Remove(const CURL& url) override;
};
} // namespace VITA
