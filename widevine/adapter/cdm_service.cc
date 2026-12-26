/*
 * Kodi Vita: the thread that runs the user's Widevine module.
 *
 * The host follows VitaSurf's vita/cdm/cdm_eme.cpp.
 * Copyright 2026 VitaSurf contributors and Kodi Vita contributors
 * Licensed under the GNU General Public License version 2.
 */

#include "cdm_service.h"

#include "cdm/debug.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <type_traits>
#include <utility>

#include <pthread.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#ifdef __vita__
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#endif

extern "C"
{
#include "cdm_log.h"
#if defined(__arm__)
#include "elf_arm.h"
#include "glibc_shim.h"
#else
#include <dlfcn.h>
#endif
}

namespace vitacdm
{
namespace
{

// The module runs on this stack. A browser gives it 8 MB; 2 MB is what
// VitaSurf found enough on the Vita.
constexpr size_t STACK_SIZE = 2u << 20;
// Widevine resolves an update before it reports the keys the licence gave
constexpr int KEYS_GRACE_MS = 500;
constexpr uint32_t MAX_MESSAGE = 4u << 20;
constexpr uint32_t MAX_INPUT = 8u << 20;
constexpr size_t MAX_EVENTS = 512;
constexpr long MAX_FILE = 16L << 20;

int g_hangTimeoutMs = 60000;

int64_t NowMs()
{
#ifdef __vita__
  return static_cast<int64_t>(sceKernelGetProcessTimeWide() / 1000);
#else
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<int64_t>(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
#endif
}

/*
 * A lock and its condition. On the Vita these are the kernel's light-weight
 * ones: a raw kernel thread, as media threads there can be, has no newlib
 * pthread record and cannot wait on a pthread condition.
 */
class Monitor
{
public:
  bool Init()
  {
#ifdef __vita__
    if (sceKernelCreateLwMutex(&m_mutex, "kodi_cdm", 0, 0, nullptr) < 0)
      return false;
    return sceKernelCreateLwCond(&m_cond, "kodi_cdm", 0, &m_mutex, nullptr) >= 0;
#else
    pthread_condattr_t attr;
    pthread_condattr_init(&attr);
    pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
    const bool ok =
        pthread_mutex_init(&m_mutex, nullptr) == 0 && pthread_cond_init(&m_cond, &attr) == 0;
    pthread_condattr_destroy(&attr);
    return ok;
#endif
  }

  void Lock()
  {
#ifdef __vita__
    sceKernelLockLwMutex(&m_mutex, 1, nullptr);
#else
    pthread_mutex_lock(&m_mutex);
#endif
  }

  void Unlock()
  {
#ifdef __vita__
    sceKernelUnlockLwMutex(&m_mutex, 1);
#else
    pthread_mutex_unlock(&m_mutex);
#endif
  }

  void Wake()
  {
#ifdef __vita__
    sceKernelSignalLwCondAll(&m_cond);
#else
    pthread_cond_broadcast(&m_cond);
#endif
  }

  // With the lock held; may return early
  void Wait(int64_t ms)
  {
    ms = std::clamp<int64_t>(ms, 1, 200);
#ifdef __vita__
    unsigned int us = static_cast<unsigned int>(ms) * 1000;
    sceKernelWaitLwCond(&m_cond, &us);
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    const int64_t ns = ts.tv_nsec + ms * 1000000;
    ts.tv_sec += static_cast<time_t>(ns / 1000000000);
    ts.tv_nsec = static_cast<long>(ns % 1000000000);
    pthread_cond_timedwait(&m_cond, &m_mutex, &ts);
#endif
  }

private:
#ifdef __vita__
  SceKernelLwMutexWork m_mutex;
  SceKernelLwCondWork m_cond;
#else
  pthread_mutex_t m_mutex;
  pthread_cond_t m_cond;
#endif
};

class Guard
{
public:
  explicit Guard(Monitor& monitor) : m_monitor(monitor) { m_monitor.Lock(); }
  ~Guard() { m_monitor.Unlock(); }
  Guard(const Guard&) = delete;
  Guard& operator=(const Guard&) = delete;

private:
  Monitor& m_monitor;
};

/* ---- log ---- */

bool g_loading = true; // set and read under the service's monitor

void EmitInfo(const char* line)
{
  CDM_DBG::Log(CDM_DBG::LogLevel::INFO, "%s", line);
}

void EmitDebug(const char* line)
{
  CDM_DBG::Log(CDM_DBG::LogLevel::DEBUG, "%s", line);
}

// The runtime keeps its lines until somebody takes them. Callers do, on
// their own threads, as Kodi's log belongs to those. What loading the module
// says is for every log; the rest is for debugging.
void DrainLog(bool info)
{
  const unsigned int lost = cdm_log_drain(info ? EmitInfo : EmitDebug);
  if (lost != 0)
    CDM_DBG::Log(CDM_DBG::LogLevel::DEBUG, "%u log lines were lost", lost);
  cdm_log_written();
}

/* ---- the module ---- */

struct Module
{
  using InitFn = void (*)();
  using CreateFn = void* (*)(int, const char*, uint32_t, GetCdmHostFunc, void*);
  using VersionFn = const char* (*)();

  CreateFn create{nullptr};

  Error Open(const std::string& path);
};

Error CheckFile(const std::string& path)
{
  FILE* file = fopen(path.c_str(), "rb");
  if (!file)
    return Error::kNoFile;

  uint8_t header[20];
  const bool read = fread(header, 1, sizeof(header), file) == sizeof(header);
  fclose(file);
  if (!read || memcmp(header, "\177ELF", 4) != 0)
    return Error::kNotElf;
#if defined(__arm__)
  // ELFCLASS32, EM_ARM
  if (header[4] != 1 || (header[18] | header[19] << 8) != 40)
    return Error::kWrongArch;
#endif
  return Error::kNone;
}

Error Module::Open(const std::string& path)
{
#if defined(__arm__)
  char reason[160] = "";
  elf_module* lib = elf_load(path.c_str(), glibc_shim_resolve, nullptr, reason, sizeof(reason));
  if (!lib)
  {
    cdm_log("cdm: %s was not loaded: %s", path.c_str(), reason);
    return Error::kNotLoaded;
  }
  const auto symbol = [lib](const char* name) { return elf_symbol(lib, name); };
#else
  void* lib = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!lib)
  {
    cdm_log("cdm: %s was not loaded: %s", path.c_str(), dlerror());
    return Error::kNotLoaded;
  }
  const auto symbol = [lib](const char* name) { return dlsym(lib, name); };
#endif
  const InitFn init = reinterpret_cast<InitFn>(symbol("InitializeCdmModule_4"));
  const VersionFn version = reinterpret_cast<VersionFn>(symbol("GetCdmVersion"));
  const CreateFn createFn = reinterpret_cast<CreateFn>(symbol("CreateCdmInstance"));
  if (!init || !version || !createFn)
    return Error::kNoEntryPoints;

  init();
  cdm_log("cdm: Widevine version %s", version());
  create = createFn;
  return Error::kNone;
}

/* ---- the service ---- */

struct Task
{
  int64_t due;
  const void* instance; // whose it is, dropped with it
  const void* file; // likewise, for a file's completions
  std::function<void()> run;
};

class Service
{
public:
  static Service* Get();

