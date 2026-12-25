/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/FileTransferCenter.h"

#include "common/VersionInfo.h"

#include <QAbstractItemView>
#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace {

QString yesNo(bool value)
{
  return value ? QStringLiteral("Да") : QStringLiteral("Нет");
}

QString protocolName(int minor, quint32 caps)
{
  if (minor >= 9 && caps == 0) {
    return QStringLiteral("определяется…");
  }
  if (minor >= 9) {
    return QStringLiteral("1.9+");
  }
  if (minor > 0) {
    return QStringLiteral("1.%1").arg(minor);
  }
  return QStringLiteral("≤1.8");
}

QString bytesText(quint64 bytes)
{
  constexpr double kKiB = 1024.0;
  constexpr double kMiB = kKiB * 1024.0;
  constexpr double kGiB = kMiB * 1024.0;
  if (bytes >= kGiB) {
    return QStringLiteral("%1 ГБ").arg(static_cast<double>(bytes) / kGiB, 0, 'f', 2);
  }
  if (bytes >= kMiB) {
    return QStringLiteral("%1 МБ").arg(static_cast<double>(bytes) / kMiB, 0, 'f', 1);
  }
  if (bytes >= kKiB) {
    return QStringLiteral("%1 КБ").arg(static_cast<double>(bytes) / kKiB, 0, 'f', 1);
  }
  return QStringLiteral("%1 Б").arg(bytes);
}

QString stateText(const QString &state)
{
  if (state == QStringLiteral("queued"))
    return QStringLiteral("В очереди");
  if (state == QStringLiteral("preparing") || state == QStringLiteral("scanning"))
    return QStringLiteral("Подготовка");
  if (state == QStringLiteral("waitingAccept"))
    return QStringLiteral("Ожидание второго ПК");
  if (state == QStringLiteral("transferring"))
    return QStringLiteral("Передача");
  if (state == QStringLiteral("committing"))
    return QStringLiteral("Сохранение");
  if (state == QStringLiteral("ready"))
    return QStringLiteral("Готово к вставке");
  if (state == QStringLiteral("completed"))
    return QStringLiteral("Готово");
  if (state == QStringLiteral("failed"))
    return QStringLiteral("Ошибка");
  if (state == QStringLiteral("cancelled"))
    return QStringLiteral("Отменено");
  if (state == QStringLiteral("interrupted"))
    return QStringLiteral("Связь потеряна");
  return state.isEmpty() ? QStringLiteral("—") : state;
}

QString modeText(const QString &mode)
{
  if (mode == QStringLiteral("inbox") || mode == QStringLiteral("send"))
    return QStringLiteral("Отправка");
  if (mode == QStringLiteral("clipboard"))
    return QStringLiteral("Буфер файлов");
  if (mode == QStringLiteral("drag"))
    return QStringLiteral("Перетаскивание");
  return mode;
}

QString directionText(const QString &direction)
{
  if (direction == QStringLiteral("incoming"))
    return QStringLiteral("Входящая");
  if (direction == QStringLiteral("outgoing"))
    return QStringLiteral("Исходящая");
  return direction;
}

QString progressText(const QJsonObject &job)
{
  const auto done = static_cast<quint64>(job.value(QStringLiteral("bytesDone")).toInteger());
  const auto total = static_cast<quint64>(job.value(QStringLiteral("bytesTotal")).toInteger());
  QStringList parts;
  if (total > 0) {
    const unsigned percent = static_cast<unsigned>(std::min<quint64>(100, done * 100 / total));
    parts << QStringLiteral("%1 / %2 (%3%)").arg(bytesText(done), bytesText(total)).arg(percent);
  } else if (done > 0) {
    parts << bytesText(done);
  } else {
    parts << QStringLiteral("—");
  }
  const double speed = job.value(QStringLiteral("speedBps")).toDouble();
  if (speed > 0.5) {
    parts << QStringLiteral("%1/с").arg(bytesText(static_cast<quint64>(speed)));
  }
  const qint64 eta = job.value(QStringLiteral("etaSeconds")).toInteger();
  if (eta > 0) {
    parts << QStringLiteral("осталось ≈ %1 с").arg(eta);
  }
  return parts.join(QStringLiteral(" · "));
}

} // namespace

