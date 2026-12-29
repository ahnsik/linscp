#pragma once

#include <QWidget>

#include <functional>

class QLabel;
class QToolButton;
class TerminalBackend;
class VTermWidget;

// Terminal area under a file pane: header bar (title, host, buttons) + VTermWidget.
class TerminalPanel : public QWidget {
    Q_OBJECT
public:
    using BackendFactory = std::function<TerminalBackend *(QObject *parent)>;

    TerminalPanel(const QString &title, const QString &badge, bool remote, QWidget *parent = nullptr);

    void setFactory(BackendFactory factory) { m_factory = std::move(factory); }
    void setHostText(const QString &text);
    void start();                       // (re)starts the backend
    bool isStarted() const { return m_backend != nullptr; }
    void sendCommand(const QString &line);   // writes line + Enter
    VTermWidget *view() const { return m_view; }
    bool isCollapsed() const;
    int headerHeight() const;

Q_SIGNALS:
    void cdHereRequested();                  // "cd to the pane's folder" button
    void collapseToggled(bool collapsed);

private:
    VTermWidget     *m_view;
    QLabel          *m_host;
    QToolButton     *m_collapse;
    QWidget         *m_header;
    TerminalBackend *m_backend = nullptr;
    BackendFactory   m_factory;
};
