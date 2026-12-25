/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "ScrollLockBubble.h"

#include <QCursor>
#include <QGuiApplication>
#include <QLabel>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>

namespace {

constexpr int kBubbleWidth = 470;
constexpr int kBubbleHeight = 122;
constexpr int kTailHorizontal = 12;
constexpr int kTailHeight = 14;

} // namespace

ScrollLockBubble::ScrollLockBubble()
    : QWidget(nullptr, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowTransparentForInput)
{
  setAttribute(Qt::WA_TranslucentBackground);
  setAttribute(Qt::WA_ShowWithoutActivating);
  setAttribute(Qt::WA_TransparentForMouseEvents);
  setFocusPolicy(Qt::NoFocus);
  setFixedSize(kBubbleWidth, kBubbleHeight);

  m_layout = new QVBoxLayout(this);
  m_layout->setSpacing(2);
  m_title = new QLabel(QStringLiteral("Поймал! 🔒 Scroll Lock не пускает дальше"), this);
  m_title->setObjectName(QStringLiteral("scrollLockBubbleTitle"));
  m_title->setStyleSheet(QStringLiteral("color: #3b2300; font-size: 15px; font-weight: 700;"));
  m_hint = new QLabel(QStringLiteral("Нажми Scroll Lock ещё раз — и я отпущу курсор гулять по экранам 😄"), this);
  m_hint->setObjectName(QStringLiteral("scrollLockBubbleHint"));
  m_hint->setStyleSheet(QStringLiteral("color: #4a2a00; font-size: 12px;"));
  m_hint->setWordWrap(true);
  m_layout->addStretch();
  m_layout->addWidget(m_title);
  m_layout->addWidget(m_hint);
  m_layout->addStretch();

  m_hideTimer = new QTimer(this);
  m_hideTimer->setSingleShot(true);
  connect(m_hideTimer, &QTimer::timeout, this, &QWidget::hide);
}

void ScrollLockBubble::popNearCursor()
{
  QScreen *screen = QGuiApplication::screenAt(QCursor::pos());
  if (screen == nullptr) {
    screen = QGuiApplication::primaryScreen();
  }
  if (screen == nullptr) {
    return;
  }

  const QRect available = screen->availableGeometry();
  const QPoint cursor = QCursor::pos();
  const int margin = 8;
  int x = cursor.x() - kBubbleWidth / 2;
  x = qBound(available.left() + margin, x, available.right() - kBubbleWidth - margin);

  int y = cursor.y() - kBubbleHeight - 10;
  m_tailOnTop = y < available.top() + margin;
  if (m_tailOnTop) {
    y = cursor.y() + 30;
  }
  y = qBound(available.top() + margin, y, available.bottom() - kBubbleHeight - margin);
  m_tailX = qBound(28, cursor.x() - x, kBubbleWidth - 28);
  m_layout->setContentsMargins(20, m_tailOnTop ? 28 : 14, 20, m_tailOnTop ? 14 : 28);

  move(x, y);
  show();
  raise();
  m_hideTimer->start(3600);
}

void ScrollLockBubble::paintEvent(QPaintEvent *event)
{
  Q_UNUSED(event)
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing);

  const qreal top = m_tailOnTop ? kTailHeight : 1.0;
  const qreal bottom = m_tailOnTop ? height() - 1.0 : height() - kTailHeight;
  const QRectF body(1.0, top, width() - 2.0, bottom - top);

  QPainterPath shape;
  shape.addRoundedRect(body, 16.0, 16.0);
  QPainterPath tail;
  if (m_tailOnTop) {
    tail.moveTo(m_tailX - kTailHorizontal, body.top() + 1.0);
    tail.lineTo(m_tailX + kTailHorizontal, body.top() + 1.0);
    tail.lineTo(m_tailX, body.top() - kTailHeight + 1.0);
  } else {
    tail.moveTo(m_tailX - kTailHorizontal, body.bottom() - 1.0);
    tail.lineTo(m_tailX + kTailHorizontal, body.bottom() - 1.0);
    tail.lineTo(m_tailX, body.bottom() + kTailHeight - 1.0);
  }
  tail.closeSubpath();
  shape = shape.united(tail);

  QLinearGradient gradient(body.topLeft(), body.bottomRight());
  gradient.setColorAt(0.0, QColor(QStringLiteral("#FFE082")));
  gradient.setColorAt(0.55, QColor(QStringLiteral("#FFCC66")));
  gradient.setColorAt(1.0, QColor(QStringLiteral("#FFB74D")));
  painter.setPen(QPen(QColor(QStringLiteral("#D97706")), 2.4));
  painter.setBrush(gradient);
  painter.drawPath(shape);
}
