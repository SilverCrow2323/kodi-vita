/*
 * Kodi Vita: the thread that runs the user's Widevine module.
 *
 * The host follows VitaSurf's vita/cdm/cdm_eme.cpp.
 * Copyright 2026 VitaSurf contributors and Kodi Vita contributors
 * Licensed under the GNU General Public License version 2.
 */

/*
 * The module is loaded once per process and never unloaded. One service
 * thread makes every call into it: instances, sessions, Decrypt, timers and
 * file completions. A caller posts a request and waits for the answer.
 *
 * What the module tells its host (messages, keys) is queued, and handed out
 * by Instance::NextEvent on the thread that asks. InputStream Adaptive's
 * objects are therefore only ever called back from its own threads.
 */
#pragma once

#include "cdm/media/cdm/api/content_decryption_module.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace vitacdm
{

enum class Error
{
  kNone,
  kNoFile,          // no libwidevinecdm.so
  kNotElf,          // unreadable, truncated, or not an ELF file
  kWrongArch,       // an ELF file, but not a 32-bit ARM one
  kNotLoaded,       // no memory, no kubridge, no system call bridge, bad file
  kNoEntryPoints,   // loaded, but it is not a CDM
  kNoInterface,     // it offers none of interfaces 12, 11 and 10
  kInitRefused,     // the instance refused to initialise
  kRestartRequired, // the module stopped or hung: only a restart helps
};

/** What to tell the user about an error. */
const char* ErrorText(Error error);

struct Event
{
  enum class Type
  {
    kMessage,
    kKey, // one per key: data is its ID, status its cdm::KeyStatus
    kExpiration,
    kClosed,
  };

  Type type;
  std::string session;
  std::vector<uint8_t> data;
  uint32_t status{0};
};

/** A picture the module has decoded: 8-bit 4:2:0, in planes. */
struct Frame
{
  cdm::VideoFormat format{cdm::kUnknownVideoFormat};
  cdm::Size size{0, 0};
  uint32_t offset[cdm::kMaxPlanes]{};
  uint32_t stride[cdm::kMaxPlanes]{};
  cdm::ColorSpace colorSpace{};
  int64_t timestamp{0};
  std::shared_ptr<cdm::Buffer> data;
};

struct InstanceState;

/** One CDM instance. Any thread may call it. */
class Instance
{
public:
  /**
   * Load the module if that is still to be done, and make an instance.
   *
   * \param storage a directory for the module's own files, made when it
   *                first writes one
   * \return null on failure, with the reason in error
   */
  static std::unique_ptr<Instance> Create(const std::string& modulePath,
                                          const std::string& keySystem,
                                          const std::string& storage,
                                          bool distinctiveIdentifier,
                                          bool persistentState,
                                          Error& error);
  ~Instance();

  Instance(const Instance&) = delete;
  Instance& operator=(const Instance&) = delete;

  void SetServerCertificate(const uint8_t* data, uint32_t size);

  /** Returns once the session's first message is queued, or on failure. */
  bool CreateSession(cdm::SessionType type,
                     cdm::InitDataType initType,
                     const uint8_t* data,
                     uint32_t size);
  bool LoadSession(cdm::SessionType type, const std::string& session);

  /**
   * Returns once the module has taken the response and, for a session that
   * had no keys, once its keys are queued.
   */
  bool UpdateSession(const std::string& session, const uint8_t* data, uint32_t size);
  bool CloseSession(const std::string& session);
  bool RemoveSession(const std::string& session);

  /**
   * Decrypt into out, whose DecryptedBuffer() must have room for the input's
   * size. out is written only when the result is kSuccess.
   */
  cdm::Status Decrypt(const cdm::InputBuffer_2& in, cdm::DecryptedBlock* out);

  /**
   * The module's own decoder, for keys whose licence lets decrypted video out
   * only as pictures. DecodeFrame with no data asks for those still inside.
   */
  cdm::Status InitializeVideoDecoder(const cdm::VideoDecoderConfig_3& config);
  void DeinitializeDecoder(cdm::StreamType type);
  void ResetDecoder(cdm::StreamType type);
  cdm::Status DecodeFrame(const cdm::InputBuffer_2& in, Frame& frame);

  /** The oldest event not yet handed out; false when there is none. */
  bool NextEvent(Event& event);

private:
  explicit Instance(std::shared_ptr<InstanceState> state);

  std::shared_ptr<InstanceState> m_state;
};

/** For tests: shorten the wait after which a silent module counts as hung. */
void SetHangTimeout(int milliseconds);

} // namespace vitacdm
