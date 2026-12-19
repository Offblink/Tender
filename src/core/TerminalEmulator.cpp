#include "core/TerminalEmulator.h"

#include <QChar>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

int clampInt(int value, int lo, int hi)
{
    if (hi < lo)
        return lo;
    return value < lo ? lo : (value > hi ? hi : value);
}

QVector<int> parseParams(const QString &raw, int defaultWhenEmpty)
{
    QVector<int> out;
    if (raw.isEmpty()) {
        out.append(defaultWhenEmpty);
        return out;
    }
    const QStringList parts = raw.split(QLatin1Char(';'), Qt::KeepEmptyParts);
    out.reserve(parts.size());
    for (const QString &part : parts) {
        if (part.isEmpty()) {
            out.append(0);
        } else {
            bool ok = false;
            const int v = part.toInt(&ok);
            out.append(ok ? v : 0);
        }
    }
    return out;
}

int paramAt(const QVector<int> &params, int i, int def)
{
    if (i < 0 || i >= params.size())
        return def;
    const int v = params.at(i);
    return v == 0 && def > 0 ? def : v;
}

} // namespace

TerminalEmulator::TerminalEmulator(int cols, int rows)
{
    m_cols = qMax(2, cols);
    m_rows = qMax(1, rows);
    reset();
}

bool TerminalEmulator::isWideCodepoint(quint32 cp)
{
    if (cp < 0x1100)
        return false;
    return (cp <= 0x115F) || cp == 0x2329 || cp == 0x232A
        || (cp >= 0x2E80 && cp <= 0x303E) || (cp >= 0x3041 && cp <= 0x33FF)
        || (cp >= 0x3400 && cp <= 0x4DBF) || (cp >= 0x4E00 && cp <= 0x9FFF)
        || (cp >= 0xA000 && cp <= 0xA4CF) || (cp >= 0xA960 && cp <= 0xA97F)
        || (cp >= 0xAC00 && cp <= 0xD7A3) || (cp >= 0xF900 && cp <= 0xFAFF)
        || (cp >= 0xFE10 && cp <= 0xFE19) || (cp >= 0xFE30 && cp <= 0xFE6F)
        || (cp >= 0xFF00 && cp <= 0xFF60) || (cp >= 0xFFE0 && cp <= 0xFFE6)
        || (cp >= 0x1F300 && cp <= 0x1FAFF) || (cp >= 0x20000 && cp <= 0x3FFFD);
}

TerminalEmulator::Cell TerminalEmulator::blankCell(bool erase) const
{
    Cell c;
    c.text = QStringLiteral(" ");
    c.cont = false;
    c.wide = false;
    if (erase && m_pen.bg.type != Color::Default)
        c.bg = m_pen.bg;
    return c;
}

TerminalEmulator::CellRow TerminalEmulator::blankRow() const
{
    CellRow row;
    row.reserve(static_cast<size_t>(m_cols));
    const Cell blank = blankCell(false);
    for (int c = 0; c < m_cols; ++c)
        row.push_back(blank);
    return row;
}

void TerminalEmulator::clearRow(CellRow &row, int from, int to, bool erase)
{
    if (row.empty())
        return;
    const int lo = qMax(0, from);
    const int hi = qMin(static_cast<int>(row.size()) - 1, to);
    if (hi < lo)
        return;
    const Cell blank = blankCell(erase);
    for (int c = lo; c <= hi; ++c) {
        row[static_cast<size_t>(c)] = blank;
    }
}

void TerminalEmulator::reset()
{
    m_altActive = false;
    m_mainBackup.clear();
    m_scrollback.clear();
    m_scrollOffset = 0;
    m_scrollTop = 0;
    m_scrollBottom = m_rows - 1;
    m_row = 0;
    m_col = 0;
    m_wrapPending = false;
    m_pen = Cell();
    m_lastCp = 0;
    m_cursorVisible = true;
    m_appCursorKeys = false;
    m_bracketedPaste = false;
    m_autowrap = true;
    m_insertMode = false;
    m_savedRow = 0;
    m_savedCol = 0;
    m_savedPen = Cell();
    m_savedWrap = false;
    m_state = State::Ground;
    m_paramBuf.clear();
    m_oscBuf.clear();
    m_title.clear();
    m_screen.clear();
    m_screen.reserve(static_cast<size_t>(m_rows));
    for (int r = 0; r < m_rows; ++r)
        m_screen.push_back(blankRow());
}

