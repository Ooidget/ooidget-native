// (ooidget-ui off Windows: stands in for the Windows SDK header of this name - Winsock on BSD sockets)
#pragma once
#include "win32ui.h"
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#include <cerrno>
#include <csignal>

typedef int SOCKET;
typedef unsigned short u_short;
typedef unsigned long u_long;
#define INVALID_SOCKET (-1)
#define SOCKET_ERROR (-1)
enum { SD_RECEIVE = SHUT_RD, SD_SEND = SHUT_WR, SD_BOTH = SHUT_RDWR };
struct WSADATA { WORD wVersion = 0, wHighVersion = 0; };
#ifndef MAKEWORD
#define MAKEWORD(lo, hi) ((WORD)(((BYTE)(lo)) | ((WORD)((BYTE)(hi))) << 8))
#endif
// (a write to a closed peer: an error returned, as Winsock's, not SIGPIPE ending the program)
inline int WSAStartup(WORD, WSADATA* d)
{
    std::signal(SIGPIPE, SIG_IGN);
    if (d) d->wVersion = d->wHighVersion = 0x0202;
    return 0;
}
inline int WSACleanup() { return 0; }
inline int WSAGetLastError() { return errno; }
// (shut first: a thread blocked in accept() or recv() on it wakes, as closesocket() wakes it on Windows)
inline int closesocket(SOCKET s)
{
    ::shutdown(s, SHUT_RDWR);
    return ::close(s);
}
inline int ioctlsocket(SOCKET s, long cmd, u_long* arg)
{
    int v = (int)*arg;
    return ::ioctl(s, (unsigned long)cmd, &v);
}
