/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include "cores/VideoPlayer/DVDCodecs/Video/DVDVideoCodec.h"
#include "cores/VideoPlayer/DVDStreamInfo.h"

#include <deque>
#include <memory>
#include <set>
#include <vector>

#include <psp2/videodec.h>

class CBitstreamConverter;

/* H.264 on the video chip of the console. Whatever the chip does not take, or fails on, goes on with FFmpeg inside
 * this same object: the player never notices. */
class CVideoCodecVita : public CDVDVideoCodec
{
public:
  explicit CVideoCodecVita(CProcessInfo& processInfo);
  ~CVideoCodecVita() override;

  static std::unique_ptr<CDVDVideoCodec> Create(CProcessInfo& processInfo);
  static void Register();

  bool Open(CDVDStreamInfo& hints, CDVDCodecOptions& options) override;
  bool AddData(const DemuxPacket& packet) override;
  void Reset() override;
  VCReturn GetPicture(VideoPicture* picture) override;
  void SetSpeed(int speed) override;
  const char* GetName() override;
  bool GetCodecStats(double& pts, int& dropped, int& skipped) override;
  void SetCodecControl(int flags) override;

  /* What the stream says of itself. */
  struct Sps
  {
    int profile = 0, level = 0, refs = 0;
    int width = 0, height = 0; // whole macroblocks
    int left = 0, right = 0, top = 0, bottom = 0;
    bool plain = false; // 8 bit, 4:2:0, whole frames
  };
  static bool ParseSps(const uint8_t* data, size_t size, Sps& sps);

private:
  struct Packet
  {
    std::vector<uint8_t> data; // as it came, for FFmpeg
    double pts, dts, duration;
    bool key;
  };

  bool FindSps(const uint8_t* data, size_t size, bool lengths);
  const char* Unsupported() const;
  bool Start();
  void Stop();
  VCReturn Software(const char* why); // from here on FFmpeg
  VCReturn Decode(bool stop, VideoPicture* picture);
  bool Fill(VideoPicture* picture, const SceAvcdecPicture& out);
  void Good();

  CDVDStreamInfo m_hints;
  std::unique_ptr<CDVDVideoCodec> m_software;
  std::unique_ptr<CBitstreamConverter> m_converter;
  Sps m_sps;
  std::vector<uint8_t> m_spsBytes;

  bool m_owner = false, m_library = false, m_created = false;
  SceAvcdecCtrl m_decoder{};
  SceAvcdecQueryDecoderInfo m_query{};
  int m_block = -1, m_frameBlock = -1;
  uint8_t* m_frame = nullptr;
  int m_pitch = 0, m_frameSize = 0;

  std::vector<uint8_t> m_unit; // the frame to give to the chip, with room at the end
  size_t m_unitSize = 0;
  uint64_t m_unitPts = 0;
  bool m_pending = false;
  std::multiset<double> m_times; // of the frames inside the chip: they come out in this order

  std::deque<Packet> m_history; // until the first picture, in case FFmpeg has to start over
  bool m_proven = false, m_waitKey = true, m_eof = false, m_marker = false;
  int m_errors = 0, m_silent = 0, m_pictures = 0;
  int m_flags = 0;
  uint64_t m_time = 0, m_copyTime = 0;
};
