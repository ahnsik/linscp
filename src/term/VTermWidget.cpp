#include "term/VTermWidget.h"

#include "term/TerminalBackend.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QFontMetricsF>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>
#include <QScrollBar>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

#define LINSCP_VTERM_HAS_SB_CLEAR (VTERM_VERSION_MAJOR > 0 || VTERM_VERSION_MINOR >= 3)

namespace {

const QColor kSelectionBg(0x3a, 0x5f, 0x94);
const QColor kSelectionFg(0xff, 0xff, 0xff);
const QColor kCursor(0xc8, 0xc8, 0xc8);

const char *const kTango[16] = {
    "#2e3436", "#cc0000", "#4e9a06", "#c4a000", "#3465a4", "#75507b", "#06989a", "#d3d7cf",
    "#555753", "#ef2929", "#8ae234", "#fce94f", "#729fcf", "#ad7fa8", "#34e2e2", "#eeeeec"};

void setRgb(VTermColor *c, const QColor &q)
{
    vterm_color_rgb(c, static_cast<uint8_t>(q.red()), static_cast<uint8_t>(q.green()), static_cast<uint8_t>(q.blue()));
}

bool isContinuation(const VTermScreenCell &c) { return c.chars[0] == static_cast<uint32_t>(-1); }

QString cellString(const VTermScreenCell &c)
{
    QString s;
    for (int i = 0; i < VTERM_MAX_CHARS_PER_CELL && c.chars[i]; ++i) {
        const char32_t cp = c.chars[i];
        s += QString::fromUcs4(&cp, 1);
    }
    return s;
}

} // namespace

VTermWidget::VTermWidget(QWidget *parent) : QAbstractScrollArea(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_InputMethodEnabled);
    setFrameShape(QFrame::NoFrame);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    viewport()->setAttribute(Qt::WA_OpaquePaintEvent);
    viewport()->setCursor(Qt::IBeamCursor);

    for (int i = 0; i < 16; ++i)
        m_palette[i] = QColor(QLatin1String(kTango[i]));

    QFont f;
    f.setFamilies({QStringLiteral("DejaVu Sans Mono"), QStringLiteral("Cascadia Mono"), QStringLiteral("Consolas"),
                   QStringLiteral("Menlo"), QStringLiteral("SF Mono"), QStringLiteral("Monaco"),
                   QStringLiteral("Ubuntu Mono"), QStringLiteral("Noto Sans Mono"), QStringLiteral("D2Coding")});
    f.setStyleHint(QFont::Monospace, QFont::PreferMatch);
    f.setFixedPitch(true);
#ifdef Q_OS_MACOS
    f.setPointSizeF(12.0);
#else
    f.setPointSizeF(10.5);
#endif
    f.setKerning(false);
    m_font = f;

    m_vt = vterm_new(m_rows, m_cols);
    vterm_set_utf8(m_vt, 1);
    vterm_output_set_callback(m_vt, &VTermWidget::cbOutput, this);
    m_screen = vterm_obtain_screen(m_vt);

    // libvterm keeps the pointer: the callback table must outlive the screen.
    static const VTermScreenCallbacks callbacks = [] {
        VTermScreenCallbacks cb;
        std::memset(&cb, 0, sizeof cb);
        cb.damage = &VTermWidget::cbDamage;
        cb.movecursor = &VTermWidget::cbMoveCursor;
        cb.settermprop = &VTermWidget::cbSetTermProp;
        cb.bell = &VTermWidget::cbBell;
        cb.sb_pushline = &VTermWidget::cbPushLine;
        cb.sb_popline = &VTermWidget::cbPopLine;
#if LINSCP_VTERM_HAS_SB_CLEAR
        cb.sb_clear = &VTermWidget::cbClearScrollback;
#endif
        return cb;
    }();
    vterm_screen_set_callbacks(m_screen, &callbacks, this);
    vterm_screen_set_damage_merge(m_screen, VTERM_DAMAGE_SCROLL);
    vterm_screen_enable_altscreen(m_screen, 1);
    vterm_screen_reset(m_screen, 1);

    setColors(m_fg, m_bg);
    updateFontMetrics();
    updateScrollRange(true);
}

