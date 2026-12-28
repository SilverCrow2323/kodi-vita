// g++ -std=c++17 -I overlay/xbmc/platform/vita tests/report_test.cpp overlay/xbmc/platform/vita/ReportClean.cpp && ./a.out
#include "Report.h"
#include <cstdio>
int main()
{
  const char* t[][2] = {
      {"open https://me:pw@tv.example.org:8080/get.php?u=1&p=2 ok", "open https://[address removed] ok"},
      {"GET <http://list.example.com/tv.m3u> failed", "GET <http://[address removed]> failed"},
      {"https://mirrors.kodi.tv/addons/x.zip", "https://mirrors.kodi.tv/..."},
      {"https://evilkodi.tv/a", "https://[address removed]"},
      {"smb://NAS/films/Private film.mkv", "smb://[address removed]"},
      {"plugin://plugin.video.youtube/play/?video_id=abc", "plugin://plugin.video.youtube/..."},
      {"special://skin/xml/Home.xml", "special://skin/xml/Home.xml"},
      {"OpenFile: ux0:video/My holiday.2024.mp4", "OpenFile: ux0:[file].mp4"},
      {"ux0:data/kodi-spdw/addons/a/b.py line 3", "ux0:data/kodi-spdw/addons/a/b.py line 3"},
      {"password=hunter2&x=1", "password=[removed]&x=1"},
      {"\"access_token\": \"ya29.abc\", \"n\": 1", "\"access_token=[removed]\", \"n\": 1"},
      {"Authorization: Bearer abc def", "Authorization=[removed]"},
      {"server 192.168.1.20 up, version 21.3.0", "server [ip] up, version 21.3.0"},
      {"Skipped token: none", "Skipped token=[removed]"},
      {"v21.3.4.5 and 127.0.0.1:8095", "v21.3.4.5 and 127.0.0.1:8095"},
      {"image://http%3a%2f%2fprivate.example%2fa.jpg/", "image://..."}};
  int bad = 0;
  for (auto& c : t)
    if (const std::string r = VITA::CleanLine(c[0]); r != c[1])
      printf("BAD  %s\n  -> %s\n  != %s\n", c[0], r.c_str(), c[1]), bad++;
  printf("%d wrong of %zu\n", bad, sizeof(t) / sizeof(t[0]));
  return bad != 0;
}
