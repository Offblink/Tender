#pragma once

#include <QByteArray>
#include <QRgb>
#include <QString>
#include <QStringList>

#include <functional>
#include <vector>

/// Pure VT100/ANSI terminal screen model used by the embedded ConPTY terminal.
/// No Windows or GUI dependencies: feed() bytes, read the grid / lines / cursor
/// and render through TerminalService.
class TerminalEmulator
{
public:
    struct Color {
        enum Type { Default = 0, Indexed = 1, Rgb = 2 };
        Type type = Default;
        int index = 0;
        QRgb rgb = 0;

        bool operator==(const Color &o) const
        {
            return type == o.type && index == o.index && rgb == o.rgb;
        }
        bool operator!=(const Color &o) const { return !(*this == o); }
    };

    struct Cell {
        QString text; // " " for blank cells, full codepoint string for glyphs
        bool cont = false; // right half of a wide glyph
        bool wide = false; // left half of a wide glyph
        Color fg;
        Color bg;
        bool bold = false;
        bool dim = false;
        bool italic = false;
        bool underline = false;
        bool inverse = false;
    };

    using CellRow = std::vector<Cell>;

    TerminalEmulator(int cols = 80, int rows = 24);

    void setResponder(std::function<void(const QByteArray &)> responder)
    {
        m_responder = std::move(responder);
    }

    void feed(const QByteArray &data);
    void resize(int cols, int rows);
    void reset();

    int cols() const { return m_cols; }
    int rows() const { return m_rows; }
    int cursorRow() const { return m_row; }
    int cursorCol() const { return m_col; }
    bool cursorVisible() const { return m_cursorVisible && m_scrollOffset == 0; }
    QString title() const { return m_title; }
    bool appCursorKeys() const { return m_appCursorKeys; }
    bool bracketedPaste() const { return m_bracketedPaste; }

    /// Visible screen rows joined by '\n' (trailing blanks trimmed).
    QStringList lines() const;
    QString screenText() const;

    /// Row of the currently visible viewport (0..rows-1), applying scrollback.
    const CellRow &displayRow(int viewRow) const;
    const CellRow &emptyRowForIndex(int viewRow) const;

    int scrollbackCount() const { return static_cast<int>(m_scrollback.size()); }
    int scrollOffset() const { return m_scrollOffset; }
    void scrollBy(int delta);

    static bool isWideCodepoint(quint32 cp);

private:
    enum class State {
        Ground,
        Escape,
        EscapeIntermediate,
        Csi,
        Osc,
        OscEsc,
        Dcs,
        DcsEsc,
        Charset,
    };

    Cell blankCell(bool erase = false) const;
    CellRow blankRow() const;
    void clearRow(CellRow &row, int from, int to, bool erase);

    void processCp(quint32 cp);
    void processGround(quint32 cp);
    void executeCsi();
    void finishOsc();
    void respond(const QByteArray &bytes) const;

    void putChar(quint32 cp);
    void lineFeed();
    void reverseIndex();
    void scrollUp(int lines);
    void scrollDown(int lines);
    void saveCursor();
    void restoreCursor();
    void setAltScreen(bool enable);
    void eraseDisplay(int mode);
    void eraseLine(int mode);
    void insertLines(int count);
    void deleteLines(int count);
    void insertChars(int count);
    void deleteChars(int count);
    void eraseChars(int count);
    void applySgr(const QVector<int> &params);
    void resetState();

    int m_cols = 80;
    int m_rows = 24;
    std::vector<CellRow> m_screen;
    std::vector<CellRow> m_mainBackup;
    bool m_altActive = false;
    std::vector<CellRow> m_scrollback;
    static constexpr int kMaxScrollback = 1500;
    int m_scrollOffset = 0;

    int m_row = 0;
    int m_col = 0;
    bool m_wrapPending = false;
    int m_scrollTop = 0;
    int m_scrollBottom = 23;
    Cell m_pen;
    int m_lastCp = 0;

    bool m_cursorVisible = true;
    bool m_appCursorKeys = false;
    bool m_bracketedPaste = false;
    bool m_autowrap = true;
    bool m_insertMode = false;

    int m_savedRow = 0;
    int m_savedCol = 0;
    Cell m_savedPen;
    bool m_savedWrap = false;

    State m_state = State::Ground;
    QString m_paramBuf;
    QString m_oscBuf;
    QString m_title;

    quint32 m_utf8Cp = 0;
    int m_utf8Remaining = 0;

    std::function<void(const QByteArray &)> m_responder;
    mutable CellRow m_emptyRow;
};