VTermWidget::~VTermWidget()
{
    vterm_free(m_vt);
}

void VTermWidget::setBackend(TerminalBackend *backend)
{
    m_backend = backend;
    m_finished = false;
    if (backend)
        backend->resize(m_cols, m_rows);
}

void VTermWidget::setColors(const QColor &fg, const QColor &bg)
{
    m_fg = fg;
    m_bg = bg;
    VTermState *st = vterm_obtain_state(m_vt);
    VTermColor f, b;
    setRgb(&f, fg);
    setRgb(&b, bg);
    vterm_state_set_default_colors(st, &f, &b);
    for (int i = 0; i < 16; ++i) {
        VTermColor c;
        setRgb(&c, m_palette[i]);
        vterm_state_set_palette_color(st, i, &c);
    }
    std::memset(&m_blank, 0, sizeof m_blank);
    m_blank.width = 1;
    m_blank.fg = f;
    m_blank.fg.type |= VTERM_COLOR_DEFAULT_FG;
    m_blank.bg = b;
    m_blank.bg.type |= VTERM_COLOR_DEFAULT_BG;

    QPalette pal = viewport()->palette();
    pal.setColor(QPalette::Base, bg);
    pal.setColor(QPalette::Window, bg);
    viewport()->setPalette(pal);
    viewport()->update();
}

void VTermWidget::updateFontMetrics()
{
    const QFontMetricsF fm(m_font);
    const qreal adv = fm.horizontalAdvance(QLatin1Char('M'));
    m_cw = std::max(1, static_cast<int>(std::lround(adv)));
    m_ch = std::max(1, static_cast<int>(std::ceil(fm.height())));
    m_ascent = static_cast<int>(std::ceil(fm.ascent()));

    // Force every glyph advance onto the cell grid so runs of text line up.
    auto fit = [this](QFont f) {
        const qreal a = QFontMetricsF(f).horizontalAdvance(QLatin1Char('M'));
        f.setLetterSpacing(QFont::AbsoluteSpacing, m_cw - a);
        return f;
    };
    QFont b = m_font;      b.setBold(true);
    QFont i = m_font;      i.setItalic(true);
    QFont bi = b;          bi.setItalic(true);
    m_fontBold = fit(b);
    m_fontItalic = fit(i);
    m_fontBoldItalic = fit(bi);
    m_font = fit(m_font);
    verticalScrollBar()->setSingleStep(1);
}

// ---------------------------------------------------------------- callbacks

void VTermWidget::cbOutput(const char *s, size_t len, void *user)
{
    auto *self = static_cast<VTermWidget *>(user);
    if (self->m_backend && !self->m_finished)
        self->m_backend->write(QByteArray(s, static_cast<int>(len)));
}

int VTermWidget::cbDamage(VTermRect rect, void *user)
{
    static_cast<VTermWidget *>(user)->damageRows(rect.start_row, rect.end_row);
    return 1;
}

int VTermWidget::cbMoveCursor(VTermPos pos, VTermPos oldpos, int, void *user)
{
    auto *self = static_cast<VTermWidget *>(user);
    self->m_cursor = pos;
    self->damageRows(oldpos.row, oldpos.row + 1);
    self->damageRows(pos.row, pos.row + 1);
    return 1;
}

int VTermWidget::cbSetTermProp(VTermProp prop, VTermValue *val, void *user)
{
    auto *self = static_cast<VTermWidget *>(user);
    switch (prop) {
    case VTERM_PROP_CURSORVISIBLE:
        self->m_cursorVisible = val->boolean;
        self->damageRows(self->m_cursor.row, self->m_cursor.row + 1);
        break;
    case VTERM_PROP_CURSORSHAPE:
        self->m_cursorShape = val->number;
        break;
    case VTERM_PROP_TITLE:
#if LINSCP_VTERM_HAS_SB_CLEAR
        if (val->string.initial)
            self->m_titleBuf.clear();
        self->m_titleBuf += QString::fromUtf8(val->string.str, static_cast<int>(val->string.len));
        if (val->string.final)
            Q_EMIT self->titleChanged(self->m_titleBuf);
#else
        Q_EMIT self->titleChanged(QString::fromUtf8(val->string));
#endif
        break;
    default:
        break;
    }
    return 1;
}