void TerminalEmulator::resetState()
{
    m_state = State::Ground;
    m_paramBuf.clear();
    m_oscBuf.clear();
}

void TerminalEmulator::resize(int cols, int rows)
{
    cols = qMax(2, cols);
    rows = qMax(1, rows);
    if (cols == m_cols && rows == m_rows)
        return;
    const int oldCols = m_cols;
    const int oldRows = m_rows;
    m_cols = cols;
    m_rows = rows;

    auto resizeRows = [&](std::vector<CellRow> &grid, int targetRows) {
        std::vector<CellRow> next;
        next.reserve(static_cast<size_t>(targetRows));
        for (int r = 0; r < targetRows; ++r) {
            if (r < static_cast<int>(grid.size())) {
                CellRow row = grid[static_cast<size_t>(r)];
                row.resize(static_cast<size_t>(cols), blankCell(false));
                for (Cell &cell : row) {
                    if (cell.cont && (cell.text.isEmpty() || cell.text == QStringLiteral(" ")))
                        cell = blankCell(false);
                }
                next.push_back(std::move(row));
            } else {
                next.push_back(blankRow());
            }
        }
        grid.swap(next);
    };

    resizeRows(m_screen, rows);
    if (m_altActive)
        resizeRows(m_mainBackup, rows);
    for (CellRow &row : m_scrollback)
        row.resize(static_cast<size_t>(cols), blankCell(false));

    m_row = clampInt(m_row, 0, rows - 1);
    m_col = clampInt(m_col, 0, cols - 1);
    m_scrollTop = 0;
    m_scrollBottom = rows - 1;
    m_wrapPending = false;
    m_scrollOffset = qMin(m_scrollOffset, static_cast<int>(m_scrollback.size()));
    (void)oldCols;
    (void)oldRows;
}

void TerminalEmulator::feed(const QByteArray &data)
{
    for (const unsigned char b : data) {
        if (m_utf8Remaining > 0) {
            if ((b & 0xC0) == 0x80) {
                m_utf8Cp = (m_utf8Cp << 6) | (b & 0x3F);
                if (--m_utf8Remaining == 0)
                    processCp(m_utf8Cp);
                continue;
            }
            m_utf8Remaining = 0;
            processCp(0xFFFD);
        }
        if (b < 0x80) {
            processCp(b);
            continue;
        }
        if ((b & 0xE0) == 0xC0) {
            m_utf8Cp = b & 0x1F;
            m_utf8Remaining = 1;
        } else if ((b & 0xF0) == 0xE0) {
            m_utf8Cp = b & 0x0F;
            m_utf8Remaining = 2;
        } else if ((b & 0xF8) == 0xF0) {
            m_utf8Cp = b & 0x07;
            m_utf8Remaining = 3;
        } else {
            processCp(0xFFFD);
        }
    }
}

void TerminalEmulator::respond(const QByteArray &bytes) const
{
    if (m_responder)
        m_responder(bytes);
}

void TerminalEmulator::processGround(quint32 cp)
{
    switch (cp) {
    case 0x07: // BEL
        return;
    case 0x08: // BS
        if (m_col > 0)
            --m_col;
        m_wrapPending = false;
        return;
    case 0x09: { // HT
        const int stops = (m_col / 8 + 1) * 8;
        m_col = clampInt(stops, 0, m_cols - 1);
        m_wrapPending = false;
        return;
    }
    case 0x0A: // LF
    case 0x0B: // VT
    case 0x0C: // FF
        lineFeed();
        m_wrapPending = false;
        return;
    case 0x0D: // CR
        m_col = 0;
        m_wrapPending = false;
        return;
    case 0x1B:
        m_state = State::Escape;
        return;
    default:
        break;
    }
    if (cp < 0x20 || cp == 0x7F)
        return;
    putChar(cp);
}

