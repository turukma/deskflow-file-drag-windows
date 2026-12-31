/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Two-Way contributors
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "UpdateDialog.h"

#include "UpdateManager.h"

#include <QDesktopServices>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace {

QString megabytes(qint64 bytes)
{
  return QStringLiteral("%1 МБ").arg(QString::number(static_cast<double>(bytes) / (1024.0 * 1024.0), 'f', 1));
}

} // namespace

UpdateDialog::UpdateDialog(UpdateManager *manager, QWidget *parent) : QDialog(parent), m_manager(manager)
{
  setWindowTitle(QStringLiteral("Обновление Deskflow"));
  setModal(true);
  setMinimumWidth(520);

  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(24, 20, 24, 20);
  layout->setSpacing(10);

  m_heading = new QLabel(this);
  m_heading->setObjectName(QStringLiteral("updateDialogHeading"));
  m_heading->setWordWrap(true);
  auto headingFont = m_heading->font();
  headingFont.setBold(true);
  headingFont.setPointSizeF(headingFont.pointSizeF() + 3.0);
  m_heading->setFont(headingFont);
  layout->addWidget(m_heading);

  m_details = new QLabel(this);
  m_details->setObjectName(QStringLiteral("updateDialogDetails"));
  m_details->setTextFormat(Qt::PlainText);
  m_details->setWordWrap(true);
  m_details->setTextInteractionFlags(Qt::TextSelectableByMouse);
  layout->addWidget(m_details);

  m_progress = new QProgressBar(this);
  m_progress->setObjectName(QStringLiteral("updateDialogProgress"));
  m_progress->setTextVisible(true);
  m_progress->setFormat(QStringLiteral("%p%"));
  m_progress->setMinimumHeight(22);
  layout->addWidget(m_progress);

  m_progressText = new QLabel(this);
  m_progressText->setObjectName(QStringLiteral("updateDialogProgressText"));
  layout->addWidget(m_progressText);

  layout->addSpacing(8);
  m_releaseLink = new QPushButton(QStringLiteral("Открыть описание релиза на GitHub"), this);
  m_releaseLink->setObjectName(QStringLiteral("updateDialogReleaseLink"));
  m_releaseLink->setFlat(true);
  m_releaseLink->setCursor(Qt::PointingHandCursor);
  layout->addWidget(m_releaseLink, 0, Qt::AlignLeft);

  auto *buttonRow = new QHBoxLayout();
  buttonRow->addStretch(1);
  m_close = new QPushButton(QStringLiteral("Закрыть"), this);
  m_close->setObjectName(QStringLiteral("updateDialogClose"));
  m_close->setAutoDefault(false);
  buttonRow->addWidget(m_close);
  m_primary = new QPushButton(QStringLiteral("Продолжить"), this);
  m_primary->setObjectName(QStringLiteral("updateDialogPrimary"));
  m_primary->setDefault(true);
  buttonRow->addWidget(m_primary);
  layout->addLayout(buttonRow);

  connect(m_manager, &UpdateManager::stateChanged, this, &UpdateDialog::refresh);
  connect(m_manager, &UpdateManager::downloadProgress, this, [this](qint64 received, qint64 total) {
    m_progressReceived = received;
    if (total > 0)
      m_progressTotal = total;
    if (m_manager->state() != UpdateManager::State::Downloading)
      return;
    if (m_progressTotal > 0) {
      m_progress->setRange(0, 100);
      m_progress->setValue(static_cast<int>(std::clamp<qint64>(received * 100 / m_progressTotal, 0, 100)));
      m_progressText->setText(QStringLiteral("Скачано %1 из %2").arg(megabytes(received), megabytes(m_progressTotal)));
    } else {
      m_progress->setRange(0, 0);
      m_progressText->setText(QStringLiteral("Скачано %1").arg(megabytes(received)));
    }
  });
  connect(m_close, &QPushButton::clicked, this, &UpdateDialog::reject);
  connect(m_primary, &QPushButton::clicked, this, &UpdateDialog::primaryClicked);
  connect(m_releaseLink, &QPushButton::clicked, this, &UpdateDialog::openReleasePage);

  refresh();
}

void UpdateDialog::reject()
{
  if (m_manager->isBusy())
    return;
  QDialog::reject();
}

