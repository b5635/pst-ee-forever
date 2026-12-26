// SPDX-License-Identifier: GPL-2.0-or-later
// Calling convention words. The engine's functions use the platform's own x64 convention on both systems (Microsoft's
// on Windows, System V on Linux), so these say nothing the compiler does not do anyway: MSVC knows them, g++ does not.
#pragma once
#ifdef _WIN32
#include <intrin.h>
#define PSTF_RETURN_ADDRESS() _ReturnAddress()
#else
#define PSTF_RETURN_ADDRESS() __builtin_return_address(0)
#endif
#ifndef _WIN32
#define __fastcall
#define __cdecl
#define __stdcall
#endif
