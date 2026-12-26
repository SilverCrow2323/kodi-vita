/*
 *  Copyright (C) 2026 SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Connecting a UDP socket sends nothing: programs do it to port 0 to learn which of our addresses would
// be used. The Vita refuses port 0, and YouTube then gave Kodi the wrong address for its own server.
// Any other port gives the answer: 9 is the one that discards what it gets.

#include <errno.h>
#include <netinet/in.h>
#include <sys/socket.h>

int __real_connect(int s, const struct sockaddr* address, socklen_t length);

int __wrap_connect(int s, const struct sockaddr* address, socklen_t length)
{
  int type = 0;
  socklen_t size = sizeof(type);
  if (address && length >= sizeof(struct sockaddr_in) && address->sa_family == AF_INET &&
      ((const struct sockaddr_in*)address)->sin_port == 0 &&
      getsockopt(s, SOL_SOCKET, SO_TYPE, &type, &size) == 0 && type == SOCK_DGRAM)
  {
    struct sockaddr_in other = *(const struct sockaddr_in*)address;
    other.sin_port = htons(9);
    return __real_connect(s, (const struct sockaddr*)&other, sizeof(other));
  }
  return __real_connect(s, address, length);
}