int VTermWidget::cbBell(void *)
{
    return 1;
}

int VTermWidget::cbPushLine(int cols, const VTermScreenCell *cells, void *user)
{
    auto *self = static_cast<VTermWidget *>(user);
    const bool bottom = self->atBottom();
    QVector<VTermScreenCell> line(cells, cells + cols);
    while (!line.isEmpty() && line.last().chars[0] == 0 && VTERM_COLOR_IS_DEFAULT_BG(&line.last().bg))
        line.removeLast();
    self->m_scrollback.push_back(std::move(line));
    if (static_cast<int>(self->m_scrollback.size()) > self->m_scrollbackMax) {
        self->m_scrollback.pop_front();
        if (self->m_hasSelection) {
            self->m_selAnchor.ry()--;
            self->m_selEnd.ry()--;
            if (self->m_selAnchor.y() < 0 || self->m_selEnd.y() < 0)
                self->m_hasSelection = false;
        }
    }
    self->updateScrollRange(bottom);
    return 1;
}

int VTermWidget::cbPopLine(int cols, VTermScreenCell *cells, void *user)
{
    auto *self = static_cast<VTermWidget *>(user);
    if (self->m_scrollback.empty())
        return 0;
    const QVector<VTermScreenCell> line = std::move(self->m_scrollback.back());
    self->m_scrollback.pop_back();
    for (int i = 0; i < cols; ++i)
        cells[i] = i < line.size() ? line.at(i) : self->m_blank;
    self->updateScrollRange(true);
    return 1;
}

int VTermWidget::cbClearScrollback(void *user)
{
    static_cast<VTermWidget *>(user)->clearScrollback();
    return 1;
}

// ---------------------------------------------------------------- state

bool VTermWidget::atBottom() const
{
    const QScrollBar *sb = verticalScrollBar();
    return sb->value() >= sb->maximum();
}

int VTermWidget::topLine() const
{
    return verticalScrollBar()->value();
}

void VTermWidget::updateScrollRange(bool keepAtBottom)
{
    QScrollBar *sb = verticalScrollBar();
    const int n = static_cast<int>(m_scrollback.size());
    sb->setRange(0, n);
    sb->setPageStep(m_rows);
    if (keepAtBottom)
        sb->setValue(n);
    viewport()->update();
}

void VTermWidget::scrollToBottom()
{
    verticalScrollBar()->setValue(verticalScrollBar()->maximum());
}

void VTermWidget::scrollContentsBy(int, int)
{
    viewport()->update();
}

void VTermWidget::damageRows(int fromRow, int toRow)
{
    const int sbN = static_cast<int>(m_scrollback.size());
    const int y0 = (sbN + fromRow - topLine()) * m_ch;
    const int y1 = (sbN + toRow - topLine()) * m_ch;
    if (y1 <= 0 || y0 >= viewport()->height())
        return;
    viewport()->update(0, y0, viewport()->width(), y1 - y0);
}

void VTermWidget::fetchLine(int absLine, QVector<VTermScreenCell> *out) const
{
    const int sbN = static_cast<int>(m_scrollback.size());
    if (absLine < sbN) {
        *out = m_scrollback[static_cast<size_t>(absLine)];
        if (out->size() > m_cols)
            out->resize(m_cols);
        while (out->size() < m_cols)
            out->append(m_blank);
        return;
    }
    out->resize(m_cols);
    VTermPos p;
    p.row = absLine - sbN;
    for (int c = 0; c < m_cols; ++c) {
        p.col = c;
        vterm_screen_get_cell(m_screen, p, &(*out)[c]);
    }
}

QColor VTermWidget::toQColor(VTermColor c) const
{
    vterm_screen_convert_color_to_rgb(m_screen, &c);
    return QColor(c.rgb.red, c.rgb.green, c.rgb.blue);
}

