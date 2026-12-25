/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QWidget>

class QLabel;
class QTimer;
class QVBoxLayout;

//! A small playful bubble shown next to the pointer when Scroll Lock blocks an edge crossing.
class ScrollLockBubble : public QWidget
{
public:
  explicit ScrollLockBubble();

  void popNearCursor();

protected:
  void paintEvent(QPaintEvent *event) override;

private:
  QTimer *m_hideTimer = nullptr;
  QLabel *m_title = nullptr;
  QLabel *m_hint = nullptr;
  QVBoxLayout *m_layout = nullptr;
  int m_tailX = 0;
  bool m_tailOnTop = false;
};
