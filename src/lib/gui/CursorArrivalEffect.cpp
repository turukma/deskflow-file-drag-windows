/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "CursorArrivalEffect.h"

#include <QCursor>
#include <QGuiApplication>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QRandomGenerator>
#include <QScreen>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <cmath>

namespace {

constexpr int kEffectSize = 470;
constexpr qint64 kDurationMs = 3000;
constexpr qint64 kSparkleDurationMs = 2400;
constexpr qint64 kTrailTailMs = 900;
constexpr qreal kPi = 3.14159265358979323846;
constexpr qreal kGoldenAngle = 137.50776405003785;

quint64 nextArrivalSerial()
{
  static std::atomic<quint64> serial{QRandomGenerator::global()->generate64()};
  return serial.fetch_add(1, std::memory_order_relaxed) + 1;
}

qreal clampUnit(qreal value)
{
  return qBound<qreal>(0.0, value, 1.0);
}

qreal smooth(qreal value)
{
  value = clampUnit(value);
  return value * value * (3.0 - 2.0 * value);
}

qreal easeOutCubic(qreal value)
{
  value = clampUnit(value);
  const qreal inv = 1.0 - value;
  return 1.0 - inv * inv * inv;
}

QColor hsl(qreal hue, qreal saturation, qreal lightness, qreal alpha = 1.0)
{
  hue = std::fmod(hue, 360.0);
  if (hue < 0.0) {
    hue += 360.0;
  }
  return QColor::fromHslF(hue / 360.0, clampUnit(saturation), clampUnit(lightness), clampUnit(alpha));
}

QPointF polar(qreal radius, qreal angle)
{
  return QPointF(std::cos(angle) * radius, std::sin(angle) * radius);
}

QPainterPath starPath(qreal outer, qreal inner, int points)
{
  QPainterPath path;
  for (int i = 0; i < points * 2; ++i) {
    const qreal radius = (i % 2 == 0) ? outer : inner;
    const qreal angle = i * kPi / points;
    const QPointF point = polar(radius, angle);
    if (i == 0) {
      path.moveTo(point);
    } else {
      path.lineTo(point);
    }
  }
  path.closeSubpath();
  return path;
}

QPainterPath diamondPath(qreal outer)
{
  QPainterPath path;
  path.moveTo(0.0, -outer);
  path.lineTo(outer * 0.62, 0.0);
  path.lineTo(0.0, outer);
  path.lineTo(-outer * 0.62, 0.0);
  path.closeSubpath();
  return path;
}

} // namespace

CursorArrivalEffect::CursorArrivalEffect()
    : QWidget(
          nullptr, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowTransparentForInput |
                       Qt::WindowDoesNotAcceptFocus
      )
{
  setObjectName(QStringLiteral("cursorArrivalEffect"));
  setAttribute(Qt::WA_TranslucentBackground);
  setAttribute(Qt::WA_ShowWithoutActivating);
  setAttribute(Qt::WA_TransparentForMouseEvents);
  setFocusPolicy(Qt::NoFocus);

  m_timer = new QTimer(this);
  m_timer->setTimerType(Qt::PreciseTimer);
  m_timer->setInterval(16);
  connect(m_timer, &QTimer::timeout, this, [this] {
    const qint64 now = m_clock.elapsed();
    if (now >= kDurationMs) {
      m_timer->stop();
      hide();
      m_trail.clear();
      m_lastPaintBounds = QRectF();
      return;
    }
    updatePointerTrail(now);
    const QRectF bounds = currentPaintBounds(now);
    const QRectF dirty = bounds.united(m_lastPaintBounds).adjusted(-4.0, -4.0, 4.0, 4.0).intersected(QRectF(rect()));
    m_lastPaintBounds = bounds;
    if (!dirty.isEmpty()) {
      update(dirty.toAlignedRect());
    }
  });
}

quint64 CursorArrivalEffect::random64()
{
  // SplitMix64: consecutive serials expand into well separated visual parameters.
  quint64 value = (m_rngState += 0x9e3779b97f4a7c15ULL);
  value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
  value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
  return value ^ (value >> 31);
}

