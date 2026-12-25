/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

// Wire format shared by the tiny SendTo runner and the core broker. Deliberately free
// of Qt so the runner can stay a small Win32 executable.
//
// Request: "DFS1" (4 bytes), payload byte count (uint32 little endian),
// payload = UTF-16LE absolute paths, each followed by NUL, the list ending in one more NUL.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <sddl.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace deskflow::filedrag::sendtopipe {

constexpr size_t kMaxRequestBytes = 2u * 1024u * 1024u;
constexpr size_t kMaxPaths = 1000;
constexpr wchar_t kPipePrefix[] = L"Deskflow.FileDrag.SendTo.v1.";

inline std::wstring currentUserSid()
{
  HANDLE token = nullptr;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
    return {};
  }
  DWORD needed = 0;
  GetTokenInformation(token, TokenUser, nullptr, 0, &needed);
  if (needed == 0) {
    CloseHandle(token);
    return {};
  }
  std::vector<BYTE> storage(needed);
  if (!GetTokenInformation(token, TokenUser, storage.data(), needed, &needed)) {
    CloseHandle(token);
    return {};
  }
  const auto *user = reinterpret_cast<const TOKEN_USER *>(storage.data());
  LPWSTR text = nullptr;
  std::wstring result;
  if (ConvertSidToStringSidW(user->User.Sid, &text)) {
    result = text;
    LocalFree(text);
  }
  CloseHandle(token);
  return result;
}

inline std::wstring pipeNameForUser()
{
  DWORD session = 0;
  ProcessIdToSessionId(GetCurrentProcessId(), &session);
  return std::wstring(L"\\\\.\\pipe\\") + kPipePrefix + currentUserSid() + L".s" + std::to_wstring(session);
}

inline std::vector<char> encodeRequest(const std::vector<std::wstring> &paths)
{
  if (paths.empty() || paths.size() > kMaxPaths) {
    return {};
  }
  std::wstring list;
  for (const auto &path : paths) {
    if (path.empty() || path.size() >= 32767) {
      return {};
    }
    list += path;
    list.push_back(L'\0');
  }
  list.push_back(L'\0');
  const uint64_t bytes = 8u + static_cast<uint64_t>(list.size()) * sizeof(wchar_t);
  if (bytes > kMaxRequestBytes) {
    return {};
  }
  std::vector<char> request(static_cast<size_t>(bytes));
  memcpy(request.data(), "DFS1", 4);
  const auto payload = static_cast<uint32_t>(list.size() * sizeof(wchar_t));
  memcpy(request.data() + 4, &payload, sizeof(payload));
  memcpy(request.data() + 8, list.data(), payload);
  return request;
}

inline bool decodeRequest(const char *data, size_t size, std::vector<std::wstring> &paths)
{
  paths.clear();
  if (data == nullptr || size < 10 || size > kMaxRequestBytes || memcmp(data, "DFS1", 4) != 0) {
    return false;
  }
  uint32_t payload = 0;
  memcpy(&payload, data + 4, sizeof(payload));
  if (payload == 0 || payload % sizeof(wchar_t) != 0 || 8u + payload != size) {
    return false;
  }
  const auto *list = reinterpret_cast<const wchar_t *>(data + 8);
  const size_t count = payload / sizeof(wchar_t);
  if (list[count - 1] != L'\0') {
    return false;
  }
  size_t position = 0;
  while (position < count && list[position] != L'\0') {
    const size_t start = position;
    while (position < count && list[position] != L'\0') {
      ++position;
    }
    if (position >= count) {
      paths.clear();
      return false;
    }
    if (position == start || position >= 32767) {
      paths.clear();
      return false;
    }
    paths.emplace_back(list + start, position - start);
    if (paths.size() > kMaxPaths) {
      paths.clear();
      return false;
    }
    ++position; // skip the NUL
  }
  return !paths.empty() && position + 1 == count && list[position] == L'\0';
}

} // namespace deskflow::filedrag::sendtopipe
