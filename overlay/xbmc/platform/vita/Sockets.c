/*
 *  Copyright (C) 2026 SPDW Factory Lab
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Connecting a UDP socket sends nothing: programs do it to port 0 to learn which of our addresses would
// be used. The Vita refuses port 0, and YouTube then gave Kodi the wrong address for its own server.
// Any other port gives the answer: 9 is the one that discards what it gets.

// Contributed by Breezyslasher (pull request 1).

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

// The error of a connection that is made in the background is read with SO_ERROR, and comes as the
// Vita's own number: a refused connection was "No data" to Python, and no ConnectionRefusedError.

int __real_getsockopt(int s, int level, int name, void* value, socklen_t* length);
int __vita_scenet_errno_to_errno(int code);

int __wrap_getsockopt(int s, int level, int name, void* value, socklen_t* length)
{
  const int result = __real_getsockopt(s, level, name, value, length);
  if (result == 0 && level == SOL_SOCKET && name == SO_ERROR && value && *(int*)value > 0)
    *(int*)value = __vita_scenet_errno_to_errno((int)(0x80410100u | (*(int*)value & 0xff)));
  return result;
}