qreal CursorArrivalEffect::randomUnit()
{
  return static_cast<qreal>(random64() >> 11) / 9007199254740992.0;
}

void CursorArrivalEffect::prepareGeneration()
{
  m_seed = nextArrivalSerial();
  m_rngState = m_seed;
  m_style = static_cast<int>(m_seed % 4);
  m_rays = 8 + static_cast<int>(random64() % 10);
  m_petals = 5 + static_cast<int>(random64() % 5);
  m_arms = 2 + static_cast<int>(random64() % 3);
  m_hueA = std::fmod(static_cast<qreal>(m_seed % 1440) * kGoldenAngle + 17.0, 360.0);
  m_hueB = std::fmod(m_hueA + 55.0 + randomUnit() * 170.0, 360.0);
  m_hueC = std::fmod(m_hueA + 180.0 + randomUnit() * 100.0, 360.0);
  m_rotation = randomUnit() * 2.0 * kPi;
  m_swirl = ((m_seed & 1U) != 0 ? 1.0 : -1.0) * (1.2 + randomUnit() * 1.8);
  m_petalLength = 0.72 + randomUnit() * 0.28;
  m_petalWidth = 0.19 + randomUnit() * 0.13;

  m_sparks.clear();
  const int count = 26 + static_cast<int>(random64() % 18);
  m_sparks.reserve(count);
  for (int i = 0; i < count; ++i) {
    Spark spark;
    spark.angle = 2.0 * kPi * i / count + (randomUnit() - 0.5) * 0.45;
    spark.radius = 68.0 + randomUnit() * 112.0;
    spark.size = 3.0 + randomUnit() * 5.8;
    spark.delay = randomUnit() * 0.24;
    spark.hue = std::fmod(m_hueA + 20.0 + randomUnit() * 150.0, 360.0);
    spark.spin = (randomUnit() * 2.0 - 1.0) * 1.8;
    spark.shape = static_cast<int>(random64() % 3);
    m_sparks.append(spark);
  }
}

void CursorArrivalEffect::updatePointerTrail(qint64 now)
{
  m_cursor = QPointF(QCursor::pos()) - m_origin;
  while (!m_trail.isEmpty() && now - m_trail.first().timeMs > kTrailTailMs) {
    m_trail.removeFirst();
  }
  if (m_trail.isEmpty()) {
    m_trail.append(TrailPoint{m_cursor, now});
    return;
  }

  const QPointF delta = m_cursor - m_trail.last().position;
  if (delta.x() * delta.x() + delta.y() * delta.y() >= 0.25) {
    m_trail.append(TrailPoint{m_cursor, now});
    if (m_trail.size() > 512) {
      m_trail.remove(0, m_trail.size() - 512);
    }
  }
}

QRectF CursorArrivalEffect::currentPaintBounds(qint64 now) const
{
  QRectF bounds;
  if (now < kSparkleDurationMs) {
    const qreal half = kEffectSize / 2.0;
    bounds |= QRectF(m_center.x() - half, m_center.y() - half, kEffectSize, kEffectSize);
  }

  qreal left = m_cursor.x();
  qreal top = m_cursor.y();
  qreal right = left;
  qreal bottom = top;
  for (const auto &point : m_trail) {
    if (now - point.timeMs > kTrailTailMs) {
      continue;
    }
    left = std::min(left, point.position.x());
    top = std::min(top, point.position.y());
    right = std::max(right, point.position.x());
    bottom = std::max(bottom, point.position.y());
  }
  bounds |= QRectF(left - 48.0, top - 48.0, right - left + 96.0, bottom - top + 96.0);
  return bounds.intersected(QRectF(rect()));
}

