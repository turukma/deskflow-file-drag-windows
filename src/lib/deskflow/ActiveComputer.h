/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Devs
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "base/Event.h"

#include <string>
#include <utility>

namespace deskflow {

//! Platform name of this build, as sent in kMsgDPlatform and kMsgDActiveComputer.
inline std::string localPlatformName()
{
#if defined(_WIN32)
  return "windows";
#elif defined(__APPLE__)
  return "mac";
#else
  return "linux";
#endif
}

//! Event data for EventTypes::AppSwitchToComputerRequest.
class SwitchRequestInfo : public EventData
{
public:
  explicit SwitchRequestInfo(std::string computer) : m_computer(std::move(computer))
  {
    // do nothing
  }
  ~SwitchRequestInfo() override = default;

  std::string m_computer;
};

//! Event data for EventTypes::AppCursorMacroRequest.
class CursorMacroRequestInfo : public EventData
{
public:
  explicit CursorMacroRequestInfo(std::string payload) : m_payload(std::move(payload))
  {
    // do nothing
  }
  ~CursorMacroRequestInfo() override = default;

  std::string m_payload;
};

} // namespace deskflow