FileTransferCenter::FileTransferCenter(QWidget *parent) : QDialog(parent)
{
  setObjectName(QStringLiteral("fileTransferCenter"));
  setWindowTitle(QStringLiteral("Deskflow — передача файлов"));
  setModal(false);
  resize(820, 560);

  m_summary = new QLabel(this);
  m_summary->setObjectName(QStringLiteral("transferSummary"));
  m_summary->setText(QStringLiteral("Сведения о соединении ещё не получены."));
  m_hint = new QLabel(this);
  m_hint->setObjectName(QStringLiteral("transferHint"));
  m_hint->setWordWrap(true);
  m_hint->setTextInteractionFlags(Qt::TextSelectableByMouse);

  m_peers = new QTableWidget(0, 6, this);
  m_peers->setObjectName(QStringLiteral("transferPeers"));
  m_peers->setHorizontalHeaderLabels(
      {QStringLiteral("Компьютер"), QStringLiteral("Протокол"), QStringLiteral("Файлы → ему"),
       QStringLiteral("Файлы ← от него"), QStringLiteral("Быстрая отправка"), QStringLiteral("Файловый буфер")}
  );
  m_peers->setEditTriggers(QAbstractItemView::NoEditTriggers);
  m_peers->setSelectionBehavior(QAbstractItemView::SelectRows);
  m_peers->verticalHeader()->hide();
  m_peers->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);

  auto *jobsTitle = new QLabel(QStringLiteral("Передачи"), this);
  m_jobsEmpty = new QLabel(
      QStringLiteral("Передач пока нет. Перетащите файлы через край экрана или выберите «Отправить через Deskflow…»."),
      this
  );
  m_jobsEmpty->setObjectName(QStringLiteral("transferJobsEmpty"));
  m_jobsEmpty->setWordWrap(true);
  m_jobsEmpty->setAlignment(Qt::AlignCenter);
  m_jobsEmpty->setMinimumHeight(70);
  m_jobs = new QTableWidget(0, 6, this);
  m_jobs->setObjectName(QStringLiteral("transferJobs"));
  m_jobs->setHorizontalHeaderLabels(
      {QStringLiteral("Режим"), QStringLiteral("Направление"), QStringLiteral("ПК"), QStringLiteral("Состояние"),
       QStringLiteral("Прогресс"), QStringLiteral("Действия")}
  );
  m_jobs->setEditTriggers(QAbstractItemView::NoEditTriggers);
  m_jobs->setSelectionBehavior(QAbstractItemView::SelectRows);
  m_jobs->verticalHeader()->hide();
  m_jobs->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
  m_jobs->setMinimumHeight(140);
  m_jobs->setVisible(false);

  m_copyDiagnostics = new QPushButton(QStringLiteral("Скопировать диагностику"), this);
  m_copyDiagnostics->setObjectName(QStringLiteral("copyTransferDiagnostics"));
  connect(m_copyDiagnostics, &QPushButton::clicked, this, &FileTransferCenter::copyDiagnostics);
  auto *closeButton = new QPushButton(QStringLiteral("Закрыть"), this);
  closeButton->setObjectName(QStringLiteral("closeTransferCenter"));
  connect(closeButton, &QPushButton::clicked, this, &QDialog::close);

  auto *bottom = new QHBoxLayout;
  bottom->addWidget(m_copyDiagnostics);
  bottom->addStretch(1);
  bottom->addWidget(closeButton);

  auto *layout = new QVBoxLayout(this);
  layout->addWidget(m_summary);
  layout->addWidget(m_hint);
  layout->addWidget(m_peers);
  layout->addWidget(jobsTitle);
  layout->addWidget(m_jobsEmpty);
  layout->addWidget(m_jobs);
  layout->addLayout(bottom);
}

void FileTransferCenter::setStatusJson(const QString &json)
{
  QJsonParseError error;
  const auto document = QJsonDocument::fromJson(json.toUtf8(), &error);
  if (error.error != QJsonParseError::NoError || !document.isObject()) {
    return;
  }
  const auto object = document.object();
  if (object.value(QStringLiteral("v")).toInt() != 1) {
    return;
  }
  m_status = object;
  rebuildPeerTable();
}