void CursorArrivalEffect::paintTrail(QPainter &painter, qint64 now) const
{
  const qreal endFade = smooth(static_cast<qreal>(kDurationMs - now) / 480.0);
  if (endFade <= 0.0) {
    return;
  }

  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, true);
  const int count = m_trail.size();
  for (int i = 1; i < count; ++i) {
    const auto &older = m_trail.at(i - 1);
    const auto &newer = m_trail.at(i);
    const qreal age = clampUnit(static_cast<qreal>(now - newer.timeMs) / kTrailTailMs);
    if (age >= 1.0) {
      continue;
    }
    const qreal weight = std::pow(1.0 - age, 1.55) * endFade;
    const qreal along = static_cast<qreal>(i) / std::max(1, count - 1);
    const qreal hue = std::fmod(m_hueA + (m_hueB - m_hueA) * along + 12.0 * std::sin(now * 0.003 + i * 0.4), 360.0);

    // A soft dark contour keeps the bright ribbon readable on light wallpapers.
    painter.setPen(
        QPen(hsl(hue, 0.72, 0.17, 0.25 * weight), 2.0 + 30.0 * weight, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)
    );
    painter.drawLine(older.position, newer.position);
    painter.setPen(
        QPen(hsl(hue, 0.92, 0.62, 0.15 * weight), 2.0 + 27.0 * weight, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)
    );
    painter.drawLine(older.position, newer.position);
    painter.setPen(
        QPen(hsl(hue + 16.0, 0.92, 0.72, 0.74 * weight), 1.0 + 6.0 * weight, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)
    );
    painter.drawLine(older.position, newer.position);
    painter.setPen(
        QPen(hsl(hue + 35.0, 0.72, 0.92, 0.94 * weight), 0.8 + 1.6 * weight, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)
    );
    painter.drawLine(older.position, newer.position);

    if (i % 3 == 0) {
      const qreal alpha = std::pow(1.0 - age, 2.0) * endFade;
      if (alpha > 0.03) {
        const qreal size = (2.3 + 4.2 * (i % 5) / 4.0) * (0.5 + 0.5 * weight);
        paintSpark(
            painter, newer.position, size, i * 1.7 + now * 0.0025, i % 3, hsl(hue + 40.0, 0.85, 0.77, 0.85 * alpha)
        );
      }
    }
  }

  const qreal pulse = 0.5 + 0.5 * std::sin(now * 0.008 + m_rotation);
  const qreal haloRadius = 28.0 + 7.0 * pulse;
  QRadialGradient halo(m_cursor, haloRadius * 1.9);
  halo.setColorAt(0.0, hsl(m_hueC, 0.82, 0.78, 0.36 * endFade));
  halo.setColorAt(0.35, hsl(m_hueB, 0.9, 0.64, 0.15 * endFade));
  halo.setColorAt(1.0, hsl(m_hueB, 0.9, 0.6, 0.0));
  painter.setPen(Qt::NoPen);
  painter.setBrush(halo);
  painter.drawEllipse(m_cursor, haloRadius * 1.9, haloRadius * 1.9);
  painter.setBrush(Qt::NoBrush);
  painter.setPen(QPen(hsl(m_hueC, 0.9, 0.78, 0.32 * endFade), 1.4));
  painter.drawEllipse(m_cursor, haloRadius, haloRadius);
  paintSpark(painter, m_cursor, 5.5 + 1.8 * pulse, now * 0.002 + m_rotation, 0, hsl(m_hueC, 0.86, 0.8, 0.9 * endFade));
  painter.restore();
}

void CursorArrivalEffect::popAtCursor()
{
  prepareGeneration();

  QRect desktop;
  for (const QScreen *screen : QGuiApplication::screens()) {
    desktop = desktop.united(screen->geometry());
  }
  if (desktop.isEmpty()) {
    return;
  }

  setGeometry(desktop);
  m_origin = QPointF(desktop.topLeft());
  m_center = QPointF(QCursor::pos()) - m_origin;
  m_cursor = m_center;
  m_trail = {TrailPoint{m_center, 0}};
  m_lastPaintBounds = QRectF();
  m_clock.start();
  m_timer->start();
  show();
  raise();
  update();
}

