/*
 *  Kodi per PS Vita - SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Takes private things out of a line of a log. No Kodi here: tests/report_test.cpp runs it on a PC.
 */
#include "Report.h"

#include <cctype>
#include <cstring>

namespace
{
bool Ends(char c)
{
  return c == 0 || isspace(static_cast<unsigned char>(c)) || strchr("\"'<>`", c);
}

std::string Lower(std::string s)
{
  for (char& c : s)
    c = tolower(static_cast<unsigned char>(c));
  return s;
}

/* Sites that say nothing about who uses them. Of any other address only the kind stays. */
bool Known(const std::string& host)
{
  for (const char* k : {"kodi.tv", "github.com", "githubusercontent.com", "slyguy.uk", "msftconnecttest.com", "w3.org",
                        "youtube.com", "googleapis.com", "googlevideo.com", "pluto.tv", "rai.it", "raiplay.it", "arte.tv"})
  {
    const size_t n = strlen(k);
    if (host.size() >= n && host.compare(host.size() - n, n, k) == 0 && (host.size() == n || host[host.size() - n - 1] == '.'))
      return true;
  }
  return false;
}

size_t Address(const std::string& s, size_t i, std::string& out) // after "://"
{
  size_t end = i;
  while (end < s.size() && !Ends(s[end]))
    end++;
  size_t host = i, stop = i;
  while (stop < end && !strchr("/?#|&,)", s[stop]))
    stop++;
  for (size_t k = i; k < stop; k++) // name:password@
    if (s[k] == '@')
      host = k + 1;
  std::string name = Lower(s.substr(host, stop - host));
  if (const size_t port = name.find(':'); port != std::string::npos)
    name.resize(port);
  out += Known(name) ? name + "/..." : "[address removed]";
  return end;
}
} // namespace

std::string VITA::CleanLine(const std::string& s)
{
  std::string out;
  const std::string low = Lower(s);
  size_t i = 0;
  while (i < s.size())
  {
    if (s.compare(i, 3, "://") == 0)
    {
      size_t from = out.size();
      while (from > 0 && isalnum(static_cast<unsigned char>(out[from - 1])))
        from--;
      const std::string kind = Lower(out.substr(from));
      out += "://";
      i += 3;
      bool keep = false; // Kodi's own addresses name windows and add-ons
      for (const char* k : {"special", "addons", "library", "videodb", "musicdb", "sources", "favourites", "image", "resource"})
        keep = keep || kind == k;
      if (kind == "image" || kind == "zip")
      {
        while (i < s.size() && !Ends(s[i]))
          i++;
        out += "...";
      }
      else if (kind == "plugin") // which add-on, not what was opened
      {
        while (i < s.size() && !Ends(s[i]) && !strchr("/?", s[i]))
          out += s[i++];
        while (i < s.size() && !Ends(s[i]))
          i++;
        out += "/...";
      }
      else if (kind == "smb" || kind == "nfs" || kind == "ftp" || kind == "ftps" || kind == "sftp" || kind == "dav" ||
               kind == "davs" || kind == "upnp" || kind == "file")
      {
        while (i < s.size() && !strchr("\"'<>", s[i])) // names with spaces, too
          i++;
        out += "[address removed]";
      }
      else if (!keep)
        i = Address(s, i, out);
      continue;
    }
    bool secret = false;
    if (i == 0 || !isalnum(static_cast<unsigned char>(s[i - 1])))
      for (const char* k : {"password", "passwd", "token", "access_token", "refresh_token", "api_key", "apikey", "client_secret",
                            "secret", "username", "authorization", "cookie", "set-cookie", "email", "jwt", "bearer"})
      {
        const size_t n = strlen(k);
        if (low.compare(i, n, k) != 0)
          continue;
        size_t v = i + n;
        while (v < s.size() && strchr("\"' ", s[v]))
          v++;
        const bool bearer = strcmp(k, "bearer") == 0;
        if (!bearer && (v >= s.size() || !strchr("=:", s[v])))
          continue;
        out += s.substr(i, n) + (bearer ? " " : "=") + "[removed]";
        const bool header = strstr(k, "cookie") || strcmp(k, "authorization") == 0;
        v += bearer ? 0 : 1;
        while (v < s.size() && strchr("\"' ", s[v]))
          v++;
        while (v < s.size() && (header || (!Ends(s[v]) && !strchr("&,;}", s[v]))))
          v++;
        i = v;
        secret = true;
        break;
      }
    if (secret)
      continue;
    // files of the user: only what kind they are
    bool file = false;
    if (i == 0 || !isalnum(static_cast<unsigned char>(s[i - 1])))
      for (const char* d : {"ux0:", "uma0:", "imc0:", "xmc0:", "grw0:"})
        if (low.compare(i, strlen(d), d) == 0 && low.compare(i, 18, "ux0:data/kodi-spdw") != 0 &&
            low.compare(i, 19, "ux0:/data/kodi-spdw") != 0)
        {
          size_t end = i, dot = 0;
          while (end < s.size() && s[end] != '\n' && !strchr("\"'<>", s[end]))
            end++;
          for (size_t k = i; k < end; k++)
            if (s[k] == '.' && k + 2 < s.size() && isalnum(static_cast<unsigned char>(s[k + 1])))
              dot = k;
          size_t stop = end;
          if (dot)
            for (stop = dot + 1; stop < end && isalnum(static_cast<unsigned char>(s[stop]));)
              stop++;
          out += std::string(d) + "[file]" + (dot ? s.substr(dot, stop - dot) : "");
          i = stop;
          file = true;
          break;
        }
    if (file)
      continue;
    // addresses of the home network and others: 1.2.3.4
    if (isdigit(static_cast<unsigned char>(s[i])) && (i == 0 || (!isalnum(static_cast<unsigned char>(s[i - 1])) && s[i - 1] != '.' && s[i - 1] != 'v')))
    {
      size_t k = i;
      int parts = 0;
      while (parts < 4)
      {
        const size_t a = k;
        while (k < s.size() && isdigit(static_cast<unsigned char>(s[k])) && k - a < 3)
          k++;
        if (k == a)
          break;
        parts++;
        if (parts < 4)
        {
          if (k >= s.size() || s[k] != '.')
            break;
          k++;
        }
      }
      if (parts == 4 && (k >= s.size() || (!isalnum(static_cast<unsigned char>(s[k])) && s[k] != '.')) &&
          s.compare(i, 4, "127.") != 0)
      {
        out += "[ip]";
        i = k;
        continue;
      }
    }
    out += s[i++];
  }
  return out;
}