void VTermWidget::cellColors(const VTermScreenCell &c, QColor *fg, QColor *bg, bool *bgDefault) const
{
    const bool fgDef = VTERM_COLOR_IS_DEFAULT_FG(&c.fg);
    bool bgDef = VTERM_COLOR_IS_DEFAULT_BG(&c.bg);
    QColor f, b;
    if (fgDef)
        f = m_fg;
    else if (VTERM_COLOR_IS_INDEXED(&c.fg) && c.fg.indexed.idx < 8 && c.attrs.bold)
        f = m_palette[c.fg.indexed.idx + 8];       // bold -> bright, like xterm
    else
        f = toQColor(c.fg);
    b = bgDef ? m_bg : toQColor(c.bg);
    if (c.attrs.reverse) {
        std::swap(f, b);
        bgDef = false;
    }
    *fg = f;
    *bg = b;
    *bgDefault = bgDef;
}

// ---------------------------------------------------------------- painting

void VTermWidget::paintEvent(QPaintEvent *e)
{
    QPainter p(viewport());
    const QRect clip = e->rect();
    p.fillRect(clip, m_bg);

    const int top = topLine();
    const int sbN = static_cast<int>(m_scrollback.size());
    const int r0 = std::max(0, clip.top() / m_ch);
    const int r1 = std::min(m_rows - 1, clip.bottom() / m_ch);
    QVector<VTermScreenCell> line;

    for (int r = r0; r <= r1; ++r) {
        const int abs = top + r;
        if (abs >= sbN + m_rows)
            break;
        fetchLine(abs, &line);
        const int y = r * m_ch;

        // backgrounds
        for (int c = 0; c < m_cols;) {
            const VTermScreenCell &cell = line[c];
            const int w = std::max(1, static_cast<int>(cell.width));
            QColor fg, bg;
            bool bgDef;
            cellColors(cell, &fg, &bg, &bgDef);
            if (isSelected(c, abs)) {
                bg = kSelectionBg;
                bgDef = false;
            }
            if (!bgDef)
                p.fillRect(c * m_cw, y, w * m_cw, m_ch, bg);
            c += w;
        }

        // text (ASCII runs share one drawText call)
        for (int c = 0; c < m_cols;) {
            const VTermScreenCell &cell = line[c];
            const int w = std::max(1, static_cast<int>(cell.width));
            const uint32_t ch0 = cell.chars[0];
            if (ch0 == 0 || isContinuation(cell) || (ch0 == ' ' && !cell.attrs.underline && !cell.attrs.strike)
                || cell.attrs.conceal) {
                c += w;
                continue;
            }
            QColor fg, bg;
            bool bgDef;
            cellColors(cell, &fg, &bg, &bgDef);
            const bool sel = isSelected(c, abs);
            if (sel)
                fg = kSelectionFg;
            p.setFont(cell.attrs.bold ? (cell.attrs.italic ? m_fontBoldItalic : m_fontBold)
                                      : (cell.attrs.italic ? m_fontItalic : m_font));
            p.setPen(fg);

            const int start = c;
            QString text;
            if (ch0 < 0x80 && cell.chars[1] == 0 && cell.width == 1) {
                while (c < m_cols) {
                    const VTermScreenCell &d = line[c];
                    if (d.chars[0] < 0x20 || d.chars[0] >= 0x7f || d.chars[1] != 0 || d.width != 1
                        || std::memcmp(&d.attrs, &cell.attrs, sizeof cell.attrs) != 0
                        || isSelected(c, abs) != sel)
                        break;
                    QColor dfg, dbg;
                    bool dDef;
                    cellColors(d, &dfg, &dbg, &dDef);
                    if (!sel && dfg != fg)
                        break;
                    text += QChar(static_cast<ushort>(d.chars[0]));
                    ++c;
                }
            } else {
                text = cellString(cell);
                c += w;
            }
            p.drawText(QPointF(start * m_cw, y + m_ascent), text);
            const int x1 = c * m_cw;
            if (cell.attrs.underline)
                p.drawLine(start * m_cw, y + m_ascent + 2, x1 - 1, y + m_ascent + 2);
            if (cell.attrs.strike)
                p.drawLine(start * m_cw, y + m_ch / 2, x1 - 1, y + m_ch / 2);
        }
    }

    // cursor
    const int curY = (sbN + m_cursor.row - top) * m_ch;
    const QRect cur(m_cursor.col * m_cw, curY, m_cw, m_ch);
    if (m_cursorVisible && !m_finished && curY >= 0 && curY < viewport()->height()) {
        if (hasFocus()) {
            if (m_cursorShape == VTERM_PROP_CURSORSHAPE_UNDERLINE) {
                p.fillRect(cur.left(), cur.bottom() - 1, cur.width(), 2, kCursor);
            } else if (m_cursorShape == VTERM_PROP_CURSORSHAPE_BAR_LEFT) {
                p.fillRect(cur.left(), cur.top(), 2, cur.height(), kCursor);
            } else {
                p.fillRect(cur, kCursor);
                VTermScreenCell cell;
                VTermPos pos = m_cursor;
                if (vterm_screen_get_cell(m_screen, pos, &cell) && cell.chars[0] && !isContinuation(cell)) {
                    p.setFont(m_font);
                    p.setPen(m_bg);
                    p.drawText(QPointF(cur.left(), cur.top() + m_ascent), cellString(cell));
                }
            }
        } else {
            p.setPen(kCursor);
            p.drawRect(cur.adjusted(0, 0, -1, -1));
        }
    }

    // input method pre-edit (e.g. Hangul composition) drawn at the cursor
    if (!m_preedit.isEmpty() && curY >= 0) {
        p.setFont(m_font);
        const int w = static_cast<int>(std::ceil(QFontMetricsF(m_font).horizontalAdvance(m_preedit)));
        const QRect pr(cur.left(), cur.top(), std::max(w, m_cw), m_ch);
        p.fillRect(pr, QColor(0x44, 0x47, 0x4c));
        p.setPen(Qt::white);
        p.drawText(QPointF(pr.left(), pr.top() + m_ascent), m_preedit);
        p.drawLine(pr.left(), pr.bottom(), pr.right(), pr.bottom());
    }
}