void CursorArrivalEffect::paintSpark(
    QPainter &painter, const QPointF &center, qreal outer, qreal rotation, int shape, const QColor &color
) const
{
  painter.save();
  painter.translate(center);
  painter.rotate(rotation * 180.0 / kPi);
  painter.setPen(Qt::NoPen);
  painter.setBrush(color);
  if (shape == 0) {
    painter.drawPath(starPath(outer, outer * 0.36, 4));
    painter.setPen(QPen(QColor(color.red(), color.green(), color.blue(), color.alpha() / 3), 2.4));
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(QPointF(0.0, 0.0), outer * 0.72, outer * 0.72);
  } else if (shape == 1) {
    painter.drawPath(diamondPath(outer));
  } else {
    painter.drawEllipse(QPointF(0.0, 0.0), outer * 0.62, outer * 0.62);
    painter.setBrush(QColor(255, 255, 255, color.alpha() * 3 / 4));
    painter.drawEllipse(QPointF(0.0, 0.0), outer * 0.23, outer * 0.23);
  }
  painter.restore();
}

void CursorArrivalEffect::paintAura(QPainter &painter, qreal grow) const
{
  const qreal radius = 34.0 + 92.0 * grow;
  QRadialGradient glow(m_center, radius);
  glow.setColorAt(0.0, hsl(m_hueA, 0.88, 0.64, 0.4));
  glow.setColorAt(0.24, hsl(m_hueB, 0.92, 0.62, 0.2));
  glow.setColorAt(0.58, hsl(m_hueB, 0.92, 0.6, 0.065));
  glow.setColorAt(1.0, hsl(m_hueB, 0.9, 0.6, 0.0));
  painter.setPen(Qt::NoPen);
  painter.setBrush(glow);
  painter.drawEllipse(m_center, radius, radius);
}

void CursorArrivalEffect::paintCenterStar(QPainter &painter, qreal grow, qreal rotation, qreal outerScale) const
{
  const qreal outer = outerScale * (30.0 + 17.0 * grow);
  const int points = 4 + 2 * static_cast<int>(m_seed % 3);
  painter.save();
  painter.translate(m_center);
  painter.rotate(rotation * 180.0 / kPi);
  painter.setPen(QPen(hsl(m_hueC, 0.9, 0.76, 0.9), 2.0));
  QRadialGradient core(QPointF(0.0, 0.0), outer);
  core.setColorAt(0.0, hsl(m_hueC, 0.75, 0.92, 0.98));
  core.setColorAt(0.55, hsl(m_hueA, 0.92, 0.68, 0.9));
  core.setColorAt(1.0, hsl(m_hueB, 0.94, 0.64, 0.12));
  painter.setBrush(core);
  painter.drawPath(starPath(outer, outer * 0.36, points));
  painter.restore();
}

void CursorArrivalEffect::paintFirework(QPainter &painter, qreal progress, qreal grow) const
{
  const qreal rayLife = std::sin(kPi * clampUnit(progress / 0.86));
  for (int i = 0; i < m_rays; ++i) {
    const qreal angle = m_rotation + i * 2.0 * kPi / m_rays;
    const qreal inner = 14.0 + 22.0 * grow;
    const qreal outer = inner + (50.0 + 55.0 * rayLife) * (i % 2 == 0 ? 1.0 : 0.68);
    painter.setPen(QPen(
        hsl(i % 2 == 0 ? m_hueB : m_hueC, 0.88, 0.68, 0.72 * rayLife), i % 3 == 0 ? 2.8 : 1.7, Qt::SolidLine,
        Qt::RoundCap
    ));
    painter.drawLine(m_center + polar(inner, angle), m_center + polar(outer, angle));
  }

  for (const auto &spark : m_sparks) {
    const qreal local = clampUnit((progress - spark.delay) / (1.0 - spark.delay));
    if (local <= 0.0) {
      continue;
    }
    const qreal travel = easeOutCubic(local);
    const qreal radius = spark.radius * travel;
    const QPointF position =
        m_center + QPointF(std::cos(spark.angle) * radius, std::sin(spark.angle) * radius + 13.0 * local * local);
    const qreal alpha = local < 0.15 ? local / 0.15 : clampUnit((1.0 - local) / 0.85);
    const qreal size = spark.size * (0.7 + 0.45 * (1.0 - local)) * (0.6 + 0.4 * grow);
    paintSpark(
        painter, position, size, spark.angle + spark.spin * local, spark.shape, hsl(spark.hue, 0.9, 0.66, alpha)
    );
  }

  painter.setBrush(Qt::NoBrush);
  for (int layer = 0; layer < 2; ++layer) {
    const qreal radius = (26.0 + 44.0 * layer + 82.0 * grow) * (1.0 + layer * 0.16);
    painter.setPen(QPen(hsl(m_hueB + layer * 24.0, 0.9, 0.68, (1.0 - progress) * (0.55 - layer * 0.2)), 2.2));
    painter.drawEllipse(m_center, radius, radius);
  }
  paintCenterStar(painter, grow, m_rotation + m_swirl * progress * 2.6, 1.0);
}

