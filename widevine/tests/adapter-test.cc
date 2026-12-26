/*
 * Kodi Vita: media::CdmAdapter against the stand-in module (fake-cdm.cpp),
 * called as InputStream Adaptive's Widevine decrypter calls it.
 *
 *   adapter-test CASE MODULE STORAGE_DIR
 *
 * The case "real" is for a real Widevine module, which run.sh does not have:
 * instances are made and asked for a licence request, which goes nowhere.
 *
 * A case is a process, as the module is loaded once in one. run.sh runs them.
 * Licensed under the GNU General Public License version 2.
 */

#include "cdm/debug.h"
#include "cdm/media/cdm/cdm_adapter.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include <pthread.h>
#include <unistd.h>

namespace
{

#define CHECK(what) \
  do \
  { \
    if (!(what)) \
    { \
      printf("FAIL: %s:%d: %s\n", __FILE__, __LINE__, #what); \
      fflush(stdout); \
      _exit(1); \
    } \
  } while (0)

std::string g_log;
std::mutex g_logMutex;

void Log(const CDM_DBG::LogLevel, const char* line)
{
  std::lock_guard<std::mutex> lock(g_logMutex);
  g_log += line;
  g_log += '\n';
  if (getenv("VERBOSE"))
    printf("  %s\n", line);
}

bool Logged(const char* text)
{
  std::lock_guard<std::mutex> lock(g_logMutex);
  return g_log.find(text) != std::string::npos;
}

int64_t Now()
{
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// As CWVCdmAdapter and CWVCencSingleSampleDecrypter keep what they are told
struct Client : media::CdmAdapterClient
{
  std::string session;
  std::string challenge;
  int messages{0};
  int keys{0};
  // threads that may call back; others are a failure
  std::vector<pthread_t> callers{pthread_self()};

  void OnCDMMessage(const char* sid,
                    uint32_t size,
                    CDMADPMSG msg,
                    const uint8_t* data,
                    size_t dataSize,
                    uint32_t status) override
  {
    bool known = false;
    for (pthread_t caller : callers)
      known = known || pthread_equal(caller, pthread_self());
    CHECK(known);
    if (msg == kSessionMessage)
    {
      session.assign(sid, size);
      challenge.assign(reinterpret_cast<const char*>(data), dataSize);
      messages++;
    }
    else if (msg == kSessionKeysChange)
    {
      CHECK(dataSize == 16 && data[0] == 0xa0 && status == 0);
      keys++;
    }
  }
  cdm::Buffer* AllocateBuffer(size_t size) override;
};

class Buffer : public cdm::Buffer
{
public:
  explicit Buffer(size_t size) : m_data(size, 0xcc) {}
  void Destroy() override {}
  uint32_t Capacity() const override { return static_cast<uint32_t>(m_data.size()); }
  uint8_t* Data() override { return m_data.data(); }
  void SetSize(uint32_t size) override { m_data.resize(size); }
  uint32_t Size() const override { return static_cast<uint32_t>(m_data.size()); }

private:
  std::vector<uint8_t> m_data;
};

cdm::Buffer* Client::AllocateBuffer(size_t size)
{
  // Kodi's own buffers, for the thread its codec is on
  return new Buffer(size);
}

class Block : public cdm::DecryptedBlock
{
public:
  void SetDecryptedBuffer(cdm::Buffer* buffer) override { m_buffer = buffer; }
  cdm::Buffer* DecryptedBuffer() override { return m_buffer; }
  void SetTimestamp(int64_t time) override { m_time = time; }
  int64_t Timestamp() const override { return m_time; }

private:
  cdm::Buffer* m_buffer{nullptr};
  int64_t m_time{0};
};

const uint8_t KEY[17] = "0123456789abcdef";
const uint8_t KID[16] = {0xa0};
const uint8_t IV[16] = {9, 8, 7, 6, 5, 4, 3, 2, 1};

std::string g_module;
std::string g_storage;

std::shared_ptr<media::CdmAdapter> Make(Client& client)
{
  return std::make_shared<media::CdmAdapter>("com.widevine.alpha", g_module, g_storage,
                                             media::CdmConfig(false, true), &client);
}

void Open(media::CdmAdapter& adapter, Client& client)
{
  const uint8_t init[] = "pssh";
  adapter.CreateSessionAndGenerateRequest(1, cdm::kTemporary, cdm::kCenc, init, 4);
  // without a wait of any kind: the decrypter reads these at once
  CHECK(client.messages == 1 && client.challenge == "request" && !client.session.empty());
}

void Update(media::CdmAdapter& adapter, Client& client, const char* text)
{
  adapter.UpdateSession(2, client.session.data(), static_cast<uint32_t>(client.session.size()),
                        reinterpret_cast<const uint8_t*>(text),
                        static_cast<uint32_t>(strlen(text)));
}

void Licence(media::CdmAdapter& adapter, Client& client)
{
  Update(adapter, client, reinterpret_cast<const char*>(KEY));
  CHECK(client.keys == 1);
}

// Decrypts size bytes. On success they must be right, on failure not touched
cdm::Status Decrypt(media::CdmAdapter& adapter, uint32_t size)
{
  std::vector<uint8_t> clear(size), cipher(size);
  for (uint32_t i = 0; i < size; ++i)
  {
    clear[i] = static_cast<uint8_t>(i * 7 + size);
    cipher[i] = clear[i] ^ KEY[i % 16] ^ IV[i % 16];
  }
  cdm::SubsampleEntry subsample{0, size};
  cdm::InputBuffer_2 in{};
  in.data = cipher.data();
  in.data_size = size;
  in.encryption_scheme = cdm::EncryptionScheme::kCenc;
  in.key_id = KID;
  in.key_id_size = 16;
  in.iv = IV;
  in.iv_size = 16;
  in.subsamples = &subsample;
  in.num_subsamples = 1;
  in.timestamp = 12345;
  Buffer buffer(size);
  Block block;
  block.SetDecryptedBuffer(&buffer);
  const cdm::Status status = adapter.Decrypt(in, &block);
  if (status == cdm::kSuccess)
    CHECK(memcmp(buffer.Data(), clear.data(), size) == 0 && buffer.Size() == size &&
          block.Timestamp() == 12345);
  else
    for (uint32_t i = 0; i < size; ++i)
      CHECK(buffer.Data()[i] == 0xcc);
  return status;
}

void Close(media::CdmAdapter& adapter, Client& client)
{
  adapter.CloseSession(3, client.session.data(), static_cast<uint32_t>(client.session.size()));
}

// a whole playback, a renewal in it, then again: a fresh instance, one module
void Playback()
{
  for (int round = 0; round < 3; ++round)
  {
    Client client;
    auto adapter = Make(client);
    CHECK(adapter->valid());
    Open(*adapter, client);
    CHECK(Decrypt(*adapter, 100) == cdm::kNoKey);
    Licence(*adapter, client);
    CHECK(Decrypt(*adapter, 12) == cdm::kSuccess);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    // the renewal is there, but only a call may bring it
    CHECK(client.messages == 1);
    CHECK(Decrypt(*adapter, 70000) == cdm::kSuccess);
    CHECK(client.messages == 2 && client.challenge == "renewal");
    // its answer changes no keys, and must not hold playback up for them
    const int64_t before = Now();
    Update(*adapter, client, reinterpret_cast<const char*>(KEY));
    CHECK(Now() - before < 400);
    Close(*adapter, client);
    adapter->RemoveClient();
  }
  CHECK(Logged("Widevine version fake-1.0"));
  char interface[40];
  snprintf(interface, sizeof(interface), "using interface %d", atoi(getenv("INTERFACE")));
  CHECK(Logged(interface));
  // the module's bytes for the server, and session IDs, stay out of the log
  CHECK(!Logged("request ") && !Logged("fake-1\n"));
}

// samples the module refuses or returns short are failures, not output
void BadSamples()
{
  Client client;
  auto adapter = Make(client);
  CHECK(adapter->valid());
  Open(*adapter, client);
  Licence(*adapter, client);
  CHECK(Decrypt(*adapter, 13) == cdm::kDecryptError);
  CHECK(Decrypt(*adapter, 11) == cdm::kDecryptError);
  CHECK(Decrypt(*adapter, 64) == cdm::kSuccess);

  cdm::InputBuffer_2 in{};
  Block none;
  CHECK(adapter->Decrypt(in, &none) == cdm::kDecryptError);
}

void Licences()
{
  Client client;
  auto adapter = Make(client);
  CHECK(adapter->valid());
  const uint8_t init[] = "reject";
  int64_t before = Now();
  adapter->CreateSessionAndGenerateRequest(1, cdm::kTemporary, cdm::kCenc, init, 6);
  CHECK(client.messages == 0 && Now() - before < 2000);
  Open(*adapter, client);
  // a service certificate brings a second request, and no keys
  Update(*adapter, client, "cert");
  CHECK(client.messages == 2 && client.keys == 0);
  // a licence it does not take
  before = Now();
  Update(*adapter, client, "nonsense");
  CHECK(client.keys == 0 && Now() - before < 2000);
  CHECK(Decrypt(*adapter, 32) == cdm::kNoKey);
  Licence(*adapter, client);
  CHECK(Decrypt(*adapter, 32) == cdm::kSuccess);
}

// video and audio from threads of their own, through one adapter
void Threads()
{
  Client client;
  auto adapter = Make(client);
  CHECK(adapter->valid());
  Open(*adapter, client);
  Licence(*adapter, client);
  std::atomic<bool> go{false};
  std::vector<std::thread> threads;
  for (int i = 0; i < 4; ++i)
    threads.emplace_back(
        [&, i]()
        {
          while (!go)
            std::this_thread::yield();
          for (int n = 0; n < 300; ++n)
            CHECK(Decrypt(*adapter, 20 + i * 1000 + n) == cdm::kSuccess);
        });
  for (std::thread& thread : threads)
    client.callers.push_back(thread.native_handle());
  go = true;
  for (std::thread& thread : threads)
    thread.join();
  // timers had their turn meanwhile
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  CHECK(Decrypt(*adapter, 20) == cdm::kSuccess);
  CHECK(client.messages == 2);
}

// a key that lets out pictures alone: the module decodes
void Decoder()
{
  Client client;
  auto adapter = Make(client);
  CHECK(adapter->valid());
  Open(*adapter, client);
  cdm::VideoDecoderConfig_3 config{};
  config.codec = cdm::kCodecH264;
  CHECK(adapter->InitializeVideoDecoder(config) != cdm::kSuccess);
  uint8_t sps[] = "sps";
  config.extra_data = sps;
  config.extra_data_size = 3;
  CHECK(adapter->InitializeVideoDecoder(config) == cdm::kSuccess);

  const auto decode = [&](uint32_t size, media::CdmVideoFrame& frame)
  {
    std::vector<uint8_t> cipher(size);
    for (uint32_t i = 0; i < size; ++i)
      cipher[i] = static_cast<uint8_t>(i + 1) ^ KEY[i % 16] ^ IV[i % 16];
    cdm::InputBuffer_2 in{};
    in.data = size ? cipher.data() : nullptr;
    in.data_size = size;
    in.key_id = KID;
    in.key_id_size = 16;
    in.iv = IV;
    in.iv_size = 16;
    in.timestamp = 777;
    return adapter->DecryptAndDecodeFrame(in, &frame);
  };
  media::CdmVideoFrame frame;
  CHECK(decode(100, frame) == cdm::kNoKey && !frame.FrameBuffer());
  Licence(*adapter, client);
  CHECK(decode(1, frame) == cdm::kNeedMoreData && !frame.FrameBuffer());
  for (int i = 0; i < 50; ++i)
  {
    media::CdmVideoFrame good;
    CHECK(decode(400, good) == cdm::kSuccess);
    CHECK(good.Size().width == 16 && good.Size().height == 16 && good.Timestamp() == 777 &&
          good.Format() == cdm::kI420);
    CHECK(good.Stride(cdm::kYPlane) == 20 && good.PlaneOffset(cdm::kVPlane) == 400);
    CHECK(good.FrameBuffer()->Size() == 480 && good.FrameBuffer()->Data()[19] == 20 &&
          good.FrameBuffer()->Data()[479] == 0x80);
    delete static_cast<Buffer*>(good.FrameBuffer());
  }
  // one that says its planes are elsewhere is not for Kodi to read
  CHECK(decode(3, frame) == cdm::kDecodeError && !frame.FrameBuffer());
  CHECK(decode(0, frame) == cdm::kNeedMoreData);
  adapter->ResetDecoder(cdm::kStreamTypeVideo);
  adapter->DeinitializeDecoder(cdm::kStreamTypeVideo);
  Close(*adapter, client);
}

// the module stops, or never answers: errors from then on, soon, and no crash
void Stops(const char* how)
{
  vitacdm::SetHangTimeout(2000);
  Client client;
  auto adapter = Make(client);
  CHECK(adapter->valid());
  Open(*adapter, client);
  Licence(*adapter, client);
  Update(*adapter, client, how);
  const int64_t before = Now();
  CHECK(Decrypt(*adapter, 32) == cdm::kDecryptError);
  Close(*adapter, client);
  adapter->RemoveClient();
  adapter.reset();
  Client second;
  CHECK(!Make(second)->valid());
  CHECK(Now() - before < 1000);
  CHECK(Logged("Restart Kodi"));
}

void Refused(const char* expected)
{
  Client client;
  auto adapter = Make(client);
  CHECK(!adapter->valid());
  CHECK(Logged(expected));
  // calls on it do nothing, and hurt nothing
  Update(*adapter, client, "x");
  CHECK(Decrypt(*adapter, 32) == cdm::kDecryptError);
  // and the user may put the right file there and try again
  if (const char* good = getenv("GOOD"))
  {
    g_module = good;
    CHECK(Make(client)->valid());
  }
}

// Twice, as a second playback has to work too, and with no files of its own
// allowed, as InputStream Adaptive has it unless an add-on asks otherwise
void Real()
{
  vitacdm::SetHangTimeout(180000);
  uint8_t init[50] = {0, 0, 0, 50, 'p', 's', 's', 'h', 0, 0, 0, 0,
                      0xed, 0xef, 0x8b, 0xa9, 0x79, 0xd6, 0x4a, 0xce,
                      0xa3, 0xc8, 0x27, 0xdc, 0xd5, 0x1d, 0x21, 0xed,
                      0, 0, 0, 18, 0x12, 16};
  for (int round = 0; round < 2; ++round)
  {
    Client client;
    int64_t start = Now();
    auto adapter = std::make_shared<media::CdmAdapter>("com.widevine.alpha", g_module, g_storage,
                                                       media::CdmConfig(false, false), &client);
    CHECK(adapter->valid());
    printf("an instance in %d ms\n", static_cast<int>(Now() - start));
    start = Now();
    adapter->CreateSessionAndGenerateRequest(1, cdm::kTemporary, cdm::kCenc, init, sizeof(init));
    CHECK(client.messages == 1 && !client.challenge.empty() && !client.session.empty());
    printf("a licence request of %d bytes in %d ms\n", static_cast<int>(client.challenge.size()),
           static_cast<int>(Now() - start));
    CHECK(Decrypt(*adapter, 32) == cdm::kNoKey);
    Update(*adapter, client, "not a licence");
    CHECK(client.keys == 0);
    Close(*adapter, client);
    adapter->RemoveClient();
    start = Now();
    adapter.reset();
    printf("the instance gone in %d ms\n", static_cast<int>(Now() - start));
  }
}

// The real module's decoder on H.264 in the clear (an Annex B file), which
// needs no licence. The pictures go to a file, as raw video to look at
void RealDecoder(const char* path)
{
  vitacdm::SetHangTimeout(180000);
  Client client;
  auto adapter = std::make_shared<media::CdmAdapter>("com.widevine.alpha", g_module, g_storage,
                                                     media::CdmConfig(false, false), &client);
  CHECK(adapter->valid() && path);
  std::vector<uint8_t> data;
  FILE* file = fopen(path, "rb");
  CHECK(file);
  for (int c; (c = fgetc(file)) != EOF;)
    data.push_back(static_cast<uint8_t>(c));
  fclose(file);
  // access units: each begins at an access unit delimiter
  std::vector<size_t> starts;
  for (size_t i = 0; i + 4 < data.size(); ++i)
    if (!data[i] && !data[i + 1] && !data[i + 2] && data[i + 3] == 1 && (data[i + 4] & 31) == 9)
      starts.push_back(i);
  starts.push_back(data.size());
  cdm::VideoDecoderConfig_3 config{};
  config.codec = cdm::kCodecH264;
  config.profile = cdm::kH264ProfileMain;
  config.format = cdm::kYv12;
  config.coded_size = {atoi(getenv("WIDTH")), atoi(getenv("HEIGHT"))};
  CHECK(adapter->InitializeVideoDecoder(config) == cdm::kSuccess);
  FILE* out = fopen(getenv("OUT"), "wb");
  CHECK(out);
  int pictures = 0;
  const int64_t begin = Now();
  const auto decode = [&](const uint8_t* bytes, size_t size, int64_t time)
  {
    cdm::InputBuffer_2 in{};
    in.data = bytes;
    in.data_size = static_cast<uint32_t>(size);
    in.timestamp = time;
    media::CdmVideoFrame frame;
    const cdm::Status status = adapter->DecryptAndDecodeFrame(in, &frame);
    if (status != cdm::kSuccess)
    {
      CHECK(status == cdm::kNeedMoreData);
      return false;
    }
    for (int plane = 0; plane < 3; ++plane)
    {
      const cdm::VideoPlane p = static_cast<cdm::VideoPlane>(plane);
      const int shift = plane ? 1 : 0;
      for (int y = 0; y < frame.Size().height >> shift; ++y)
        fwrite(frame.FrameBuffer()->Data() + frame.PlaneOffset(p) + y * frame.Stride(p), 1,
               frame.Size().width >> shift, out);
    }
    if (pictures++ == 0)
      printf("%dx%d, format %u, strides %u %u %u\n", frame.Size().width, frame.Size().height,
             frame.Format(), frame.Stride(cdm::kYPlane), frame.Stride(cdm::kUPlane),
             frame.Stride(cdm::kVPlane));
    delete static_cast<Buffer*>(frame.FrameBuffer());
    return true;
  };
  for (size_t i = 0; i + 1 < starts.size(); ++i)
    decode(&data[starts[i]], starts[i + 1] - starts[i], static_cast<int64_t>(i) * 40000);
  while (decode(nullptr, 0, 0))
    ;
  fclose(out);
  printf("%d samples, %d pictures, %d ms\n", static_cast<int>(starts.size()) - 1, pictures,
         static_cast<int>(Now() - begin));
}

} // unnamed namespace

int main(int argc, char** argv)
{
  CHECK(argc == 4);
  setvbuf(stdout, nullptr, _IOLBF, 0);
  CDM_DBG::SetDBGMsgCallback(Log);
  const std::string name = argv[1];
  g_module = argv[2];
  g_storage = argv[3];
  if (name == "playback")
    Playback();
  else if (name == "bad-samples")
    BadSamples();
  else if (name == "licences")
    Licences();
  else if (name == "threads")
    Threads();
  else if (name == "abort" || name == "tabort" || name == "hang")
    Stops(name.c_str());
  else if (name == "decoder")
    Decoder();
  else if (name == "real-decoder")
    RealDecoder(getenv("H264"));
  else if (name == "real")
    Real();
  else if (name == "no-file")
    Refused("is not there");
  else if (name == "not-elf")
    Refused("damaged");
  else if (name == "wrong-arch")
    Refused("not for 32-bit ARM");
  else if (name == "not-loaded")
    Refused("could not be loaded");
  else
    CHECK(!"a case");
  printf("PASS: %s\n", name.c_str());
  fflush(stdout);
  _exit(0); // the module's threads, where it hung, are still there
}