void TerminalEmulator::processCp(quint32 cp)
{
    switch (m_state) {
    case State::Ground:
        processGround(cp);
        return;
    case State::Escape:
        if (cp == '[') {
            m_state = State::Csi;
            m_paramBuf.clear();
        } else if (cp == ']') {
            m_state = State::Osc;
            m_oscBuf.clear();
        } else if (cp == 'P') {
            m_state = State::Dcs;
        } else if (cp == '(' || cp == ')' || cp == '*' || cp == '+' || cp == '#') {
            m_state = State::Charset;
        } else if (cp == '7') {
            saveCursor();
            m_state = State::Ground;
        } else if (cp == '8') {
            restoreCursor();
            m_state = State::Ground;
        } else if (cp == 'D') {
            lineFeed();
            m_state = State::Ground;
        } else if (cp == 'E') {
            m_col = 0;
            lineFeed();
            m_state = State::Ground;
        } else if (cp == 'M') {
            reverseIndex();
            m_state = State::Ground;
        } else if (cp == 'c') {
            reset();
        } else if (cp == '\\') {
            m_state = State::Ground;
        } else if (cp >= 0x20 && cp <= 0x2F) {
            m_state = State::EscapeIntermediate;
        } else {
            m_state = State::Ground;
        }
        return;
    case State::EscapeIntermediate:
        if (cp >= 0x30 && cp <= 0x7E)
            m_state = State::Ground;
        return;
    case State::Csi:
        if (cp >= 0x40 && cp <= 0x7E) {
            if (m_paramBuf.size() < 256)
                m_paramBuf.append(QChar(static_cast<ushort>(cp)));
            executeCsi();
            m_state = State::Ground;
        } else if (cp >= 0x20 && cp <= 0x3F) {
            if (m_paramBuf.size() < 256)
                m_paramBuf.append(QChar(static_cast<ushort>(cp)));
        } else {
            m_state = State::Ground;
        }
        return;
    case State::Osc:
        if (cp == 0x07) {
            finishOsc();
        } else if (cp == 0x1B) {
            m_state = State::OscEsc;
        } else if (m_oscBuf.size() < 4096) {
            m_oscBuf.append(QString::fromUcs4(&cp, 1));
        }
        return;
    case State::OscEsc:
        if (cp == '\\')
            finishOsc();
        else {
            m_oscBuf.clear();
            m_state = State::Ground;
        }
        return;
    case State::Dcs:
        if (cp == 0x1B)
            m_state = State::DcsEsc;
        return;
    case State::DcsEsc:
        if (cp == '\\')
            m_state = State::Ground;
        else if (cp != 0x1B)
            m_state = State::Dcs;
        return;
    case State::Charset:
        m_state = State::Ground;
        return;
    }
}

void TerminalEmulator::finishOsc()
{
    const int semi = m_oscBuf.indexOf(QLatin1Char(';'));
    const int code = semi >= 0 ? m_oscBuf.left(semi).toInt() : -1;
    if ((code == 0 || code == 2) && semi >= 0)
        m_title = m_oscBuf.mid(semi + 1);
    m_oscBuf.clear();
    m_state = State::Ground;
}

