/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QElapsedTimer>
#include <QPointF>
#include <QVector>
#include <QWidget>

class QPainter;
class QTimer;
class QColor;

//! Short procedural sparkle shown where a deliberate cursor jump arrives.
class CursorArrivalEffect : public QWidget
{
public:
  explicit CursorArrivalEffect();

  //! Start a fresh random-looking effect around the current pointer position.
  void popAtCursor();

  // Visible for the generation unit test.
  quint64 currentSeed() const
  {
    return m_seed;
  }
  int currentStyle() const
  {
    return m_style;
  }

protected:
  void paintEvent(QPaintEvent *event) override;

private:
  struct Spark
  {
    qreal angle = 0.0;
    qreal radius = 0.0;
    qreal size = 0.0;
    qreal delay = 0.0;
    qreal hue = 0.0;
    qreal spin = 0.0;
    int shape = 0;
  };

  void prepareGeneration();
  quint64 random64();
  qreal randomUnit();
  void paintAura(QPainter &painter, qreal grow) const;
  void paintFirework(QPainter &painter, qreal progress, qreal grow) const;
  void paintSpiral(QPainter &painter, qreal progress, qreal grow) const;
  void paintFlower(QPainter &painter, qreal progress, qreal grow) const;
  void paintOrbit(QPainter &painter, qreal progress, qreal grow) const;
  void paintSpark(
      QPainter &painter, const QPointF &center, qreal outer, qreal rotation, int shape, const QColor &color
  ) const;
  void paintCenterStar(QPainter &painter, qreal grow, qreal rotation, qreal outerScale) const;

  QTimer *m_timer = nullptr;
  QElapsedTimer m_clock;
  QPointF m_center;
  QVector<Spark> m_sparks;
  quint64 m_seed = 0;
  quint64 m_rngState = 0;
  int m_style = 0;
  int m_rays = 8;
  int m_petals = 6;
  int m_arms = 3;
  qreal m_hueA = 0.0;
  qreal m_hueB = 0.0;
  qreal m_hueC = 0.0;
  qreal m_rotation = 0.0;
  qreal m_swirl = 1.0;
  qreal m_petalLength = 1.0;
  qreal m_petalWidth = 0.3;
};