void CursorArrivalEffect::paintSpiral(QPainter &painter, qreal progress, qreal grow) const
{
  if (m_sparks.isEmpty()) {
    return;
  }
  const int perArm = std::max(4, static_cast<int>(m_sparks.size()) / m_arms);
  for (int i = 0; i < perArm * m_arms; ++i) {
    const auto &spark = m_sparks.at(i);
    const int item = i % perArm;
    const int arm = i % m_arms;
    const qreal along = static_cast<qreal>(item + 1) / perArm;
    const qreal local = clampUnit((progress - spark.delay * 0.45) / (1.0 - spark.delay * 0.45));
    const qreal radius = (16.0 + along * 162.0) * easeOutCubic(local);
    const qreal angle = m_rotation + arm * 2.0 * kPi / m_arms + m_swirl * along * 2.5 * (0.45 + 0.55 * local);
    const qreal alpha = clampUnit((1.0 - local) / 0.72);
    const qreal size = spark.size * (0.65 + 0.4 * along) * (0.65 + 0.35 * grow);
    paintSpark(
        painter, m_center + polar(radius, angle), size, angle + spark.spin * (0.6 + local), spark.shape,
        hsl(spark.hue, 0.88, 0.68, alpha)
    );
  }

  painter.setBrush(Qt::NoBrush);
  painter.setPen(QPen(hsl(m_hueB, 0.9, 0.7, (1.0 - progress) * 0.4), 2.0));
  painter.drawEllipse(m_center, 34.0 + 115.0 * grow, 34.0 + 115.0 * grow);
  paintCenterStar(painter, grow, m_rotation - m_swirl * progress * 3.4, 1.05);
}

void CursorArrivalEffect::paintFlower(QPainter &painter, qreal progress, qreal grow) const
{
  const qreal length = (96.0 + 58.0 * m_petalLength) * grow;
  const qreal width = length * m_petalWidth;
  for (int i = 0; i < m_petals; ++i) {
    const qreal angle = m_rotation + i * 2.0 * kPi / m_petals + m_swirl * progress * 0.3;
    const qreal hue = m_hueA + (m_hueB - m_hueA) * i / std::max(1, m_petals - 1);
    QPainterPath petal;
    petal.moveTo(0.0, 0.0);
    petal.cubicTo(length * 0.27, -width, length * 0.76, -width, length, 0.0);
    petal.cubicTo(length * 0.76, width, length * 0.27, width, 0.0, 0.0);
    QLinearGradient gradient(0.0, 0.0, length, 0.0);
    gradient.setColorAt(0.0, hsl(hue, 0.95, 0.7, 0.9));
    gradient.setColorAt(0.62, hsl(hue + 12.0, 0.88, 0.64, 0.72));
    gradient.setColorAt(1.0, hsl(hue + 25.0, 0.9, 0.72, 0.04));
    painter.save();
    painter.translate(m_center);
    painter.rotate(angle * 180.0 / kPi);
    painter.setPen(QPen(hsl(hue, 0.85, 0.8, 0.72), 1.4));
    painter.setBrush(gradient);
    painter.drawPath(petal);
    painter.restore();
  }

  for (int i = 0; i < m_sparks.size(); ++i) {
    const auto &spark = m_sparks.at(i);
    const qreal local = clampUnit((progress - spark.delay) / (1.0 - spark.delay));
    const qreal angle = spark.angle + m_swirl * (0.6 + local * 0.7);
    const qreal radius = (122.0 + (spark.radius - 68.0) * 0.55) * grow;
    const qreal alpha = std::sin(kPi * clampUnit(local)) * 0.9;
    if (alpha <= 0.02) {
      continue;
    }
    paintSpark(
        painter, m_center + polar(radius, angle), spark.size * 0.75 * (0.6 + 0.4 * grow),
        angle + spark.spin * local * 2.0, spark.shape, hsl(spark.hue, 0.9, 0.7, alpha)
    );
  }

  painter.setPen(Qt::NoPen);
  painter.setBrush(hsl(m_hueC, 0.82, 0.64, 0.85 * (1.0 - progress)));
  painter.drawEllipse(m_center, 10.0 + 12.0 * grow, 10.0 + 12.0 * grow);
  paintCenterStar(painter, grow, m_rotation + m_swirl * progress * 1.6, 0.72);
}