void TerminalEmulator::putChar(quint32 cp)
{
    if (cp == 0)
        return;
    if (m_wrapPending) {
        if (m_autowrap) {
            m_col = 0;
            lineFeed();
        }
        m_wrapPending = false;
    }
    const bool wide = isWideCodepoint(cp);
    const int width = wide ? 2 : 1;
    if (wide && m_cols < 2)
        return;
    if (wide && m_col >= m_cols - 1) {
        if (m_autowrap) {
            m_col = 0;
            lineFeed();
        } else {
            m_col = m_cols - 2;
        }
    }
    if (m_col >= m_cols) {
        if (m_autowrap) {
            m_col = 0;
            lineFeed();
        } else {
            m_col = m_cols - 1;
        }
    }
    if (m_insertMode) {
        const int shift = width;
        CellRow &line = m_screen[static_cast<size_t>(m_row)];
        for (int c = m_cols - 1; c >= m_col + shift; --c)
            line[static_cast<size_t>(c)] = line[static_cast<size_t>(c - shift)];
        for (int c = m_col; c < qMin(m_cols, m_col + shift); ++c)
            line[static_cast<size_t>(c)] = blankCell(false);
    }
    CellRow &line = m_screen[static_cast<size_t>(m_row)];
    Cell cell = m_pen;
    cell.text = QString::fromUcs4(&cp, 1);
    cell.wide = wide;
    cell.cont = false;
    if (m_col >= 0 && m_col < m_cols)
        line[static_cast<size_t>(m_col)] = cell;
    // Clear any leftover continuation cell we are overwriting.
    if (m_col > 0 && line[static_cast<size_t>(m_col - 1)].wide
        && !line[static_cast<size_t>(m_col - 1)].cont) {
        line[static_cast<size_t>(m_col - 1)].wide = false;
        line[static_cast<size_t>(m_col - 1)] = blankCell(false);
    }
    if (wide) {
        if (m_col + 1 < m_cols) {
            Cell cont = cell;
            cont.text = QStringLiteral(" ");
            cont.wide = false;
            cont.cont = true;
            line[static_cast<size_t>(m_col + 1)] = cont;
        }
    } else if (m_col + 1 < m_cols
               && line[static_cast<size_t>(m_col + 1)].cont) {
        line[static_cast<size_t>(m_col + 1)] = blankCell(false);
    }
    m_col += width;
    if (m_col >= m_cols) {
        m_col = m_cols - 1;
        if (m_autowrap)
            m_wrapPending = true;
    }
    m_lastCp = static_cast<int>(cp);
}

void TerminalEmulator::lineFeed()
{
    if (m_row == m_scrollBottom) {
        scrollUp(1);
    } else if (m_row < m_rows - 1) {
        ++m_row;
    }
    if (m_row > m_scrollBottom)
        m_row = m_scrollBottom;
}

void TerminalEmulator::reverseIndex()
{
    if (m_row == m_scrollTop) {
        scrollDown(1);
    } else if (m_row > 0) {
        --m_row;
    }
}

void TerminalEmulator::scrollUp(int lines)
{
    if (lines <= 0)
        return;
    const int top = clampInt(m_scrollTop, 0, m_rows - 1);
    const int bottom = clampInt(m_scrollBottom, top, m_rows - 1);
    for (int n = 0; n < lines; ++n) {
        if (top == 0 && !m_altActive) {
            if (!m_screen.empty()) {
                m_scrollback.push_back(m_screen[0]);
                if (m_scrollback.size() > static_cast<size_t>(kMaxScrollback))
                    m_scrollback.erase(m_scrollback.begin());
            }
            if (m_scrollOffset > 0) {
                ++m_scrollOffset;
                m_scrollOffset = qMin(m_scrollOffset, static_cast<int>(m_scrollback.size()));
            }
        }
        for (int r = top; r < bottom; ++r)
            m_screen[static_cast<size_t>(r)] = std::move(m_screen[static_cast<size_t>(r + 1)]);
        CellRow blank = blankRow();
        clearRow(blank, 0, m_cols - 1, true);
        m_screen[static_cast<size_t>(bottom)] = std::move(blank);
    }
}

void TerminalEmulator::scrollDown(int lines)
{
    if (lines <= 0)
        return;
    const int top = clampInt(m_scrollTop, 0, m_rows - 1);
    const int bottom = clampInt(m_scrollBottom, top, m_rows - 1);
    for (int n = 0; n < lines; ++n) {
        for (int r = bottom; r > top; --r)
            m_screen[static_cast<size_t>(r)] = std::move(m_screen[static_cast<size_t>(r - 1)]);
        CellRow blank = blankRow();
        clearRow(blank, 0, m_cols - 1, true);
        m_screen[static_cast<size_t>(top)] = std::move(blank);
    }
}

void TerminalEmulator::saveCursor()
{
    m_savedRow = m_row;
    m_savedCol = m_col;
    m_savedPen = m_pen;
    m_savedWrap = m_wrapPending;
}

void TerminalEmulator::restoreCursor()
{
    m_row = clampInt(m_savedRow, 0, m_rows - 1);
    m_col = clampInt(m_savedCol, 0, m_cols - 1);
    m_pen = m_savedPen;
    m_wrapPending = m_savedWrap;
}