void VTermWidget::resizeEvent(QResizeEvent *e)
{
    QAbstractScrollArea::resizeEvent(e);
    const int cols = std::max(2, viewport()->width() / m_cw);
    const int rows = std::max(2, viewport()->height() / m_ch);
    if (cols == m_cols && rows == m_rows)
        return;
    const bool bottom = atBottom();
    m_cols = cols;
    m_rows = rows;
    vterm_set_size(m_vt, rows, cols);
    vterm_screen_flush_damage(m_screen);
    if (m_backend)
        m_backend->resize(cols, rows);
    updateScrollRange(bottom);
}

// ---------------------------------------------------------------- data

void VTermWidget::feed(const QByteArray &data)
{
    if (data.isEmpty())
        return;
    vterm_input_write(m_vt, data.constData(), static_cast<size_t>(data.size()));
    vterm_screen_flush_damage(m_screen);
}

void VTermWidget::printNotice(const QString &text)
{
    feed("\r\n\x1b[33m" + text.toUtf8() + "\x1b[0m\r\n");
}

void VTermWidget::sendText(const QString &text)
{
    if (m_backend && !m_finished)
        m_backend->write(text.toUtf8());
    scrollToBottom();
}

void VTermWidget::paste()
{
    QString text = QApplication::clipboard()->text();
    if (text.isEmpty() || !m_backend || m_finished)
        return;
    text.replace(QLatin1String("\r\n"), QLatin1String("\r"));
    text.replace(QLatin1Char('\n'), QLatin1Char('\r'));
    vterm_keyboard_start_paste(m_vt);      // bracketed paste when the application asked for it
    m_backend->write(text.toUtf8());
    vterm_keyboard_end_paste(m_vt);
    scrollToBottom();
}

void VTermWidget::copySelection()
{
    if (m_hasSelection)
        QApplication::clipboard()->setText(selectedText());
}

void VTermWidget::selectAllText()
{
    m_selAnchor = QPoint(0, 0);
    m_selEnd = QPoint(m_cols, static_cast<int>(m_scrollback.size()) + m_rows - 1);
    m_hasSelection = true;
    viewport()->update();
}

void VTermWidget::clearScrollback()
{
    m_scrollback.clear();
    m_hasSelection = false;
    updateScrollRange(true);
}

// ---------------------------------------------------------------- keyboard

