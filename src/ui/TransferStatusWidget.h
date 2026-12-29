#pragma once

#include <QPointer>
#include <QWidget>

class QLabel;
class QProgressBar;
class QToolButton;
class TransferQueue;

// Status bar part: current transfer, progress bar, speed, queue size, pause / cancel.
class TransferStatusWidget : public QWidget {
    Q_OBJECT
public:
    explicit TransferStatusWidget(QWidget *parent = nullptr);
    void setQueue(TransferQueue *queue);

Q_SIGNALS:
    void showQueueRequested();

private:
    void refresh();

    QPointer<TransferQueue> m_queue;
    QLabel       *m_icon;
    QLabel       *m_label;
    QProgressBar *m_bar;
    QLabel       *m_speed;
    QToolButton  *m_pause;
    QToolButton  *m_cancel;
    QToolButton  *m_list;
};