void UpdateDialog::refresh()
{
  using State = UpdateManager::State;
  const auto state = m_manager->state();
  const auto &release = m_manager->release();
  const bool hasVersion = !release.version.isEmpty();
  const bool stateChanged = m_renderedState != static_cast<int>(state);
  m_renderedState = static_cast<int>(state);

  m_progress->hide();
  m_progressText->hide();
  m_primary->hide();
  m_close->setVisible(true);
  m_close->setEnabled(!m_manager->isBusy());
  m_close->setText(QStringLiteral("Закрыть"));
  m_releaseLink->setVisible(!release.htmlUrl.isEmpty());
  m_details->setTextFormat(Qt::PlainText);

  const auto addReleaseLink = [this, &release] {
    if (release.htmlUrl.isEmpty())
      return;
    m_releaseLink->setText(QStringLiteral("Открыть описание релиза %1 на GitHub").arg(release.version));
  };

  switch (state) {
  case State::Idle:
    m_heading->setText(QStringLiteral("Обновление Deskflow"));
    m_details->setText(QStringLiteral("Установлена версия %1. Проверьте, есть ли на GitHub более свежий выпуск.")
                           .arg(m_manager->currentVersion()));
    m_primary->setText(QStringLiteral("Проверить обновления"));
    m_primary->setVisible(true);
    break;

  case State::Checking:
    m_heading->setText(QStringLiteral("Проверяю обновления…"));
    m_details->setText(QStringLiteral("Установлена версия %1. Запрашиваю сведения о последнем релизе на GitHub.")
                           .arg(m_manager->currentVersion()));
    m_progress->setRange(0, 0);
    m_progress->show();
    break;

  case State::UpToDate:
    m_heading->setText(QStringLiteral("Установлена последняя версия"));
    m_details->setText(
        QStringLiteral(
            "Версия %1 — последняя: новых релизов на GitHub пока нет.\n\nПри следующем запуске приложение снова "
            "проверит обновления, если это включено в настройках."
        )
            .arg(m_manager->currentVersion())
    );
    m_progress->hide();
    break;

  case State::CheckFailed:
    m_heading->setText(QStringLiteral("Не удалось проверить обновления"));
    m_details->setText(
        QStringLiteral("%1\n\nПроверьте подключение к интернету и повторите попытку.").arg(m_manager->errorString())
    );
    m_primary->setText(QStringLiteral("Повторить проверку"));
    m_primary->setVisible(true);
    break;

  case State::Available:
    m_heading->setText(QStringLiteral("Доступна версия %1").arg(release.version));
    m_details->setText(QStringLiteral(
                           "Сейчас установлена версия %1.\n\nОбновление будет скачано с GitHub, проверено по SHA-256 и "
                           "распаковано в новую папку рядом с программой. Настройки, TLS и раскладка перенесутся "
                           "автоматически."
    )
                           .arg(m_manager->currentVersion()));
    m_primary->setText(QStringLiteral("Скачать и установить"));
    m_primary->setVisible(true);
    m_close->setText(QStringLiteral("Позже"));
    addReleaseLink();
    break;

  case State::Downloading:
    m_heading->setText(
        hasVersion ? QStringLiteral("Обновление до версии %1").arg(release.version)
                   : QStringLiteral("Загрузка обновления…")
    );
    m_details->setText(QStringLiteral("Скачиваю архив с GitHub. Пожалуйста, подождите."));
    if (stateChanged) {
      m_progressReceived = 0;
      m_progressTotal = release.portableSize;
    }
    m_progress->setRange(0, m_progressTotal > 0 ? 100 : 0);
    if (m_progressTotal > 0)
      m_progress->setValue(static_cast<int>(std::clamp<qint64>(m_progressReceived * 100 / m_progressTotal, 0, 100)));
    m_progress->show();
    m_progressText->setText(
        m_progressTotal > 0
            ? QStringLiteral("Скачано %1 из %2").arg(megabytes(m_progressReceived), megabytes(m_progressTotal))
            : QStringLiteral("Скачано %1").arg(megabytes(m_progressReceived))
    );
    m_progressText->show();
    addReleaseLink();
    break;

  case State::Verifying:
    m_heading->setText(
        hasVersion ? QStringLiteral("Проверяю обновление %1").arg(release.version)
                   : QStringLiteral("Проверка обновления")
    );
    m_details->setText(QStringLiteral("Сверяю SHA-256 скачанного архива с SHA256SUMS.txt из релиза."));
    m_progress->setRange(0, 0);
    m_progress->show();
    break;

  case State::Extracting:
    m_heading->setText(
        hasVersion ? QStringLiteral("Устанавливаю версию %1").arg(release.version)
                   : QStringLiteral("Установка обновления")
    );
    m_details->setText(QStringLiteral("Распаковываю обновление в новую папку рядом с программой."));
    m_progress->setRange(0, 0);
    m_progress->show();
    break;

  case State::ReadyToInstall:
    m_heading->setText(QStringLiteral("Обновление %1 готово к установке").arg(release.version));
    m_details->setText(QStringLiteral(
                           "Архив проверен и распакован в новую папку:\n%1\n\nНажмите «Перезапустить и установить». "
                           "Deskflow закроется и автоматически откроется новая версия. Настройки и сертификаты "
                           "перенесутся автоматически."
    )
                           .arg(m_manager->readyDirectory()));
    m_primary->setText(QStringLiteral("Перезапустить и установить"));
    m_primary->setVisible(true);
    m_close->setText(QStringLiteral("Позже"));
    addReleaseLink();
    break;

  case State::DownloadFailed:
    m_heading->setText(QStringLiteral("Не удалось скачать обновление"));
    m_details->setText(QStringLiteral("%1\n\nМожно повторить загрузку или скачать обновление вручную с GitHub.")
                           .arg(m_manager->errorString()));
    m_primary->setText(QStringLiteral("Повторить загрузку"));
    m_primary->setVisible(true);
    m_close->setText(QStringLiteral("Закрыть"));
    addReleaseLink();
    break;
  }

  if (state == State::Checking || state == State::Downloading || state == State::Verifying ||
      state == State::Extracting) {
    m_close->setEnabled(false);
  }
}

void UpdateDialog::primaryClicked()
{
  using State = UpdateManager::State;
  switch (m_manager->state()) {
  case State::Idle:
  case State::CheckFailed:
    m_manager->checkForUpdates();
    break;
  case State::Available:
  case State::DownloadFailed:
    m_manager->startDownload();
    break;
  case State::ReadyToInstall: {
    QString error;
    if (!m_manager->launchRestartHelper(&error)) {
      QMessageBox::warning(this, QStringLiteral("Обновление Deskflow"), error);
      return;
    }
    Q_EMIT restartRequested();
    accept();
    break;
  }
  default:
    break;
  }
}

void UpdateDialog::openReleasePage()
{
  const auto url = QUrl(m_manager->release().htmlUrl);
  if (url.isValid() && (url.scheme() == QStringLiteral("https") || url.scheme() == QStringLiteral("http")))
    QDesktopServices::openUrl(url);
}
