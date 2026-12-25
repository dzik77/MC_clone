#pragma once
// Windows' own headers, for the few files that talk to the system. They define short words such as "near" and "far" as macros,
// which would break ordinary names in the game. CMakeLists.txt includes this file first everywhere on Windows, because ENet
// brings those headers along.
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#define SIZE WINDOWS_SIZE // a type there, a constant in the terrain generator
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#undef SIZE
#undef near
#undef far
#undef ERROR
#undef DELETE
#undef IN
#undef OUT
#undef OPAQUE
#undef TRANSPARENT
#undef ABSOLUTE
#undef RELATIVE
#endif
