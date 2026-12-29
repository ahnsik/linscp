#include "ui/TransferStatusWidget.h"

#include "core/FileUtil.h"
#include "transfer/TransferQueue.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QToolButton>

TransferStatusWidget::TransferStatusWidget(QWidget *parent) : QWidget(parent)
{
    m_icon = new QLabel(this);
    m_label = new QLabel(this);
    m_label->setMinimumWidth(180);
    m_label->setMaximumWidth(360);
    m_bar = new QProgressBar(this);
    m_bar->setFixedWidth(170);
    m_bar->setFixedHeight(14);
    m_bar->setTextVisible(true);
    m_bar->setRange(0, 1000);
    m_speed = new QLabel(this);
    m_speed->setStyleSheet(QStringLiteral("color:#666;"));
    auto button = [this](const QString &icon, const QString &tip) {
        auto *b = new QToolButton(this);
        b->setIcon(FileUtil::icon(icon));
        b->setIconSize(QSize(14, 14));
        b->setAutoRaise(true);
        b->setToolTip(tip);
        return b;
    };
    m_pause = button(QStringLiteral("pause"), QStringLiteral("일시 정지 / 계속"));
    m_cancel = button(QStringLiteral("delete"), QStringLiteral("현재 전송 취소"));
    m_list = button(QStringLiteral("queue"), QStringLiteral("전송 대기열 보기"));

    auto *l = new QHBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(6);
    l->addWidget(m_icon);
    l->addWidget(m_label);
    l->addWidget(m_bar);
    l->addWidget(m_speed);
    l->addStretch(1);
    l->addWidget(m_pause);
    l->addWidget(m_cancel);
    l->addWidget(m_list);

    connect(m_pause, &QToolButton::clicked, this, [this] {
        if (m_queue)
            m_queue->setPaused(!m_queue->isPaused());
    });
    connect(m_cancel, &QToolButton::clicked, this, [this] {
        if (m_queue)
            m_queue->cancelCurrent();
    });
    connect(m_list, &QToolButton::clicked, this, &TransferStatusWidget::showQueueRequested);
    refresh();
}

void TransferStatusWidget::setQueue(TransferQueue *queue)
{
    if (m_queue)
        disconnect(m_queue, nullptr, this, nullptr);
    m_queue = queue;
    if (queue)
        connect(queue, &TransferQueue::changed, this, &TransferStatusWidget::refresh);
    refresh();
}

void TransferStatusWidget::refresh()
{
    TransferQueue *q = m_queue;
    const bool active = q && q->isActive();
    m_pause->setEnabled(active);
    m_cancel->setEnabled(active);
    m_list->setEnabled(q != nullptr);
    if (!active) {
        m_icon->setPixmap(FileUtil::icon(QStringLiteral("queue")).pixmap(14, 14));
        m_label->setText(q && !q->lastError().isEmpty() ? QStringLiteral("⚠ ") + q->lastError()
                                                        : QStringLiteral("전송 대기 중인 작업 없음"));
        m_label->setToolTip(q ? q->lastError() : QString());
        m_bar->setValue(0);
        m_bar->setFormat(QString());
        m_bar->setVisible(false);
        m_speed->clear();
        return;
    }
    const TransferJob &job = q->current();
    m_icon->setPixmap(FileUtil::icon(job.upload ? QStringLiteral("upload") : QStringLiteral("download")).pixmap(14, 14));
    const QString name = QFontMetrics(m_label->font()).elidedText(q->currentFile(), Qt::ElideMiddle, 300);
    m_label->setText(QStringLiteral("%1 %2").arg(job.upload ? QStringLiteral("업로드") : QStringLiteral("다운로드"), name));
    m_label->setToolTip(q->currentFile());
    m_bar->setVisible(true);
    const quint64 total = q->total();
    const int permille = total ? static_cast<int>(std::min<quint64>(1000, q->done() * 1000 / total)) : 0;
    m_bar->setValue(permille);
    m_bar->setFormat(QStringLiteral("%1%").arg(permille / 10));
    QString speed;
    if (q->isPaused()) {
        speed = QStringLiteral("일시 정지됨");
    } else if (q->speed() > 0) {
        speed = QStringLiteral("%1/s").arg(FileUtil::humanSize(static_cast<quint64>(q->speed())));
        if (total > q->done())
            speed += QStringLiteral(" · 남은 시간 %1").arg(FileUtil::formatDuration(static_cast<qint64>((total - q->done()) / q->speed())));
    }
    speed += QStringLiteral(" · %1 / %2").arg(FileUtil::humanSize(q->done()), FileUtil::humanSize(total));
    if (!q->pending().isEmpty())
        speed += QStringLiteral(" · 대기 %1개").arg(q->pending().size());
    m_speed->setText(speed);
    m_pause->setIcon(FileUtil::icon(q->isPaused() ? QStringLiteral("play") : QStringLiteral("pause")));
}
