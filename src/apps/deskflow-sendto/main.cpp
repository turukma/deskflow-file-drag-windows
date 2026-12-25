/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

// Tiny Explorer "Send To" runner. It only hands the selected paths to the already
// running Deskflow core through its per-user named pipe; it never starts a second helper.

#include "deskflow/FileTransferPipe.h"

#include <Windows.h>
#include <shellapi.h>

#include <string>
#include <vector>

namespace {

void showError(const wchar_t *text)
{
  if (GetEnvironmentVariableW(L"DESKFLOW_SENDTO_QUIET", nullptr, 0) != 0) {
    return;
  }
  MessageBoxW(nullptr, text, L"Deskflow — быстрая отправка", MB_OK | MB_ICONINFORMATION);
}

} // namespace

int run(int argc, wchar_t **argv)
{
  if (argc < 2) {
    showError(L"Не выбраны файлы для отправки.");
    return 2;
  }
  std::vector<std::wstring> paths;
  paths.reserve(static_cast<size_t>(argc - 1));
  for (int i = 1; i < argc; ++i) {
    paths.emplace_back(argv[i]);
  }
  const auto request = deskflow::filedrag::sendtopipe::encodeRequest(paths);
  if (request.empty()) {
    showError(L"Список файлов пуст или слишком велик для быстрой отправки (не более 1000 путей и 2 МиБ).");
    return 3;
  }

  const std::wstring name = deskflow::filedrag::sendtopipe::pipeNameForUser();
  if (name.empty()) {
    showError(L"Не удалось определить пользователя Windows для быстрой отправки.");
    return 4;
  }

  HANDLE pipe = INVALID_HANDLE_VALUE;
  for (int attempt = 0; attempt < 25; ++attempt) {
    pipe = CreateFileW(name.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (pipe != INVALID_HANDLE_VALUE) {
      break;
    }
    if (GetLastError() == ERROR_PIPE_BUSY) {
      WaitNamedPipeW(name.c_str(), 400);
    } else {
      Sleep(80);
    }
  }
  if (pipe == INVALID_HANDLE_VALUE) {
    showError(L"Deskflow не запущен или ещё не готов. Запустите его и повторите отправку.");
    return 5;
  }

  size_t sent = 0;
  bool ok = true;
  while (sent < request.size()) {
    DWORD written = 0;
    const DWORD chunk = static_cast<DWORD>(request.size() - sent);
    if (!WriteFile(pipe, request.data() + sent, chunk, &written, nullptr) || written == 0) {
      ok = false;
      break;
    }
    sent += written;
  }
  CloseHandle(pipe);
  if (!ok) {
    showError(L"Не удалось передать список файлов в Deskflow. Повторите попытку.");
    return 6;
  }
  return 0;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
  int argc = 0;
  LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (argv == nullptr) {
    return 1;
  }
  const int result = run(argc, argv);
  LocalFree(argv);
  return result;
}