void TerminalEmulator::setAltScreen(bool enable)
{
    if (enable == m_altActive)
        return;
    if (enable) {
        m_mainBackup = std::move(m_screen);
        m_altActive = true;
        m_screen = std::vector<CellRow>();
        m_screen.reserve(static_cast<size_t>(m_rows));
        for (int r = 0; r < m_rows; ++r)
            m_screen.push_back(blankRow());
        m_row = 0;
        m_col = 0;
        m_scrollTop = 0;
        m_scrollBottom = m_rows - 1;
        m_scrollOffset = 0;
        m_wrapPending = false;
    } else {
        m_altActive = false;
        if (static_cast<int>(m_mainBackup.size()) == m_rows)
            m_screen = std::move(m_mainBackup);
        else {
            m_screen.clear();
            for (int r = 0; r < m_rows; ++r)
                m_screen.push_back(blankRow());
        }
        m_mainBackup.clear();
        m_row = clampInt(m_row, 0, m_rows - 1);
        m_col = clampInt(m_col, 0, m_cols - 1);
        m_scrollTop = 0;
        m_scrollBottom = m_rows - 1;
        m_wrapPending = false;
    }
}

void TerminalEmulator::eraseDisplay(int mode)
{
    if (mode == 0) {
        clearRow(m_screen[static_cast<size_t>(m_row)], m_col, m_cols - 1, true);
        for (int r = m_row + 1; r < m_rows; ++r)
            clearRow(m_screen[static_cast<size_t>(r)], 0, m_cols - 1, true);
    } else if (mode == 1) {
        for (int r = 0; r < m_row; ++r)
            clearRow(m_screen[static_cast<size_t>(r)], 0, m_cols - 1, true);
        clearRow(m_screen[static_cast<size_t>(m_row)], 0, m_col, true);
    } else if (mode == 2 || mode == 3) {
        for (int r = 0; r < m_rows; ++r)
            clearRow(m_screen[static_cast<size_t>(r)], 0, m_cols - 1, true);
        if (mode == 3) {
            m_scrollback.clear();
            m_scrollOffset = 0;
        }
    }
}

void TerminalEmulator::eraseLine(int mode)
{
    CellRow &line = m_screen[static_cast<size_t>(m_row)];
    if (mode == 0)
        clearRow(line, m_col, m_cols - 1, true);
    else if (mode == 1)
        clearRow(line, 0, m_col, true);
    else if (mode == 2)
        clearRow(line, 0, m_cols - 1, true);
}

void TerminalEmulator::insertLines(int count)
{
    if (m_row < m_scrollTop || m_row > m_scrollBottom)
        return;
    count = qMax(0, count);
    for (int n = 0; n < count; ++n) {
        for (int r = m_scrollBottom; r > m_row; --r)
            m_screen[static_cast<size_t>(r)] = std::move(m_screen[static_cast<size_t>(r - 1)]);
        CellRow blank = blankRow();
        clearRow(blank, 0, m_cols - 1, true);
        m_screen[static_cast<size_t>(m_row)] = std::move(blank);
    }
}

void TerminalEmulator::deleteLines(int count)
{
    if (m_row < m_scrollTop || m_row > m_scrollBottom)
        return;
    count = qMax(0, count);
    for (int n = 0; n < count; ++n) {
        for (int r = m_row; r < m_scrollBottom; ++r)
            m_screen[static_cast<size_t>(r)] = std::move(m_screen[static_cast<size_t>(r + 1)]);
        CellRow blank = blankRow();
        clearRow(blank, 0, m_cols - 1, true);
        m_screen[static_cast<size_t>(m_scrollBottom)] = std::move(blank);
    }
}

void TerminalEmulator::insertChars(int count)
{
    count = qMax(0, count);
    if (count == 0 || m_col >= m_cols)
        return;
    CellRow &line = m_screen[static_cast<size_t>(m_row)];
    count = qMin(count, m_cols - m_col);
    for (int c = m_cols - 1; c >= m_col + count; --c)
        line[static_cast<size_t>(c)] = line[static_cast<size_t>(c - count)];
    for (int c = m_col; c < m_col + count; ++c)
        line[static_cast<size_t>(c)] = blankCell(false);
}

