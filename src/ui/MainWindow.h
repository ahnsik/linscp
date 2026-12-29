#pragma once

#include "core/SiteStore.h"

#include <QMainWindow>

class QLabel;
class QStackedWidget;
class QTabWidget;
class QTimer;
class FilePane;
class GuiPrompter;
class SessionWidget;
class TransferStatusWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    void openSession(const SessionConfig &cfg);

public Q_SLOTS:
    void showLogin();

protected:
    void closeEvent(QCloseEvent *e) override;

private:
    void buildMenus();
    QWidget *buildWelcome();
    SessionWidget *current() const;
    FilePane *pane() const;
    void updateStatus();
    void updateTitle();
    void closeTab(int index);
    void showQueue();
    void showServerInfo();
    void showShortcuts();
    void showAbout();

    template <typename F> void onPane(F f);

    GuiPrompter          *m_prompter;
    QStackedWidget       *m_stack;
    QTabWidget           *m_tabs;
    TransferStatusWidget *m_transfer;
    QLabel               *m_protocol;
    QLabel               *m_clock;
    QTimer               *m_timer;
};