bool VTermWidget::event(QEvent *e)
{
    // Keep F-keys, Delete, Ctrl+letters ... for the shell instead of window shortcuts.
    if (e->type() == QEvent::ShortcutOverride) {
        auto *ke = static_cast<QKeyEvent *>(e);
        const bool ctrlTab = (ke->modifiers() & Qt::ControlModifier)
                             && (ke->key() == Qt::Key_Tab || ke->key() == Qt::Key_Backtab);
        // Ctrl+Tab, F6 and Ctrl+Shift+L/T stay window shortcuts so focus can leave the terminal.
        const bool ctrlShift = (ke->modifiers() & Qt::ControlModifier) && (ke->modifiers() & Qt::ShiftModifier);
        const bool escape = ke->key() == Qt::Key_F6
                            || (ctrlShift && (ke->key() == Qt::Key_L || ke->key() == Qt::Key_T));
        if (!ctrlTab && !escape) {
            ke->accept();
            return true;
        }
    }
    return QAbstractScrollArea::event(e);
}

void VTermWidget::keyPressEvent(QKeyEvent *e)
{
    const int key = e->key();
    if (m_finished) {
        if (key == Qt::Key_Return || key == Qt::Key_Enter)
            Q_EMIT restartRequested();
        return;
    }
    const Qt::KeyboardModifiers mods = e->modifiers();
#ifdef Q_OS_MACOS
    const bool ctrl = mods & Qt::MetaModifier;      // physical Control key
    const bool cmd = mods & Qt::ControlModifier;    // Command key
#else
    const bool ctrl = mods & Qt::ControlModifier;
    const bool cmd = false;
#endif
    const bool shift = mods & Qt::ShiftModifier;
    const bool alt = mods & Qt::AltModifier;

    if ((cmd && key == Qt::Key_C) || (ctrl && shift && key == Qt::Key_C)) { copySelection(); return; }
    if ((cmd && key == Qt::Key_V) || (ctrl && shift && key == Qt::Key_V) || (shift && key == Qt::Key_Insert)) { paste(); return; }

    QScrollBar *sb = verticalScrollBar();
    if (shift && key == Qt::Key_PageUp)   { sb->setValue(sb->value() - std::max(1, m_rows - 1)); return; }
    if (shift && key == Qt::Key_PageDown) { sb->setValue(sb->value() + std::max(1, m_rows - 1)); return; }
    if (shift && key == Qt::Key_Home)     { sb->setValue(0); return; }
    if (shift && key == Qt::Key_End)      { scrollToBottom(); return; }

    int mod = VTERM_MOD_NONE;
    if (shift) mod |= VTERM_MOD_SHIFT;
    if (alt)   mod |= VTERM_MOD_ALT;
    if (ctrl)  mod |= VTERM_MOD_CTRL;

    VTermKey vk = VTERM_KEY_NONE;
    switch (key) {
    case Qt::Key_Return:
    case Qt::Key_Enter:     vk = VTERM_KEY_ENTER; break;
    case Qt::Key_Tab:       vk = VTERM_KEY_TAB; break;
    case Qt::Key_Backtab:   vk = VTERM_KEY_TAB; mod |= VTERM_MOD_SHIFT; break;
    case Qt::Key_Backspace: vk = VTERM_KEY_BACKSPACE; break;
    case Qt::Key_Escape:    vk = VTERM_KEY_ESCAPE; break;
    case Qt::Key_Up:        vk = VTERM_KEY_UP; break;
    case Qt::Key_Down:      vk = VTERM_KEY_DOWN; break;
    case Qt::Key_Left:      vk = VTERM_KEY_LEFT; break;
    case Qt::Key_Right:     vk = VTERM_KEY_RIGHT; break;
    case Qt::Key_Insert:    vk = VTERM_KEY_INS; break;
    case Qt::Key_Delete:    vk = VTERM_KEY_DEL; break;
    case Qt::Key_Home:      vk = VTERM_KEY_HOME; break;
    case Qt::Key_End:       vk = VTERM_KEY_END; break;
    case Qt::Key_PageUp:    vk = VTERM_KEY_PAGEUP; break;
    case Qt::Key_PageDown:  vk = VTERM_KEY_PAGEDOWN; break;
    default:
        if (key >= Qt::Key_F1 && key <= Qt::Key_F12)
            vk = static_cast<VTermKey>(VTERM_KEY_FUNCTION(key - Qt::Key_F1 + 1));
        break;
    }

    bool handled = true;
    if (vk != VTERM_KEY_NONE) {
        vterm_keyboard_key(m_vt, vk, static_cast<VTermModifier>(mod));
    } else if (ctrl && key >= Qt::Key_A && key <= Qt::Key_Z) {
        vterm_keyboard_unichar(m_vt, static_cast<uint32_t>('a' + (key - Qt::Key_A)), static_cast<VTermModifier>(mod));
    } else if (ctrl && (key == Qt::Key_Space || key == Qt::Key_At || key == Qt::Key_BracketLeft
                        || key == Qt::Key_Backslash || key == Qt::Key_BracketRight
                        || key == Qt::Key_AsciiCircum || key == Qt::Key_Underscore)) {
        const uint32_t ch = key == Qt::Key_Space ? ' ' : key == Qt::Key_At ? '@' : static_cast<uint32_t>(key);
        vterm_keyboard_unichar(m_vt, ch, static_cast<VTermModifier>(mod));
    } else {
        const QString t = e->text();
        handled = !t.isEmpty();
        for (const char32_t cp : t.toUcs4()) {
            if (cp < 0x20 || cp == 0x7f)
                continue;
            vterm_keyboard_unichar(m_vt, cp, static_cast<VTermModifier>(mod & ~VTERM_MOD_CTRL));
        }
    }
    if (handled) {
        scrollToBottom();
        e->accept();
    }
}