void TerminalEmulator::deleteChars(int count)
{
    count = qMax(0, count);
    if (count == 0 || m_col >= m_cols)
        return;
    CellRow &line = m_screen[static_cast<size_t>(m_row)];
    count = qMin(count, m_cols - m_col);
    for (int c = m_col; c < m_cols - count; ++c)
        line[static_cast<size_t>(c)] = line[static_cast<size_t>(c + count)];
    for (int c = m_cols - count; c < m_cols; ++c)
        line[static_cast<size_t>(c)] = blankCell(false);
}

void TerminalEmulator::eraseChars(int count)
{
    count = qMax(0, count);
    if (count == 0 || m_col >= m_cols)
        return;
    CellRow &line = m_screen[static_cast<size_t>(m_row)];
    clearRow(line, m_col, qMin(m_cols - 1, m_col + count - 1), true);
}

void TerminalEmulator::applySgr(const QVector<int> &params)
{
    if (params.isEmpty()) {
        m_pen = Cell();
        return;
    }
    for (int i = 0; i < params.size(); ++i) {
        const int p = params.at(i);
        if (p == 0) {
            m_pen = Cell();
        } else if (p == 1) {
            m_pen.bold = true;
        } else if (p == 2) {
            m_pen.dim = true;
        } else if (p == 3) {
            m_pen.italic = true;
        } else if (p == 4) {
            m_pen.underline = true;
        } else if (p == 7) {
            m_pen.inverse = true;
        } else if (p == 22) {
            m_pen.bold = false;
            m_pen.dim = false;
        } else if (p == 23) {
            m_pen.italic = false;
        } else if (p == 24) {
            m_pen.underline = false;
        } else if (p == 27) {
            m_pen.inverse = false;
        } else if (p >= 30 && p <= 37) {
            m_pen.fg.type = Color::Indexed;
            m_pen.fg.index = p - 30;
        } else if (p == 39) {
            m_pen.fg = Color();
        } else if (p >= 40 && p <= 47) {
            m_pen.bg.type = Color::Indexed;
            m_pen.bg.index = p - 40;
        } else if (p == 49) {
            m_pen.bg = Color();
        } else if (p >= 90 && p <= 97) {
            m_pen.fg.type = Color::Indexed;
            m_pen.fg.index = p - 90 + 8;
        } else if (p >= 100 && p <= 107) {
            m_pen.bg.type = Color::Indexed;
            m_pen.bg.index = p - 100 + 8;
        } else if (p == 38 || p == 48) {
            Color c;
            if (i + 1 < params.size()) {
                const int mode = params.at(i + 1);
                if (mode == 5 && i + 2 < params.size()) {
                    c.type = Color::Indexed;
                    c.index = clampInt(params.at(i + 2), 0, 255);
                    i += 2;
                } else if (mode == 2 && i + 4 < params.size()) {
                    c.type = Color::Rgb;
                    c.rgb = qRgb(clampInt(params.at(i + 2), 0, 255),
                                 clampInt(params.at(i + 3), 0, 255),
                                 clampInt(params.at(i + 4), 0, 255));
                    i += 4;
                }
            }
            if (p == 38)
                m_pen.fg = c;
            else
                m_pen.bg = c;
        }
    }
}

