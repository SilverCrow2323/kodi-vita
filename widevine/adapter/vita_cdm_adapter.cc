/*
 * Kodi Vita: media::CdmAdapter over the Vita's CDM service.
 *
 * Copyright 2026 Kodi Vita contributors
 * Licensed under the GNU General Public License version 2.
 */

#include "cdm/media/cdm/cdm_adapter.h"

#include "cdm/debug.h"

#include <cstring>

using namespace CDM_DBG;

namespace media
{
namespace
{
// media::limits' kMinCertificateLength and kMaxCertificateLength, whose header
// does not know the Vita
constexpr uint32_t MIN_CERTIFICATE = 128;
constexpr uint32_t MAX_CERTIFICATE = 16 * 1024;
} // unnamed namespace

CdmAdapter::CdmAdapter(const std::string& key_system,
                       const std::string& cdm_path,
                       const std::string& base_path,
                       const CdmConfig& cdm_config,
                       CdmAdapterClient* client)
  : m_client(client)
{
  vitacdm::Error error;
  m_instance = vitacdm::Instance::Create(cdm_path, key_system, base_path,
                                         cdm_config.allow_distinctive_identifier,
                                         cdm_config.allow_persistent_state, error);
  if (!m_instance)
    Log(LogLevel::ERROR, "%s (%s)", vitacdm::ErrorText(error), cdm_path.c_str());
}

void CdmAdapter::RemoveClient()
{
  std::lock_guard<std::mutex> lock(m_clientMutex);
  m_client = nullptr;
}

// Hand the client what the module has said, in the order it said it
void CdmAdapter::Deliver()
{
  std::lock_guard<std::mutex> lock(m_clientMutex);
  vitacdm::Event event;
  while (m_client && m_instance->NextEvent(event))
  {
    CdmAdapterClient::CDMADPMSG kind = CdmAdapterClient::kSessionMessage;
    switch (event.type)
    {
      case vitacdm::Event::Type::kMessage:
        break;
      case vitacdm::Event::Type::kKey:
        kind = CdmAdapterClient::kSessionKeysChange;
        break;
      case vitacdm::Event::Type::kExpiration:
        kind = CdmAdapterClient::kSessionExpired;
        break;
      case vitacdm::Event::Type::kClosed:
        kind = CdmAdapterClient::kSessionClosed;
        break;
    }
    m_client->OnCDMMessage(event.session.c_str(), static_cast<uint32_t>(event.session.size()), kind,
                           event.data.data(), event.data.size(), event.status);
  }
}

void CdmAdapter::SetServerCertificate(uint32_t, const uint8_t* data, uint32_t size)
{
  if (!valid() || size < MIN_CERTIFICATE || size > MAX_CERTIFICATE)
    return;
  m_instance->SetServerCertificate(data, size);
}

void CdmAdapter::CreateSessionAndGenerateRequest(uint32_t,
                                                 cdm::SessionType session_type,
                                                 cdm::InitDataType init_data_type,
                                                 const uint8_t* init_data,
                                                 uint32_t init_data_size)
{
  if (!valid())
    return;
  if (!m_instance->CreateSession(session_type, init_data_type, init_data, init_data_size))
    Log(LogLevel::ERROR, "Widevine made no licence request");
  Deliver();
}

void CdmAdapter::LoadSession(uint32_t,
                             cdm::SessionType session_type,
                             const char* session_id,
                             uint32_t session_id_size)
{
  if (!valid())
    return;
  m_instance->LoadSession(session_type, std::string(session_id, session_id_size));
  Deliver();
}

void CdmAdapter::UpdateSession(uint32_t,
                               const char* session_id,
                               uint32_t session_id_size,
                               const uint8_t* response,
                               uint32_t response_size)
{
  if (!valid())
    return;
  if (!m_instance->UpdateSession(std::string(session_id, session_id_size), response, response_size))
    Log(LogLevel::ERROR, "Widevine did not accept the licence server's answer");
  Deliver();
}

void CdmAdapter::CloseSession(uint32_t, const char* session_id, uint32_t session_id_size)
{
  if (!valid())
    return;
  m_instance->CloseSession(std::string(session_id, session_id_size));
  Deliver();
}

void CdmAdapter::RemoveSession(uint32_t, const char* session_id, uint32_t session_id_size)
{
  if (!valid())
    return;
  m_instance->RemoveSession(std::string(session_id, session_id_size));
  Deliver();
}

cdm::Status CdmAdapter::Decrypt(const cdm::InputBuffer_2& encrypted_buffer,
                                cdm::DecryptedBlock* decrypted_buffer)
{
  if (!valid())
    return cdm::kDecryptError;
  const cdm::Status status = m_instance->Decrypt(encrypted_buffer, decrypted_buffer);
  Deliver();
  return status;
}

cdm::Status CdmAdapter::InitializeVideoDecoder(const cdm::VideoDecoderConfig_3& config)
{
  return valid() ? m_instance->InitializeVideoDecoder(config) : cdm::kInitializationError;
}

void CdmAdapter::DeinitializeDecoder(cdm::StreamType decoder_type)
{
  if (valid())
    m_instance->DeinitializeDecoder(decoder_type);
}

void CdmAdapter::ResetDecoder(cdm::StreamType decoder_type)
{
  if (valid())
    m_instance->ResetDecoder(decoder_type);
}

cdm::Status CdmAdapter::DecryptAndDecodeFrame(const cdm::InputBuffer_2& encrypted_buffer,
                                              CdmVideoFrame* video_frame)
{
  if (!valid())
    return cdm::kDecodeError;
  vitacdm::Frame frame;
  const cdm::Status status = m_instance->DecodeFrame(encrypted_buffer, frame);
  Deliver();
  if (status != cdm::kSuccess)
    return status;

  // into one of Kodi's buffers, which are for this thread to ask for
  cdm::Buffer* buffer = nullptr;
  {
    std::lock_guard<std::mutex> lock(m_clientMutex);
    if (m_client)
      buffer = m_client->AllocateBuffer(frame.data->Size());
  }
  if (!buffer)
    return cdm::kDecodeError;
  if (buffer->Capacity() < frame.data->Size())
  {
    buffer->Destroy();
    return cdm::kDecodeError;
  }
  memcpy(buffer->Data(), frame.data->Data(), frame.data->Size());
  buffer->SetSize(frame.data->Size());
  video_frame->SetFrameBuffer(buffer);
  video_frame->SetFormat(frame.format);
  video_frame->SetSize(frame.size);
  video_frame->SetColorSpace(frame.colorSpace);
  video_frame->SetTimestamp(frame.timestamp);
  for (uint32_t i = 0; i < cdm::kMaxPlanes; ++i)
  {
    const cdm::VideoPlane plane = static_cast<cdm::VideoPlane>(i);
    video_frame->SetPlaneOffset(plane, frame.offset[i]);
    video_frame->SetStride(plane, frame.stride[i]);
  }
  return cdm::kSuccess;
}

} // namespace media