void VTermWidget::inputMethodEvent(QInputMethodEvent *e)
{
    const QString commit = e->commitString();
    if (!commit.isEmpty() && !m_finished) {
        for (const char32_t cp : commit.toUcs4())
            vterm_keyboard_unichar(m_vt, cp, VTERM_MOD_NONE);
        scrollToBottom();
    }
    m_preedit = e->preeditString();
    damageRows(m_cursor.row, m_cursor.row + 1);
    e->accept();
}

QVariant VTermWidget::inputMethodQuery(Qt::InputMethodQuery q) const
{
    switch (q) {
    case Qt::ImCursorRectangle: {
        const int y = (static_cast<int>(m_scrollback.size()) + m_cursor.row - topLine()) * m_ch;
        return QRect(m_cursor.col * m_cw, y, m_cw, m_ch).translated(viewport()->pos());
    }
    case Qt::ImFont:
        return m_font;
    case Qt::ImEnabled:
        return true;
    default:
        return QAbstractScrollArea::inputMethodQuery(q);
    }
}

void VTermWidget::focusInEvent(QFocusEvent *e)
{
    QAbstractScrollArea::focusInEvent(e);
    damageRows(m_cursor.row, m_cursor.row + 1);
}

void VTermWidget::focusOutEvent(QFocusEvent *e)
{
    QAbstractScrollArea::focusOutEvent(e);
    damageRows(m_cursor.row, m_cursor.row + 1);
}

// ---------------------------------------------------------------- selection

QPoint VTermWidget::cellAt(const QPoint &pos) const
{
    const int col = std::clamp((pos.x() + m_cw / 2) / m_cw, 0, m_cols);
    const int maxLine = static_cast<int>(m_scrollback.size()) + m_rows - 1;
    const int line = std::clamp(topLine() + pos.y() / m_ch, 0, maxLine);
    return QPoint(col, line);
}

bool VTermWidget::isSelected(int col, int absLine) const
{
    if (!m_hasSelection)
        return false;
    QPoint s = m_selAnchor, e = m_selEnd;
    if (e.y() < s.y() || (e.y() == s.y() && e.x() < s.x()))
        std::swap(s, e);
    if (absLine < s.y() || absLine > e.y())
        return false;
    if (s.y() == e.y())
        return col >= s.x() && col < e.x();
    if (absLine == s.y())
        return col >= s.x();
    if (absLine == e.y())
        return col < e.x();
    return true;
}