void CursorArrivalEffect::paintOrbit(QPainter &painter, qreal progress, qreal grow) const
{
  const qreal ellipse = 112.0 + 54.0 * grow;
  painter.save();
  painter.translate(m_center);
  painter.rotate((m_rotation + m_swirl * progress * 1.25) * 180.0 / kPi);
  painter.setBrush(Qt::NoBrush);
  painter.setPen(QPen(hsl(m_hueB, 0.9, 0.68, (1.0 - progress) * 0.65), 2.0, Qt::DashLine, Qt::RoundCap));
  painter.drawEllipse(QPointF(0.0, 0.0), ellipse, ellipse * (0.42 + 0.16 * m_petalLength));
  painter.restore();

  for (int i = 0; i < m_sparks.size(); ++i) {
    const auto &spark = m_sparks.at(i);
    const qreal local = clampUnit((progress - spark.delay) / (1.0 - spark.delay));
    const qreal angle = spark.angle + m_swirl * progress * (1.0 + (i % 3) * 0.24);
    const qreal radius = (64.0 + (spark.radius - 68.0) * 0.86) * grow;
    const qreal bob = 8.0 * std::sin(local * 2.0 * kPi + i);
    const qreal alpha = std::sin(kPi * local) * 0.95;
    if (alpha <= 0.02) {
      continue;
    }
    paintSpark(
        painter, m_center + QPointF(std::cos(angle) * radius, std::sin(angle) * radius * 0.78 + bob),
        spark.size * 0.82 * (0.65 + 0.35 * grow), angle + spark.spin * local * 2.0, spark.shape,
        hsl(spark.hue, 0.9, 0.68, alpha)
    );
  }

  paintCenterStar(painter, grow, m_rotation - m_swirl * progress * 3.2, 1.18);
  paintCenterStar(painter, grow, m_rotation + m_swirl * progress * 2.0, 0.58);
}

void CursorArrivalEffect::paintEvent(QPaintEvent *event)
{
  Q_UNUSED(event)
  if (m_seed == 0) {
    return;
  }

  const qint64 now = m_clock.elapsed();
  const qreal progress = clampUnit(static_cast<qreal>(now) / kSparkleDurationMs);
  const qreal grow = easeOutCubic(progress / 0.62);
  const qreal fadeIn = smooth(progress / 0.07);
  const qreal fadeOut = smooth((1.0 - progress) / 0.28);

  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);
  if (now < kSparkleDurationMs) {
    painter.setOpacity(clampUnit(fadeIn * fadeOut));
    paintAura(painter, grow);
    switch (m_style) {
    case 0:
      paintFirework(painter, progress, grow);
      break;
    case 1:
      paintSpiral(painter, progress, grow);
      break;
    case 2:
      paintFlower(painter, progress, grow);
      break;
    default:
      paintOrbit(painter, progress, grow);
      break;
    }
    painter.setOpacity(1.0);
  }
  paintTrail(painter, now);
}
