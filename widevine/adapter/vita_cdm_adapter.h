/*
 * Kodi Vita: media::CdmAdapter over the Vita's CDM service.
 *
 * Copyright 2026 Kodi Vita contributors
 * Licensed under the GNU General Public License version 2.
 */

/*
 * Stands in for the class of the same name in InputStream Adaptive's
 * lib/cdm, with the methods its Widevine decrypter calls. Included by
 * cdm/media/cdm/cdm_adapter.h, after CdmAdapterClient and CdmVideoFrame,
 * where the build has ISA_VITA_CDM.
 *
 * The decrypter expects a session's first message, and a licence's keys, to
 * have reached the client when the call that asked for them returns. The
 * client is called only from within calls to this class. What the module
 * says in between, as a licence renewal, waits for the next Decrypt.
 */
#pragma once

#include "cdm_service.h"

#include <memory>
#include <mutex>
#include <string>

namespace media
{

class CdmAdapter
{
public:
  CdmAdapter(const std::string& key_system,
             const std::string& cdm_path,
             const std::string& base_path,
             const CdmConfig& cdm_config,
             CdmAdapterClient* client);

  CdmAdapter(const CdmAdapter&) = delete;
  CdmAdapter& operator=(const CdmAdapter&) = delete;

  bool valid() const { return m_instance != nullptr; }
  void RemoveClient();

  // The decrypter's promise IDs are not used: it never looks at one, and its
  // sessions share the numbers
  void SetServerCertificate(uint32_t promise_id, const uint8_t* data, uint32_t size);
  void CreateSessionAndGenerateRequest(uint32_t promise_id,
                                       cdm::SessionType session_type,
                                       cdm::InitDataType init_data_type,
                                       const uint8_t* init_data,
                                       uint32_t init_data_size);
  void LoadSession(uint32_t promise_id,
                   cdm::SessionType session_type,
                   const char* session_id,
                   uint32_t session_id_size);
  void UpdateSession(uint32_t promise_id,
                     const char* session_id,
                     uint32_t session_id_size,
                     const uint8_t* response,
                     uint32_t response_size);
  void CloseSession(uint32_t promise_id, const char* session_id, uint32_t session_id_size);
  void RemoveSession(uint32_t promise_id, const char* session_id, uint32_t session_id_size);

  cdm::Status Decrypt(const cdm::InputBuffer_2& encrypted_buffer,
                      cdm::DecryptedBlock* decrypted_buffer);

  // A licence may let video out only as pictures. The module then decodes it,
  // as on any computer without a secure video path.
  cdm::Status InitializeVideoDecoder(const cdm::VideoDecoderConfig_3& config);
  void DeinitializeDecoder(cdm::StreamType decoder_type);
  void ResetDecoder(cdm::StreamType decoder_type);
  cdm::Status DecryptAndDecodeFrame(const cdm::InputBuffer_2& encrypted_buffer,
                                    CdmVideoFrame* video_frame);

private:
  void Deliver();

  std::unique_ptr<vitacdm::Instance> m_instance;
  std::mutex m_clientMutex;
  CdmAdapterClient* m_client;
};

} // namespace media