  void Post(const void* instance, const void* file, int64_t due, std::function<void()> run)
  {
    // in turn with the timers: ahead of them, busy streams would hold them off
    due = std::max(due, NowMs());
    Guard guard(m_monitor);
    auto it = m_tasks.begin();
    while (it != m_tasks.end() && it->due <= due)
      ++it;
    m_tasks.insert(it, Task{due, instance, file, std::move(run)});
    m_monitor.Wake();
  }

  void DropInstance(const void* instance)
  {
    Guard guard(m_monitor);
    m_tasks.remove_if([instance](const Task& task) { return task.instance == instance; });
  }

  void DropFile(const void* file)
  {
    Guard guard(m_monitor);
    m_tasks.remove_if([file](const Task& task) { return task.file == file; });
  }

  // Wait for done, which is asked with the monitor held. False once the
  // module has stopped. One that does not answer in time counts as stopped.
  template<class Done>
  bool WaitFor(Done done)
  {
    const int64_t deadline = NowMs() + g_hangTimeoutMs;
    for (;;)
    {
      bool info;
      {
        Guard guard(m_monitor);
        info = g_loading;
        if (!m_dead && !done())
          m_monitor.Wait(info ? 20 : 200);
        if (done())
          break;
        if (!m_dead && NowMs() >= deadline)
        {
          m_dead = true;
          cdm_log("cdm: the module did not answer in %d s", g_hangTimeoutMs / 1000);
        }
        if (m_dead)
          break;
      }
      DrainLog(info);
    }
    bool info;
    bool ok;
    {
      Guard guard(m_monitor);
      info = g_loading;
      ok = done();
    }
    DrainLog(info);
    return ok;
  }

  // As WaitFor, for something that may well not happen
  template<class Done>
  void WaitUpTo(int ms, Done done)
  {
    const int64_t deadline = NowMs() + ms;
    Guard guard(m_monitor);
    while (!m_dead && !done())
    {
      const int64_t left = deadline - NowMs();
      if (left <= 0)
        return;
      m_monitor.Wait(left);
    }
  }

  // Run something on the service thread and wait for it. What it captures
  // must not be the caller's: after a hang it may run, or be running, still.
  bool Run(const void* instance, std::function<void()> run)
  {
    if (IsDead())
      return false;
    auto finished = std::make_shared<bool>(false);
    Post(instance, nullptr, 0,
         [this, finished, run = std::move(run)]()
         {
           run();
           Guard guard(m_monitor);
           *finished = true;
           m_monitor.Wake();
         });
    return WaitFor([finished]() { return *finished; });
  }

  bool IsDead()
  {
    Guard guard(m_monitor);
    return m_dead;
  }

  Error Load(const std::string& path);

  Module& GetModule() { return m_module; }
  Monitor& GetMonitor() { return m_monitor; }

private:
  bool Start();
  static void* ThreadMain(void* service);
  [[noreturn]] void Loop();
#if defined(__arm__)
  static void OnFatal(const char* why);
#endif

