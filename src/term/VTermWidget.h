#pragma once

#include <QAbstractScrollArea>
#include <QColor>
#include <QFont>
#include <QPoint>
#include <QPointer>
#include <QVector>

#include <deque>

#include <vterm.h>

#include "term/TerminalBackend.h"

// xterm-compatible terminal view: libvterm does the VT parsing / screen state,
// this widget paints the cells, keeps the scrollback and maps keyboard, IME,
// mouse selection and clipboard.
class VTermWidget : public QAbstractScrollArea {
    Q_OBJECT
public:
    explicit VTermWidget(QWidget *parent = nullptr);
    ~VTermWidget() override;

    void setBackend(TerminalBackend *backend);       // not owned
    TerminalBackend *backend() const { return m_backend; }
    void setColors(const QColor &fg, const QColor &bg);

    void feed(const QByteArray &data);
    void printNotice(const QString &text);
    void sendText(const QString &text);
    void setFinished(bool finished) { m_finished = finished; }

    int columns() const { return m_cols; }
    int rows() const { return m_rows; }

    void copySelection();
    void paste();
    void selectAllText();
    void clearScrollback();

Q_SIGNALS:
    void titleChanged(const QString &title);
    void restartRequested();

protected:
    bool event(QEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void inputMethodEvent(QInputMethodEvent *e) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery q) const override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    void focusInEvent(QFocusEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;
    void scrollContentsBy(int dx, int dy) override;
    bool focusNextPrevChild(bool) override { return false; }

private:
    // libvterm callbacks
    static int  cbDamage(VTermRect rect, void *user);
    static int  cbMoveCursor(VTermPos pos, VTermPos oldpos, int visible, void *user);
    static int  cbSetTermProp(VTermProp prop, VTermValue *val, void *user);
    static int  cbBell(void *user);
    static int  cbPushLine(int cols, const VTermScreenCell *cells, void *user);
    static int  cbPopLine(int cols, VTermScreenCell *cells, void *user);
    static int  cbClearScrollback(void *user);
    static void cbOutput(const char *s, size_t len, void *user);

    void   updateFontMetrics();
    void   updateScrollRange(bool keepAtBottom);
    void   scrollToBottom();
    bool   atBottom() const;
    int    topLine() const;
    void   fetchLine(int absLine, QVector<VTermScreenCell> *out) const;
    void   cellColors(const VTermScreenCell &c, QColor *fg, QColor *bg, bool *bgDefault) const;
    QColor toQColor(VTermColor c) const;
    QPoint cellAt(const QPoint &pos) const;    // (col, absolute line)
    bool   isSelected(int col, int absLine) const;
    QString selectedText() const;
    QString lineText(int absLine, int from, int to) const;
    void   damageRows(int fromRow, int toRow);

    VTerm         *m_vt = nullptr;
    VTermScreen   *m_screen = nullptr;
    QPointer<TerminalBackend> m_backend;

    int   m_rows = 24;
    int   m_cols = 80;
    QFont m_font, m_fontBold, m_fontItalic, m_fontBoldItalic;
    int   m_cw = 8, m_ch = 16, m_ascent = 12;

    QColor m_fg{0xd6, 0xd6, 0xd6};
    QColor m_bg{0x1d, 0x1f, 0x21};
    QColor m_palette[16];
    VTermScreenCell m_blank{};

    std::deque<QVector<VTermScreenCell>> m_scrollback;
    int m_scrollbackMax = 5000;

    VTermPos m_cursor{0, 0};
    bool     m_cursorVisible = true;
    int      m_cursorShape = VTERM_PROP_CURSORSHAPE_BLOCK;
    QString  m_titleBuf;
    QString  m_preedit;

    bool   m_selecting = false;
    bool   m_hasSelection = false;
    QPoint m_selAnchor, m_selEnd;

    bool   m_finished = false;
};