void FileTransferCenter::setJobsJson(const QString &json)
{
  QJsonParseError error;
  const auto document = QJsonDocument::fromJson(json.toUtf8(), &error);
  if (error.error != QJsonParseError::NoError || !document.isObject()) {
    return;
  }
  const auto object = document.object();
  if (object.value(QStringLiteral("v")).toInt() != 1) {
    return;
  }
  m_jobsSnapshot = object;
  rebuildJobTable();
}

void FileTransferCenter::rebuildPeerTable()
{
  const auto peers = m_status.value(QStringLiteral("peers")).toArray();
  m_peers->setRowCount(static_cast<int>(peers.size()));
  bool legacy = false;
  for (int row = 0; row < peers.size(); ++row) {
    const auto peer = peers.at(row).toObject();
    const int minor = peer.value(QStringLiteral("protocolMinor")).toInt();
    const auto caps = static_cast<quint32>(peer.value(QStringLiteral("caps")).toInteger());
    if (minor < 9) {
      legacy = true; // 0 means an older protocol or a peer that never sent Caps
    }
    const bool send = peer.value(QStringLiteral("canSendToPeer")).toBool();
    const bool receive = peer.value(QStringLiteral("canReceiveFromPeer")).toBool();
    const bool jobs = peer.value(QStringLiteral("canSendFiles")).toBool();
    const bool clipboard = peer.value(QStringLiteral("canClipboardFiles")).toBool();
    QStringList cells{
        peer.value(QStringLiteral("name")).toString(),
        protocolName(minor, caps),
        yesNo(send),
        yesNo(receive),
        yesNo(jobs),
        yesNo(clipboard)
    };
    for (int column = 0; column < cells.size(); ++column) {
      auto *item = new QTableWidgetItem(cells.at(column));
      if (column >= 2) {
        item->setTextAlignment(Qt::AlignCenter);
      }
      m_peers->setItem(row, column, item);
    }
  }

  const bool server = m_status.value(QStringLiteral("role")).toString() == QStringLiteral("server");
  if (server) {
    m_summary->setText(
        peers.isEmpty() ? QStringLiteral("Сервер · подключённых клиентов пока нет")
                        : QStringLiteral("Сервер · подключено ПК: %1").arg(peers.size())
    );
  } else if (peers.isEmpty()) {
    m_summary->setText(QStringLiteral("Клиент · сервер ещё не подключён"));
  } else {
    m_summary->setText(
        QStringLiteral("Клиент · сервер: %1").arg(peers.at(0).toObject().value(QStringLiteral("name")).toString())
    );
  }

  if (legacy) {
    m_hint->setText(QStringLiteral(
        "Один из ПК работает на старой версии Deskflow (≤1.8). Пока его не обновят до этой же сборки, "
        "файлы не смогут перейти на ту сторону. Мышь и клавиатура продолжат работать."
    ));
  } else if (peers.isEmpty()) {
    m_hint->setText(QStringLiteral("Подключите второй ПК. Обе стороны должны работать на этой сборке с протоколом 1.9.")
    );
  } else {
    m_hint->setText(QStringLiteral(
        "Обычное перетаскивание доступно, когда обе колонки «Файлы» показывают «Да». Если файл не "
        "выходит за край экрана — проверьте протокол второго ПК в этой таблице."
    ));
  }
}