void TerminalEmulator::executeCsi()
{
    // Find the final character: last char in 0x40..0x7E.
    int finalIndex = -1;
    for (int i = m_paramBuf.size() - 1; i >= 0; --i) {
        const ushort u = m_paramBuf.at(i).unicode();
        if (u >= 0x40 && u <= 0x7E) {
            finalIndex = i;
            break;
        }
    }
    const ushort finalCode = finalIndex >= 0 ? m_paramBuf.at(finalIndex).unicode() : 0;
    QString body = finalIndex >= 0 ? m_paramBuf.left(finalIndex) : QString();
    QString pfx;
    if (!body.isEmpty()) {
        const ushort u = body.at(0).unicode();
        if (u >= 0x3C && u <= 0x3F) {
            pfx = body.left(1);
            body.remove(0, 1);
        }
    }
    // Intermediates before final (e.g. ESC[0 q): drop chars 0x20..0x2F.
    for (int i = body.size() - 1; i >= 0; --i) {
        const ushort u = body.at(i).unicode();
        if (u >= 0x20 && u <= 0x2F)
            body.remove(i, 1);
    }
    body.replace(QLatin1Char(':'), QLatin1Char(';'));
    QVector<int> params = parseParams(body, 0);

    auto single = [&](int def) -> int {
        if (params.isEmpty())
            return def;
        const int v = params.at(0);
        return v == 0 ? def : v;
    };

    switch (finalCode) {
    case 'A': // CUU
        m_row = clampInt(m_row - single(1), 0, m_rows - 1);
        m_wrapPending = false;
        break;
    case 'B': // CUD
        m_row = clampInt(m_row + single(1), 0, m_rows - 1);
        m_wrapPending = false;
        break;
    case 'C': // CUF
        m_col = clampInt(m_col + single(1), 0, m_cols - 1);
        m_wrapPending = false;
        break;
    case 'D': // CUB
        m_col = clampInt(m_col - single(1), 0, m_cols - 1);
        m_wrapPending = false;
        break;
    case 'E': // CNL
        m_row = clampInt(m_row + single(1), 0, m_rows - 1);
        m_col = 0;
        m_wrapPending = false;
        break;
    case 'F': // CPL
        m_row = clampInt(m_row - single(1), 0, m_rows - 1);
        m_col = 0;
        m_wrapPending = false;
        break;
    case 'G': // CHA
        m_col = clampInt(single(1) - 1, 0, m_cols - 1);
        m_wrapPending = false;
        break;
    case 'H':
    case 'f': // CUP
        m_row = clampInt(paramAt(params, 0, 1) - 1, 0, m_rows - 1);
        m_col = clampInt(paramAt(params, 1, 1) - 1, 0, m_cols - 1);
        m_wrapPending = false;
        break;
    case 'J':
        eraseDisplay(params.isEmpty() ? 0 : params.at(0));
        break;
    case 'K':
        eraseLine(params.isEmpty() ? 0 : params.at(0));
        break;
    case 'L':
        insertLines(single(1));
        break;
    case 'M':
        deleteLines(single(1));
        break;
    case '@':
        insertChars(single(1));
        break;
    case 'P':
        deleteChars(single(1));
        break;
    case 'X':
        eraseChars(single(1));
        break;
    case 'S':
        scrollUp(single(1));
        break;
    case 'T':
        scrollDown(single(1));
        break;
    case 'd':
        m_row = clampInt(single(1) - 1, 0, m_rows - 1);
        m_wrapPending = false;
        break;
    case 'e':
        m_row = clampInt(m_row + single(1), 0, m_rows - 1);
        m_wrapPending = false;
        break;
    case 'a':
        m_col = clampInt(m_col + single(1), 0, m_cols - 1);
        m_wrapPending = false;
        break;
    case 'b': { // REP
        if (m_lastCp <= 0)
            break;
        const int count = qMin(single(1), m_cols * m_rows);
        const quint32 cp = static_cast<quint32>(m_lastCp);
        for (int i = 0; i < count; ++i)
            putChar(cp);
        break;
    }
    case 'I': { // CHT
        const int n = single(1);
        for (int i = 0; i < n; ++i)
            m_col = clampInt((m_col / 8 + 1) * 8, 0, m_cols - 1);
        break;
    }
    case 'Z': { // CBT
        const int n = single(1);
        for (int i = 0; i < n; ++i)
            m_col = clampInt(((m_col - 1) / 8) * 8, 0, m_cols - 1);
        break;
    }
    case 'm':
        applySgr(params);
        break;
    case 'n': {
        const int mode = params.isEmpty() ? 0 : params.at(0);
        if (mode == 6) { // DSR cursor position
            const QByteArray pos = QByteArray::number(m_row + 1) + ';'
                + QByteArray::number(m_col + 1) + 'R';
            if (pfx == QStringLiteral("?"))
                respond("\x1b[?" + pos);
            else
                respond("\x1b[" + pos);
        } else if (mode == 5) {
            respond(pfx == QStringLiteral("?") ? "\x1b[?0n" : "\x1b[0n");
        }
        break;
    }
    case 'c': { // DA
        if (pfx == QStringLiteral(">"))
            respond("\x1b[>0;276;0c");
        else
            respond("\x1b[?1;2c");
        break;
    }
    case 'r': { // DECSTBM
        const int top = qMax(1, paramAt(params, 0, 1)) - 1;
        const int bottom = (params.size() >= 2 && params.at(1) > 0 ? params.at(1) : m_rows) - 1;
        if (top < bottom && top >= 0 && bottom < m_rows) {
            m_scrollTop = top;
            m_scrollBottom = bottom;
        } else {
            m_scrollTop = 0;
            m_scrollBottom = m_rows - 1;
        }
        m_row = m_scrollTop;
        m_col = 0;
        m_wrapPending = false;
        break;
    }
    case 's':
        saveCursor();
        break;
    case 'u':
        restoreCursor();
        break;
    case 'h':
    case 'l': {
        const bool enable = finalCode == 'h';
        const bool priv = pfx == QStringLiteral("?");
        for (int i = 0; i < params.size(); ++i) {
            int mode = params.at(i);
            if (mode == 0)
                continue;
            if (priv) {
                if (mode == 25) {
                    m_cursorVisible = enable;
                } else if (mode == 1) {
                    m_appCursorKeys = enable;
                } else if (mode == 2004) {
                    m_bracketedPaste = enable;
                } else if (mode == 7) {
                    m_autowrap = enable;
                } else if (mode == 1048) {
                    if (enable)
                        saveCursor();
                    else
                        restoreCursor();
                } else if (mode == 1049) {
                    if (enable) {
                        saveCursor();
                        setAltScreen(true);
                    } else {
                        setAltScreen(false);
                        restoreCursor();
                    }
                } else if (mode == 47 || mode == 1047) {
                    setAltScreen(enable);
                }
            } else if (mode == 4) {
                m_insertMode = enable;
            }
        }
        break;
    }
    case 'p': // soft reset / mode query
        if (pfx == QStringLiteral("!"))
            reset();
        break;
    case 'g':
    case 'q':
    case 't':
        break;
    default:
        break;
    }
}