QString VTermWidget::lineText(int absLine, int from, int to) const
{
    QVector<VTermScreenCell> line;
    fetchLine(absLine, &line);
    QString s;
    for (int c = std::max(0, from); c < std::min(to, m_cols); ++c) {
        const VTermScreenCell &cell = line[c];
        if (isContinuation(cell))
            continue;
        s += cell.chars[0] ? cellString(cell) : QStringLiteral(" ");
    }
    while (s.endsWith(QLatin1Char(' ')))
        s.chop(1);
    return s;
}

QString VTermWidget::selectedText() const
{
    QPoint s = m_selAnchor, e = m_selEnd;
    if (e.y() < s.y() || (e.y() == s.y() && e.x() < s.x()))
        std::swap(s, e);
    QStringList lines;
    for (int l = s.y(); l <= e.y(); ++l) {
        const int from = l == s.y() ? s.x() : 0;
        const int to = l == e.y() ? e.x() : m_cols;
        lines << lineText(l, from, to);
    }
    return lines.join(QLatin1Char('\n'));
}

void VTermWidget::mousePressEvent(QMouseEvent *e)
{
    setFocus(Qt::MouseFocusReason);
    if (e->button() == Qt::LeftButton) {
        m_selAnchor = m_selEnd = cellAt(e->pos());
        m_selecting = true;
        m_hasSelection = false;
        viewport()->update();
    } else if (e->button() == Qt::MiddleButton && QApplication::clipboard()->supportsSelection()) {
        const QString t = QApplication::clipboard()->text(QClipboard::Selection);
        if (!t.isEmpty() && m_backend && !m_finished)
            m_backend->write(t.toUtf8());
    }
}

void VTermWidget::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_selecting)
        return;
    QScrollBar *sb = verticalScrollBar();
    if (e->pos().y() < 0)
        sb->setValue(sb->value() - 1);
    else if (e->pos().y() > viewport()->height())
        sb->setValue(sb->value() + 1);
    m_selEnd = cellAt(e->pos());
    m_hasSelection = m_selEnd != m_selAnchor;
    viewport()->update();
}

void VTermWidget::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton || !m_selecting)
        return;
    m_selecting = false;
    if (m_hasSelection && QApplication::clipboard()->supportsSelection())
        QApplication::clipboard()->setText(selectedText(), QClipboard::Selection);
}

void VTermWidget::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton)
        return;
    const QPoint at = cellAt(e->pos());
    const int col = std::min(at.x(), m_cols - 1);
    QVector<VTermScreenCell> line;
    fetchLine(at.y(), &line);
    auto isWord = [&](int c) {
        const uint32_t ch = line[c].chars[0];
        if (ch == 0 || ch == ' ')
            return false;
        if (ch >= 0x80)
            return true;
        return std::isalnum(static_cast<int>(ch)) || std::strchr("-_./~:@%+=", static_cast<int>(ch));
    };
    if (!isWord(col))
        return;
    int s = col, en = col;
    while (s > 0 && isWord(s - 1)) --s;
    while (en < m_cols - 1 && isWord(en + 1)) ++en;
    m_selAnchor = QPoint(s, at.y());
    m_selEnd = QPoint(en + 1, at.y());
    m_hasSelection = true;
    m_selecting = false;
    viewport()->update();
    if (QApplication::clipboard()->supportsSelection())
        QApplication::clipboard()->setText(selectedText(), QClipboard::Selection);
}

void VTermWidget::contextMenuEvent(QContextMenuEvent *e)
{
    QMenu menu(this);
    QAction *copy = menu.addAction(QStringLiteral("복사"), this, &VTermWidget::copySelection);
    copy->setEnabled(m_hasSelection);
    menu.addAction(QStringLiteral("붙여넣기"), this, &VTermWidget::paste)->setEnabled(!m_finished);
    menu.addSeparator();
    menu.addAction(QStringLiteral("모두 선택"), this, &VTermWidget::selectAllText);
    menu.addAction(QStringLiteral("스크롤백 지우기"), this, &VTermWidget::clearScrollback);
    if (m_finished) {
        menu.addSeparator();
        menu.addAction(QStringLiteral("터미널 다시 시작"), this, &VTermWidget::restartRequested);
    }
    menu.exec(e->globalPos());
}