  Monitor m_monitor;
  std::list<Task> m_tasks;
  Module m_module; // the service thread's
  std::string m_path; // likewise: the module loaded, or none
  Error m_loadError{Error::kNone}; // likewise: why it can not be tried again
  bool m_dead{false};
};

// The module stops the program: abort, a failed assertion or stack check.
// Nothing it holds can be trusted, but Kodi's own state can. This may be the
// service thread or one the module made. It is kept here for good, so that
// no more of the module's code runs on it, and every caller is told.
#if defined(__arm__)
void Service::OnFatal(const char* why)
{
  Service* service = Get();
  cdm_log("cdm: %s; Widevine is off until Kodi is restarted", why);
  {
    Guard guard(service->m_monitor);
    service->m_dead = true;
    service->m_monitor.Wake();
  }
  for (;;)
    sleep(3600);
}
#endif

void Service::Loop()
{
#if defined(__arm__)
  elf_thread_enter();
#endif
  for (;;)
  {
    std::function<void()> run;
    {
      Guard guard(m_monitor);
      const int64_t now = NowMs();
      if (m_dead)
      {
        // it answered after all, too late: its state is not known
        m_tasks.clear();
        m_monitor.Wait(200);
        continue;
      }
      if (m_tasks.empty() || m_tasks.front().due > now)
      {
        m_monitor.Wait(m_tasks.empty() ? 200 : m_tasks.front().due - now);
        continue;
      }
      run = std::move(m_tasks.front().run);
      m_tasks.pop_front();
    }
    run();
  }
}

void* Service::ThreadMain(void* service)
{
  static_cast<Service*>(service)->Loop();
}

bool Service::Start()
{
  if (!m_monitor.Init())
    return false;
#if defined(__arm__)
  glibc_shim_set_fatal(OnFatal);
#endif
  pthread_attr_t attr;
  pthread_t thread;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, STACK_SIZE);
  const bool ok = pthread_create(&thread, &attr, ThreadMain, this) == 0;
  pthread_attr_destroy(&attr);
  if (ok)
    pthread_detach(thread);
  return ok;
}

// Null when the thread could not be made. Never destroyed: the module can
// not be unloaded safely, as threads and exit handlers of its own remain.
Service* Service::Get()
{
  static Service* const service = []() -> Service*
  {
    Service* made = new Service;
    return made->Start() ? made : nullptr;
  }();
  return service;
}

Error Service::Load(const std::string& path)
{
  auto error = std::make_shared<Error>(Error::kNone);
  const bool ran = Run(nullptr,
                       [this, path, error]()
                       {
                         if (m_loadError != Error::kNone)
                           *error = m_loadError;
                         if (*error != Error::kNone)
                           return;
                         if (!m_path.empty())
                         {
                           if (m_path != path)
                             cdm_log("cdm: %s is used until Kodi is restarted, not %s",
                                     m_path.c_str(), path.c_str());
                           return;
                         }
                         {
                           Guard guard(m_monitor);
                           g_loading = true;
                         }
                         *error = CheckFile(path);
                         if (*error == Error::kNone)
                           *error = m_module.Open(path);
                         if (*error == Error::kNone)
                           m_path = path;
                         // its code has run by then, and can not run twice
                         else if (*error == Error::kNoEntryPoints)
                           m_loadError = *error;
                       });
  {
    Guard guard(m_monitor);
    g_loading = false;
  }
  return ran ? *error : Error::kRestartRequired;
}

/* ---- buffers ---- */

class HostBuffer final : public cdm::Buffer
{
public:
  static HostBuffer* Make(uint32_t capacity)
  {
    if (capacity > MAX_INPUT)
      return nullptr;
    uint8_t* data = static_cast<uint8_t*>(malloc(capacity ? capacity : 1));
    return data ? new HostBuffer(data, capacity) : nullptr;
  }

  void Destroy() override { delete this; }
  uint32_t Capacity() const override { return m_capacity; }
  uint8_t* Data() override { return m_data; }
  void SetSize(uint32_t size) override { m_size = std::min(size, m_capacity); }
  uint32_t Size() const override { return m_size; }

private:
  HostBuffer(uint8_t* data, uint32_t capacity) : m_data(data), m_capacity(capacity) {}
  ~HostBuffer() override { free(m_data); }

  uint8_t* m_data;
  uint32_t m_capacity;
  uint32_t m_size{0};
};

class HostBlock final : public cdm::DecryptedBlock
{
public:
  HostBlock() = default;
  ~HostBlock() override
  {
    if (m_buffer)
      m_buffer->Destroy();
  }
  void SetDecryptedBuffer(cdm::Buffer* buffer) override { m_buffer = buffer; }
  cdm::Buffer* DecryptedBuffer() override { return m_buffer; }
  void SetTimestamp(int64_t timestamp) override { m_timestamp = timestamp; }
  int64_t Timestamp() const override { return m_timestamp; }

private:
  cdm::Buffer* m_buffer{nullptr};
  int64_t m_timestamp{0};
};

// Both versions of the interface's picture
class HostFrame final : public cdm::VideoFrame, public cdm::VideoFrame_2
{
public:
  HostFrame() = default;
  ~HostFrame() override
  {
    if (m_buffer)
      m_buffer->Destroy();
  }
  void SetFormat(cdm::VideoFormat format) override { frame.format = format; }
  cdm::VideoFormat Format() const override { return frame.format; }
  void SetSize(cdm::Size size) override { frame.size = size; }
  cdm::Size Size() const override { return frame.size; }
  void SetFrameBuffer(cdm::Buffer* buffer) override { m_buffer = buffer; }
  cdm::Buffer* FrameBuffer() override { return m_buffer; }
  void SetPlaneOffset(cdm::VideoPlane plane, uint32_t offset) override
  {
    if (plane < cdm::kMaxPlanes)
      frame.offset[plane] = offset;
  }
  uint32_t PlaneOffset(cdm::VideoPlane plane) override { return frame.offset[plane]; }
  void SetStride(cdm::VideoPlane plane, uint32_t stride) override
  {
    if (plane < cdm::kMaxPlanes)
      frame.stride[plane] = stride;
  }
  uint32_t Stride(cdm::VideoPlane plane) override { return frame.stride[plane]; }
  void SetColorSpace(cdm::ColorSpace space) override { frame.colorSpace = space; }
  void SetTimestamp(int64_t timestamp) override { frame.timestamp = timestamp; }
  int64_t Timestamp() const override { return frame.timestamp; }