void FileTransferCenter::rebuildJobTable()
{
  const auto jobs = m_jobsSnapshot.value(QStringLiteral("jobs")).toArray();
  m_jobs->setRowCount(0);
  m_jobs->setVisible(!jobs.isEmpty());
  m_jobsEmpty->setVisible(jobs.isEmpty());
  m_jobs->setRowCount(static_cast<int>(jobs.size()));

  for (int row = 0; row < jobs.size(); ++row) {
    const auto job = jobs.at(row).toObject();
    const qint64 id = job.value(QStringLiteral("id")).toInteger();
    const QString detail = job.value(QStringLiteral("detail")).toString();
    const QStringList cells{
        modeText(job.value(QStringLiteral("mode")).toString()),
        directionText(job.value(QStringLiteral("direction")).toString()),
        job.value(QStringLiteral("peer")).toString(),
        stateText(job.value(QStringLiteral("state")).toString()),
        progressText(job),
    };
    for (int column = 0; column < cells.size(); ++column) {
      auto *item = new QTableWidgetItem(cells.at(column));
      if (column == 3 && !detail.isEmpty()) {
        item->setToolTip(detail);
      }
      m_jobs->setItem(row, column, item);
    }

    auto *actions = new QWidget(m_jobs);
    auto *buttons = new QHBoxLayout(actions);
    buttons->setContentsMargins(2, 0, 2, 0);
    buttons->setSpacing(4);
    if (job.value(QStringLiteral("canCancel")).toBool()) {
      auto *cancel = new QPushButton(QStringLiteral("Отменить"), actions);
      cancel->setObjectName(QStringLiteral("cancelTransferJob"));
      connect(cancel, &QPushButton::clicked, this, [this, id] { Q_EMIT cancelJobRequested(static_cast<quint64>(id)); });
      buttons->addWidget(cancel);
    }
    if (job.value(QStringLiteral("canOpenFolder")).toBool()) {
      auto *open = new QPushButton(QStringLiteral("Открыть папку"), actions);
      open->setObjectName(QStringLiteral("openTransferFolder"));
      connect(open, &QPushButton::clicked, this, [this, id] { Q_EMIT openFolderRequested(static_cast<quint64>(id)); });
      buttons->addWidget(open);
    }
    if (job.value(QStringLiteral("canPublish")).toBool()) {
      auto *publish = new QPushButton(QStringLiteral("В буфер"), actions);
      publish->setObjectName(QStringLiteral("publishTransferClipboard"));
      connect(publish, &QPushButton::clicked, this, [this, id] {
        Q_EMIT publishJobRequested(static_cast<quint64>(id));
      });
      buttons->addWidget(publish);
    }
    buttons->addStretch(1);
    m_jobs->setCellWidget(row, 5, actions);
  }
}

bool FileTransferCenter::hasLegacyPeer() const
{
  for (const auto &value : m_status.value(QStringLiteral("peers")).toArray()) {
    if (value.toObject().value(QStringLiteral("protocolMinor")).toInt() < 9) {
      return true;
    }
  }
  return false;
}

QString FileTransferCenter::diagnosticText() const
{
  QStringList lines;
  lines << QStringLiteral("Deskflow file transfer diagnostics");
  lines << QStringLiteral("Deskflow: %1").arg(kDisplayVersion);
  lines << QStringLiteral("Generated: %1").arg(m_status.value(QStringLiteral("generatedAt")).toString());
  lines << QStringLiteral("Role: %1").arg(m_status.value(QStringLiteral("role")).toString());
  lines << QStringLiteral("Local capabilities: 0x%1")
               .arg(static_cast<quint32>(m_status.value(QStringLiteral("localCaps")).toInteger()), 0, 16);
  lines << QStringLiteral("Job engine: %1")
               .arg(
                   m_status.value(QStringLiteral("hasJobEngine")).toBool() ? QStringLiteral("yes")
                                                                           : QStringLiteral("no")
               );
  for (const auto &value : m_status.value(QStringLiteral("peers")).toArray()) {
    const auto peer = value.toObject();
    lines << QStringLiteral(
                 "Peer: %1 | protocol: 1.%2 | caps: 0x%3 | drag to peer: %4 | drag from peer: %5 | "
                 "jobs: %6 | clipboard files: %7"
    )
                 .arg(
                     peer.value(QStringLiteral("name")).toString(),
                     QString::number(peer.value(QStringLiteral("protocolMinor")).toInt()),
                     QString::number(peer.value(QStringLiteral("caps")).toInteger(), 16),
                     yesNo(peer.value(QStringLiteral("canSendToPeer")).toBool()),
                     yesNo(peer.value(QStringLiteral("canReceiveFromPeer")).toBool()),
                     yesNo(peer.value(QStringLiteral("canSendFiles")).toBool()),
                     yesNo(peer.value(QStringLiteral("canClipboardFiles")).toBool())
                 );
  }
  return lines.join(QLatin1Char('\n'));
}

void FileTransferCenter::copyDiagnostics()
{
  if (auto *clipboard = QGuiApplication::clipboard(); clipboard != nullptr) {
    clipboard->setText(diagnosticText());
  }
}