void TerminalEmulator::scrollBy(int delta)
{
    if (delta == 0)
        return;
    // Positive delta scrolls up into history.
    m_scrollOffset = clampInt(m_scrollOffset + delta, 0,
                              static_cast<int>(m_scrollback.size()));
}

const TerminalEmulator::CellRow &TerminalEmulator::displayRow(int viewRow) const
{
    if (viewRow < 0 || viewRow >= m_rows)
        return emptyRowForIndex(0);
    if (m_scrollOffset > 0) {
        const int historyCount = static_cast<int>(m_scrollback.size());
        const int start = historyCount - m_scrollOffset;
        const int idx = start + viewRow;
        if (idx >= 0 && idx < historyCount)
            return m_scrollback[static_cast<size_t>(idx)];
        const int screenRow = viewRow - m_scrollOffset;
        if (screenRow >= 0 && screenRow < static_cast<int>(m_screen.size()))
            return m_screen[static_cast<size_t>(screenRow)];
        return emptyRowForIndex(viewRow);
    }
    if (viewRow < static_cast<int>(m_screen.size()))
        return m_screen[static_cast<size_t>(viewRow)];
    return emptyRowForIndex(viewRow);
}

const TerminalEmulator::CellRow &TerminalEmulator::emptyRowForIndex(int) const
{
    if (m_emptyRow.size() != static_cast<size_t>(qMax(1, m_cols))) {
        m_emptyRow.assign(static_cast<size_t>(qMax(1, m_cols)), blankCell(false));
    }
    return m_emptyRow;
}

QStringList TerminalEmulator::lines() const
{
    QStringList out;
    out.reserve(m_rows);
    for (int r = 0; r < m_rows; ++r) {
        QString line;
        const CellRow &row = displayRow(r);
        for (int c = 0; c < m_cols; ++c) {
            if (c < static_cast<int>(row.size())) {
                const Cell &cell = row[static_cast<size_t>(c)];
                if (cell.cont)
                    continue;
                line.append(cell.text);
            } else {
                line.append(QLatin1Char(' '));
            }
        }
        while (line.endsWith(QLatin1Char(' ')))
            line.chop(1);
        out.append(line);
    }
    return out;
}

QString TerminalEmulator::screenText() const
{
    return lines().join(QLatin1Char('\n'));
}