  // False for a picture that is not wholly in its buffer, or not 8-bit 4:2:0,
  // the one kind Kodi asks for
  bool Take(Frame& out)
  {
    if (!m_buffer || (frame.format != cdm::kYv12 && frame.format != cdm::kI420) ||
        frame.size.width <= 0 || frame.size.height <= 0 || frame.size.width > 4096 ||
        frame.size.height > 4096)
      return false;
    for (uint32_t plane = 0; plane < cdm::kMaxPlanes; ++plane)
    {
      const uint64_t width = plane == 0 ? frame.size.width : (frame.size.width + 1) / 2;
      const uint64_t height = plane == 0 ? frame.size.height : (frame.size.height + 1) / 2;
      if (frame.stride[plane] < width ||
          frame.offset[plane] + frame.stride[plane] * (height - 1) + width > m_buffer->Size())
        return false;
    }
    out = frame;
    out.data = std::shared_ptr<cdm::Buffer>(m_buffer, [](cdm::Buffer* buffer) { buffer->Destroy(); });
    m_buffer = nullptr;
    return true;
  }

private:
  Frame frame;
  cdm::Buffer* m_buffer{nullptr};
};

/* ---- the interface's versions ---- */

// A CDM instance, called through the exact interface it was made for
class Cdm
{
public:
  virtual ~Cdm() = default;
  virtual void Initialize(bool distinctiveIdentifier, bool persistentState) = 0;
  virtual void SetServerCertificate(uint32_t id, const uint8_t* data, uint32_t size) = 0;
  virtual void CreateSession(uint32_t id,
                             cdm::SessionType type,
                             cdm::InitDataType initType,
                             const uint8_t* data,
                             uint32_t size) = 0;
  virtual void LoadSession(uint32_t id, cdm::SessionType type, const std::string& session) = 0;
  virtual void UpdateSession(uint32_t id,
                             const std::string& session,
                             const uint8_t* data,
                             uint32_t size) = 0;
  virtual void CloseSession(uint32_t id, const std::string& session) = 0;
  virtual void RemoveSession(uint32_t id, const std::string& session) = 0;
  virtual void TimerExpired(void* context) = 0;
  virtual cdm::Status Decrypt(const cdm::InputBuffer_2& in, cdm::DecryptedBlock* out) = 0;
  virtual cdm::Status InitializeVideoDecoder(const cdm::VideoDecoderConfig_3& config) = 0;
  virtual void DeinitializeDecoder(cdm::StreamType type) = 0;
  virtual void ResetDecoder(cdm::StreamType type) = 0;
  virtual cdm::Status DecodeFrame(const cdm::InputBuffer_2& in, HostFrame* frame) = 0;
  virtual void NoPlatformChallenge() = 0;
  virtual void OutputProtection() = 0;
  virtual void NoStorageId(uint32_t version) = 0;
  virtual void Destroy() = 0;
};

template<class T>
class CdmOf final : public Cdm
{
public:
  explicit CdmOf(void* cdm) : m_cdm(static_cast<T*>(cdm)) {}

  void Initialize(bool distinctiveIdentifier, bool persistentState) override
  {
    m_cdm->Initialize(distinctiveIdentifier, persistentState, false);
  }
  void SetServerCertificate(uint32_t id, const uint8_t* data, uint32_t size) override
  {
    m_cdm->SetServerCertificate(id, data, size);
  }
  void CreateSession(uint32_t id,
                     cdm::SessionType type,
                     cdm::InitDataType initType,
                     const uint8_t* data,
                     uint32_t size) override
  {
    m_cdm->CreateSessionAndGenerateRequest(id, type, initType, data, size);
  }
  void LoadSession(uint32_t id, cdm::SessionType type, const std::string& session) override
  {
    m_cdm->LoadSession(id, type, session.data(), static_cast<uint32_t>(session.size()));
  }
  void UpdateSession(uint32_t id,
                     const std::string& session,
                     const uint8_t* data,
                     uint32_t size) override
  {
    m_cdm->UpdateSession(id, session.data(), static_cast<uint32_t>(session.size()), data, size);
  }
  void CloseSession(uint32_t id, const std::string& session) override
  {
    m_cdm->CloseSession(id, session.data(), static_cast<uint32_t>(session.size()));
  }
  void RemoveSession(uint32_t id, const std::string& session) override
  {
    m_cdm->RemoveSession(id, session.data(), static_cast<uint32_t>(session.size()));
  }
  void TimerExpired(void* context) override { m_cdm->TimerExpired(context); }
  cdm::Status Decrypt(const cdm::InputBuffer_2& in, cdm::DecryptedBlock* out) override
  {
    return m_cdm->Decrypt(in, out);
  }
  cdm::Status InitializeVideoDecoder(const cdm::VideoDecoderConfig_3& config) override
  {
    if constexpr (T::kVersion >= 12)
      return m_cdm->InitializeVideoDecoder(config);
    else
      return m_cdm->InitializeVideoDecoder(cdm::VideoDecoderConfig_2{
          config.codec, config.profile, config.format, config.coded_size, config.extra_data,
          config.extra_data_size, config.encryption_scheme});
  }
  void DeinitializeDecoder(cdm::StreamType type) override { m_cdm->DeinitializeDecoder(type); }
  void ResetDecoder(cdm::StreamType type) override { m_cdm->ResetDecoder(type); }
  cdm::Status DecodeFrame(const cdm::InputBuffer_2& in, HostFrame* frame) override
  {
    return m_cdm->DecryptAndDecodeFrame(in, frame);
  }
  void NoPlatformChallenge() override
  {
    m_cdm->OnPlatformChallengeResponse(cdm::PlatformChallengeResponse{});
  }
  void OutputProtection() override
  {
    // the console's own screen, which has no protection to report
    m_cdm->OnQueryOutputProtectionStatus(cdm::kQuerySucceeded, cdm::kLinkTypeInternal,
                                         cdm::kProtectionNone);
  }
  void NoStorageId(uint32_t version) override { m_cdm->OnStorageId(version, nullptr, 0); }
  void Destroy() override { m_cdm->Destroy(); }

private:
  T* m_cdm;
};

} // unnamed namespace

/* ---- an instance ---- */

struct Promise
{
  bool resolved{false};
  bool rejected{false};
  std::string session; // for a new one
};

struct SessionState
{
  uint32_t messages{0};
  uint32_t keyChanges{0};
};

struct InstanceState
{
  Service* service{nullptr};
  std::string storage;

  // the service thread's
  std::unique_ptr<Cdm> cdm;
  std::shared_ptr<void> hosts[3]; // for interfaces 10, 11 and 12

  // under the service's monitor
  bool initDone{false};
  bool initOk{false};
  uint32_t nextPromise{0};
  std::map<uint32_t, Promise> promises;
  std::map<std::string, SessionState> sessions;
  std::deque<Event> events;

  // with the monitor held
  void AddEvent(Event event)
  {
    if (events.size() >= MAX_EVENTS)
      events.pop_front();
    events.push_back(std::move(event));
    service->GetMonitor().Wake();
  }

  // Post for the module, once whatever call it is in has returned
  void Later(int64_t delayMs, std::function<void(Cdm&)> call)
  {
    service->Post(this, nullptr, delayMs > 0 ? NowMs() + delayMs : 0,
                  [this, call = std::move(call)]()
                  {
                    if (cdm)
                      call(*cdm);
                  });
  }
};

namespace
{

/* ---- the module's files ---- */

bool MakeDirs(const std::string& path)
{
  for (size_t at = path.find('/', 1); at != std::string::npos; at = path.find('/', at + 1))
  {
    const std::string dir = path.substr(0, at);
    // a device, as in ux0:/data, is always there
    if (dir.back() != ':' && dir.back() != '/')
      mkdir(dir.c_str(), 0777);
  }
  struct stat info;
  std::string dir = path;
  while (dir.size() > 1 && dir.back() == '/')
    dir.pop_back();
  if (stat(dir.c_str(), &info) != 0)
    mkdir(dir.c_str(), 0777);
  return stat(dir.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}

class HostFile final : public cdm::FileIO
{
public:
  HostFile(InstanceState* state, cdm::FileIOClient* client) : m_state(state), m_client(client) {}

  void Open(const char* name, uint32_t size) override
  {
    Status status = Status::kInUse;
    if (m_path.empty())
    {
      std::string safe(name ? name : "", name ? size : 0);
      // a plain file name, whatever the module gives
      for (char& ch : safe)
        if (ch == '/' || ch == '\\' || ch == ':' || ch == '\0')
          ch = '_';
      status = Status::kError;
      if (!safe.empty() && safe[0] != '.' && safe.size() <= 96)
      {
        m_path = m_state->storage;
        if (!m_path.empty() && m_path.back() != '/')
          m_path += '/';
        m_path += safe;
        status = Status::kSuccess;
      }
    }
    Answer([client = m_client, status]() { client->OnOpenComplete(status); });
  }

  void Read() override
  {
    auto data = std::make_shared<std::vector<uint8_t>>();
    Status status = m_path.empty() ? Status::kError : Status::kSuccess;
    if (FILE* file = m_path.empty() ? nullptr : fopen(m_path.c_str(), "rb"))
    {
      fseek(file, 0, SEEK_END);
      const long length = ftell(file);
      fseek(file, 0, SEEK_SET);
      if (length < 0 || length > MAX_FILE)
        status = Status::kError;
      else if (length > 0)
      {
        data->resize(static_cast<size_t>(length));
        if (fread(data->data(), 1, data->size(), file) != data->size())
        {
          data->clear();
          status = Status::kError;
        }
      }
      fclose(file);
    }
    Answer(
        [client = m_client, status, data]()
        { client->OnReadComplete(status, data->data(), static_cast<uint32_t>(data->size())); });
  }

  void Write(const uint8_t* data, uint32_t size) override
  {
    const Status status =
        !m_path.empty() && Store(data, size) ? Status::kSuccess : Status::kError;
    if (status != Status::kSuccess)
      cdm_log("cdm: a file of %u bytes could not be kept", static_cast<unsigned int>(size));
    Answer([client = m_client, status]() { client->OnWriteComplete(status); });
  }

  void Close() override
  {
    // the client may go as soon as this returns
    m_state->service->DropFile(this);
    delete this;
  }

private:
  using Status = cdm::FileIOClient::Status;

  ~HostFile() override = default;

  void Answer(std::function<void()> answer)
  {
    m_state->service->Post(m_state, this, 0, std::move(answer));
  }

  bool Store(const uint8_t* data, uint32_t size)
  {
    if (size == 0)
      return remove(m_path.c_str()) == 0 || errno == ENOENT;
    if (!MakeDirs(m_state->storage))
      return false;
    // whole or not at all: a full card leaves what there was
    const std::string next = m_path + ".new";
    FILE* file = fopen(next.c_str(), "wb");
    if (!file)
      return false;
    bool ok = fwrite(data, 1, size, file) == size;
    ok = fclose(file) == 0 && ok;
    if (!ok)
    {
      remove(next.c_str());
      return false;
    }
    remove(m_path.c_str()); // the Vita's rename does not replace a file
    return rename(next.c_str(), m_path.c_str()) == 0;
  }

  InstanceState* m_state;
  cdm::FileIOClient* m_client;
  std::string m_path;
};

/* ---- the host ---- */

// Called on the service thread, but for what a thread of the module's calls
template<class T, class KeyStatusT, class KeyInformationT>
class HostOf : public T
{
public:
  explicit HostOf(InstanceState* state) : m_state(state) {}

  cdm::Buffer* Allocate(uint32_t capacity) override { return HostBuffer::Make(capacity); }

  void SetTimer(int64_t delayMs, void* context) override
  {
    m_state->Later(delayMs, [context](Cdm& cdm) { cdm.TimerExpired(context); });
  }

  cdm::Time GetCurrentWallTime() override
  {
    struct timeval now;
    gettimeofday(&now, nullptr);
    return static_cast<cdm::Time>(now.tv_sec) + now.tv_usec / 1e6;
  }

  void OnInitialized(bool success) override
  {
    Guard guard(m_state->service->GetMonitor());
    m_state->initDone = true;
    m_state->initOk = success;
    m_state->service->GetMonitor().Wake();
  }

  void OnResolveKeyStatusPromise(uint32_t id, KeyStatusT) override { Settle(id, true); }
  void OnResolvePromise(uint32_t id) override { Settle(id, true); }

  void OnResolveNewSessionPromise(uint32_t id, const char* session, uint32_t size) override
  {
    Guard guard(m_state->service->GetMonitor());
    const auto it = m_state->promises.find(id);
    if (it != m_state->promises.end())
      it->second.session = Text(session, size);
    SettleLocked(id, true);
  }

  void OnRejectPromise(
      uint32_t id, cdm::Exception exception, uint32_t code, const char* text, uint32_t size) override
  {
    cdm_log("cdm: Widevine refused: exception %u, system code %u: %.*s",
            static_cast<unsigned int>(exception), static_cast<unsigned int>(code),
            text ? static_cast<int>(std::min<uint32_t>(size, 160)) : 0, text ? text : "");
    Settle(id, false);
  }

  void OnSessionMessage(const char* session,
                        uint32_t sessionSize,
                        cdm::MessageType type,
                        const char* message,
                        uint32_t size) override
  {
    // its kind and size only: a message is not for a log
    cdm_log("cdm: a message of type %u, %u bytes", static_cast<unsigned int>(type),
            static_cast<unsigned int>(size));
    if (size > MAX_MESSAGE || (size > 0 && !message))
      return;
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(message);
    Event event{Event::Type::kMessage, Text(session, sessionSize), {bytes, bytes + size}};
    Guard guard(m_state->service->GetMonitor());
    m_state->sessions[event.session].messages++;
    m_state->AddEvent(std::move(event));
  }

  void OnSessionKeysChange(const char* session,
                           uint32_t sessionSize,
                           bool,
                           const KeyInformationT* keys,
                           uint32_t count) override
  {
    const std::string id = Text(session, sessionSize);
    Guard guard(m_state->service->GetMonitor());
    m_state->sessions[id].keyChanges++;
    for (uint32_t i = 0; keys && i < count; ++i)
      m_state->AddEvent(Event{Event::Type::kKey,
                              id,
                              {keys[i].key_id, keys[i].key_id + keys[i].key_id_size},
                              static_cast<uint32_t>(keys[i].status)});
    m_state->service->GetMonitor().Wake();
  }

  void OnExpirationChange(const char* session, uint32_t size, cdm::Time) override
  {
    Guard guard(m_state->service->GetMonitor());
    m_state->AddEvent(Event{Event::Type::kExpiration, Text(session, size), {}});
  }

  void OnSessionClosed(const char* session, uint32_t size) override
  {
    Guard guard(m_state->service->GetMonitor());
    m_state->sessions.erase(Text(session, size));
    m_state->AddEvent(Event{Event::Type::kClosed, Text(session, size), {}});
  }

  void SendPlatformChallenge(const char*, uint32_t, const char*, uint32_t) override
  {
    cdm_log("cdm: Widevine asked for a platform challenge, which the Vita can not answer");
    m_state->Later(0, [](Cdm& cdm) { cdm.NoPlatformChallenge(); });
  }

  void EnableOutputProtection(uint32_t mask) override
  {
    cdm_log("cdm: Widevine asked for output protection 0x%x, which there is none of",
            static_cast<unsigned int>(mask));
  }

  void QueryOutputProtectionStatus() override
  {
    m_state->Later(0, [](Cdm& cdm) { cdm.OutputProtection(); });
  }

  void OnDeferredInitializationDone(cdm::StreamType, cdm::Status) override {}

  cdm::FileIO* CreateFileIO(cdm::FileIOClient* client) override
  {
    return new HostFile(m_state, client);
  }

  void RequestStorageId(uint32_t version) override
  {
    m_state->Later(0, [version](Cdm& cdm) { cdm.NoStorageId(version); });
  }

private:
  static std::string Text(const char* text, uint32_t size)
  {
    return text ? std::string(text, size) : std::string();
  }

  void Settle(uint32_t id, bool resolved)
  {
    Guard guard(m_state->service->GetMonitor());
    SettleLocked(id, resolved);
  }

  void SettleLocked(uint32_t id, bool resolved)
  {
    const auto it = m_state->promises.find(id);
    if (it == m_state->promises.end())
      return;
    (resolved ? it->second.resolved : it->second.rejected) = true;
    m_state->service->GetMonitor().Wake();
  }

  InstanceState* m_state;
};

class Host10 final : public HostOf<cdm::Host_10, cdm::KeyStatus, cdm::KeyInformation>
{
  using HostOf::HostOf;
};

class Host11 final : public HostOf<cdm::Host_11, cdm::KeyStatus, cdm::KeyInformation>
{
  using HostOf::HostOf;
  void ReportMetrics(cdm::MetricName, uint64_t) override {}
};

class Host12 final : public HostOf<cdm::Host_12, cdm::KeyStatus_2, cdm::KeyInformation_2>
{
  using HostOf::HostOf;
  void ReportMetrics(cdm::MetricName, uint64_t) override {}
};

template<class HostT, class BaseT>
void* GetHostOf(InstanceState* state, std::shared_ptr<void>& slot)
{
  if (!slot)
    slot = std::make_shared<HostT>(state);
  // the module casts this back to exactly the base
  return static_cast<BaseT*>(static_cast<HostT*>(slot.get()));
}

void* GetHost(int version, void* user)
{
  InstanceState* state = static_cast<InstanceState*>(user);
  switch (version)
  {
    case cdm::Host_10::kVersion:
      return GetHostOf<Host10, cdm::Host_10>(state, state->hosts[0]);
    case cdm::Host_11::kVersion:
      return GetHostOf<Host11, cdm::Host_11>(state, state->hosts[1]);
    case cdm::Host_12::kVersion:
      return GetHostOf<Host12, cdm::Host_12>(state, state->hosts[2]);
    default:
      return nullptr;
  }
}

template<class T>
bool MakeCdm(InstanceState& state, const Module& module, const std::string& keySystem)
{
  void* cdm = module.create(T::kVersion, keySystem.data(),
                            static_cast<uint32_t>(keySystem.size()), GetHost, &state);
  if (!cdm)
    return false;
  cdm_log("cdm: using interface %d", static_cast<int>(T::kVersion));
  state.cdm = std::make_unique<CdmOf<T>>(cdm);
  return true;
}

using Bytes = std::vector<uint8_t>;

std::shared_ptr<Bytes> Copy(const uint8_t* data, uint32_t size)
{
  return std::make_shared<Bytes>(data, data + (data ? size : 0));
}

// Make a call that answers with a promise, wait until settled says it has
// what it waits for, and say whether the promise was kept
bool Ask(const std::shared_ptr<InstanceState>& state,
         std::function<void(Cdm&, uint32_t)> call,
         const std::function<bool(const Promise&)>& settled)
{
  Service& service = *state->service;
  uint32_t id;
  {
    Guard guard(service.GetMonitor());
    id = ++state->nextPromise;
    state->promises[id];
  }
  bool ok = service.Run(state.get(),
                        [state, id, call = std::move(call)]()
                        {
                          if (state->cdm)
                            call(*state->cdm, id);
                        });
  if (ok)
    ok = service.WaitFor(
        [&]()
        {
          const Promise& promise = state->promises[id];
          return promise.rejected || settled(promise);
        });
  Guard guard(service.GetMonitor());
  ok = ok && !state->promises[id].rejected;
  state->promises.erase(id);
  return ok;
}

// A caller's input, copied: see Service::Run
struct Input
{
  cdm::InputBuffer_2 in{};

  static bool IsValid(const cdm::InputBuffer_2& from)
  {
    return from.data_size <= MAX_INPUT && from.key_id_size <= 512 && from.iv_size <= 16 &&
           from.num_subsamples <= 4096;
  }

  explicit Input(const cdm::InputBuffer_2& from) : in(from)
  {
    in.data = Keep(m_data, from.data, from.data_size, in.data_size);
    in.key_id = Keep(m_keyId, from.key_id, from.key_id_size, in.key_id_size);
    in.iv = Keep(m_iv, from.iv, from.iv_size, in.iv_size);
    in.subsamples = Keep(m_subsamples, from.subsamples, from.num_subsamples, in.num_subsamples);
  }
  Input(const Input&) = delete;
  Input& operator=(const Input&) = delete;

private:
  template<class T>
  static const T* Keep(std::vector<T>& to, const T* from, uint32_t count, uint32_t& kept)
  {
    if (from)
      to.assign(from, from + count);
    kept = static_cast<uint32_t>(to.size());
    return to.empty() ? nullptr : to.data();
  }

  Bytes m_data;
  Bytes m_keyId;
  Bytes m_iv;
  std::vector<cdm::SubsampleEntry> m_subsamples;
};

bool Resolved(const Promise& promise)
{
  return promise.resolved;
}

} // unnamed namespace

const char* ErrorText(Error error)
{
  switch (error)
  {
    case Error::kNone:
      return "no error";
    case Error::kNoFile:
      return "libwidevinecdm.so is not there. Kodi does not come with it: you have to provide it";
    case Error::kNotElf:
      return "libwidevinecdm.so is damaged, or not a Linux library";
    case Error::kWrongArch:
      return "libwidevinecdm.so is not for 32-bit ARM, which the Vita needs";
    case Error::kNotLoaded:
      return "libwidevinecdm.so could not be loaded; the lines above say why. It needs "
             "kubridge.skprx under *KERNEL in ux0:tai/config.txt, and enough free memory";
    case Error::kNoEntryPoints:
      return "libwidevinecdm.so is not a content decryption module";
    case Error::kNoInterface:
      return "this version of libwidevinecdm.so has no interface Kodi knows (10, 11 or 12)";
    case Error::kInitRefused:
      return "Widevine refused to initialise";
    case Error::kRestartRequired:
      return "Widevine stopped working. Restart Kodi to use it again";
  }
  return "unknown error";
}

void SetHangTimeout(int milliseconds)
{
  g_hangTimeoutMs = milliseconds;
}

Instance::Instance(std::shared_ptr<InstanceState> state) : m_state(std::move(state))
{
}

std::unique_ptr<Instance> Instance::Create(const std::string& modulePath,
                                           const std::string& keySystem,
                                           const std::string& storage,
                                           bool distinctiveIdentifier,
                                           bool persistentState,
                                           Error& error)
{
  Service* service = Service::Get();
  if (!service)
  {
    error = Error::kRestartRequired;
    return nullptr;
  }
  error = service->Load(modulePath);
  if (error != Error::kNone)
    return nullptr;

  auto state = std::make_shared<InstanceState>();
  state->service = service;
  state->storage = storage;
  // from here the destructor lets go of what there is
  std::unique_ptr<Instance> instance(new Instance(state));

  auto made = std::make_shared<bool>(false);
  if (!service->Run(state.get(),
                    [state, made, keySystem, distinctiveIdentifier, persistentState]()
                    {
                      const Module& module = state->service->GetModule();
                      *made = MakeCdm<cdm::ContentDecryptionModule_12>(*state, module, keySystem) ||
                              MakeCdm<cdm::ContentDecryptionModule_11>(*state, module, keySystem) ||
                              MakeCdm<cdm::ContentDecryptionModule_10>(*state, module, keySystem);
                      if (*made)
                        state->cdm->Initialize(distinctiveIdentifier, persistentState);
                    }))
  {
    error = Error::kRestartRequired;
    return nullptr;
  }
  if (!*made)
  {
    error = Error::kNoInterface;
    return nullptr;
  }
  if (!service->WaitFor([&state]() { return state->initDone; }))
  {
    error = Error::kRestartRequired;
    return nullptr;
  }
  Guard guard(service->GetMonitor());
  if (!state->initOk)
  {
    error = Error::kInitRefused;
    return nullptr;
  }
  return instance;
}

Instance::~Instance()
{
  // Once stopped, the module still has the state's address. Its threads may
  // not all have stopped, so the state stays, at the cost of a leak.
  const bool ok = m_state->service->Run(nullptr,
                                        [state = m_state]()
                                        {
                                          if (state->cdm)
                                            state->cdm->Destroy();
                                          state->cdm.reset();
                                          state->service->DropInstance(state.get());
                                        });
  if (!ok)
    new std::shared_ptr<InstanceState>(m_state);
}

void Instance::SetServerCertificate(const uint8_t* data, uint32_t size)
{
  Ask(
      m_state, [bytes = Copy(data, size)](Cdm& cdm, uint32_t id)
      { cdm.SetServerCertificate(id, bytes->data(), static_cast<uint32_t>(bytes->size())); },
      Resolved);
}

bool Instance::CreateSession(cdm::SessionType type,
                             cdm::InitDataType initType,
                             const uint8_t* data,
                             uint32_t size)
{
  if (!data || size == 0 || size > MAX_MESSAGE)
    return false;
  return Ask(
      m_state, [type, initType, bytes = Copy(data, size)](Cdm& cdm, uint32_t id)
      { cdm.CreateSession(id, type, initType, bytes->data(), static_cast<uint32_t>(bytes->size())); },
      [this](const Promise& promise)
      {
        const auto it = m_state->sessions.find(promise.session);
        return promise.resolved && it != m_state->sessions.end() && it->second.messages > 0;
      });
}

bool Instance::LoadSession(cdm::SessionType type, const std::string& session)
{
  return Ask(
      m_state,
      [type, session](Cdm& cdm, uint32_t id) { cdm.LoadSession(id, type, session); }, Resolved);
}

bool Instance::UpdateSession(const std::string& session, const uint8_t* data, uint32_t size)
{
  if (!data || size == 0 || size > MAX_INPUT)
    return false;

  SessionState before;
  {
    Guard guard(m_state->service->GetMonitor());
    const auto it = m_state->sessions.find(session);
    if (it != m_state->sessions.end())
      before = it->second;
  }
  if (!Ask(
          m_state, [session, bytes = Copy(data, size)](Cdm& cdm, uint32_t id)
          { cdm.UpdateSession(id, session, bytes->data(), static_cast<uint32_t>(bytes->size())); },
          Resolved))
    return false;

  // InputStream Adaptive looks for the keys as soon as this returns. A
  // renewal is for keys it has, and is not worth holding playback for.
  if (before.keyChanges == 0)
    m_state->service->WaitUpTo(KEYS_GRACE_MS,
                               [&]()
                               {
                                 const auto it = m_state->sessions.find(session);
                                 return it == m_state->sessions.end() ||
                                        it->second.keyChanges != 0 ||
                                        it->second.messages != before.messages;
                               });
  return true;
}

bool Instance::CloseSession(const std::string& session)
{
  return Ask(
      m_state, [session](Cdm& cdm, uint32_t id) { cdm.CloseSession(id, session); }, Resolved);
}

bool Instance::RemoveSession(const std::string& session)
{
  return Ask(
      m_state, [session](Cdm& cdm, uint32_t id) { cdm.RemoveSession(id, session); }, Resolved);
}

cdm::Status Instance::Decrypt(const cdm::InputBuffer_2& in, cdm::DecryptedBlock* out)
{
  cdm::Buffer* target = out ? out->DecryptedBuffer() : nullptr;
  if (!target || !in.data || in.data_size == 0 || !Input::IsValid(in) ||
      target->Capacity() < in.data_size)
    return cdm::kDecryptError;

  struct Call
  {
    explicit Call(const cdm::InputBuffer_2& from) : input(from) {}
    Input input;
    HostBlock block;
    cdm::Status status{cdm::kDecryptError};
  };
  auto call = std::make_shared<Call>(in);
  if (!m_state->service->Run(m_state.get(),
                             [state = m_state, call]()
                             {
                               if (state->cdm)
                                 call->status = state->cdm->Decrypt(call->input.in, &call->block);
                             }))
    return cdm::kDecryptError;
  if (call->status != cdm::kSuccess)
    return call->status;

  // Decryption keeps a sample's size. With another one the caller would put
  // the clear and the decrypted parts back together wrongly.
  cdm::Buffer* result = call->block.DecryptedBuffer();
  if (!result || result->Size() != in.data_size)
    return cdm::kDecryptError;
  memcpy(target->Data(), result->Data(), in.data_size);
  target->SetSize(in.data_size);
  out->SetTimestamp(call->block.Timestamp());
  return cdm::kSuccess;
}

cdm::Status Instance::InitializeVideoDecoder(const cdm::VideoDecoderConfig_3& config)
{
  if (config.extra_data_size > MAX_MESSAGE)
    return cdm::kInitializationError;
  auto status = std::make_shared<cdm::Status>(cdm::kInitializationError);
  m_state->service->Run(
      m_state.get(),
      [state = m_state, status, config, extra = Copy(config.extra_data, config.extra_data_size)]()
      {
        cdm::VideoDecoderConfig_3 own = config;
        own.extra_data = extra->data();
        own.extra_data_size = static_cast<uint32_t>(extra->size());
        if (state->cdm)
          *status = state->cdm->InitializeVideoDecoder(own);
      });
  // not read after a hang, when the module may still write it
  if (m_state->service->IsDead())
    return cdm::kInitializationError;
  cdm_log("cdm: Widevine's decoder for %dx%d: %s", config.coded_size.width,
          config.coded_size.height, *status == cdm::kSuccess ? "ready" : "refused");
  return *status;
}

void Instance::DeinitializeDecoder(cdm::StreamType type)
{
  m_state->service->Run(m_state.get(),
                        [state = m_state, type]()
                        {
                          if (state->cdm)
                            state->cdm->DeinitializeDecoder(type);
                        });
}

void Instance::ResetDecoder(cdm::StreamType type)
{
  m_state->service->Run(m_state.get(),
                        [state = m_state, type]()
                        {
                          if (state->cdm)
                            state->cdm->ResetDecoder(type);
                        });
}

cdm::Status Instance::DecodeFrame(const cdm::InputBuffer_2& in, Frame& frame)
{
  if (!Input::IsValid(in))
    return cdm::kDecodeError;

  struct Call
  {
    explicit Call(const cdm::InputBuffer_2& from) : input(from) {}
    Input input;
    HostFrame frame;
    cdm::Status status{cdm::kDecodeError};
  };
  auto call = std::make_shared<Call>(in);
  if (!m_state->service->Run(m_state.get(),
                             [state = m_state, call]()
                             {
                               if (state->cdm)
                                 call->status =
                                     state->cdm->DecodeFrame(call->input.in, &call->frame);
                             }))
    return cdm::kDecodeError;
  if (call->status == cdm::kSuccess && !call->frame.Take(frame))
    return cdm::kDecodeError;
  return call->status;
}

bool Instance::NextEvent(Event& event)
{
  Guard guard(m_state->service->GetMonitor());
  if (m_state->events.empty())
    return false;
  event = std::move(m_state->events.front());
  m_state->events.pop_front();
  return true;
}

} // namespace vitacdm
