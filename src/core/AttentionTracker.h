#pragma once

#include <QHash>
#include <QList>
#include <QSet>
#include <optional>

/// Taskbar attention state for a window button, driven by shell hook messages.
/// While an app flashes (FlashWindowEx), Windows alternates HSHELL_FLASH and
/// HSHELL_REDRAW. A short grace after the last toggle decides whether the flash
/// ended highlighted (lit) or returned to normal.
enum class AttentionState {
    None,
    Flashing,
    Highlighted,
};

class AttentionTracker
{
public:
    static constexpr qint64 kGraceMs = 1200;

    /// Shell reported HSHELL_FLASH for hwnd. Returns true when the visible state changed.
    bool onFlash(quintptr hwnd, qint64 now)
    {
        if (m_states.value(hwnd, AttentionState::None) == AttentionState::Highlighted) {
            m_active.insert(hwnd, Active{true, now});
            m_states.insert(hwnd, AttentionState::Flashing);
            return true;
        }
        auto it = m_active.find(hwnd);
        if (it != m_active.end()) {
            it->lastToggle = now;
            it->lit = true;
            return false;
        }
        m_active.insert(hwnd, Active{true, now});
        m_states.insert(hwnd, AttentionState::Flashing);
        return true;
    }

    /// Shell reported HSHELL_REDRAW for hwnd. Only meaningful while flashing;
    /// unrelated redraws (title/icon changes) are ignored.
    bool onRedraw(quintptr hwnd, qint64 now)
    {
        auto it = m_active.find(hwnd);
        if (it == m_active.end())
            return false;
        it->lastToggle = now;
        it->lit = false;
        return false;
    }

    bool activeFor(quintptr hwnd) const { return m_active.contains(hwnd); }

    /// Window became foreground or was destroyed: attention ends immediately.
    bool clear(quintptr hwnd)
    {
        m_active.remove(hwnd);
        return m_states.remove(hwnd);
    }

    /// Finalize flashes whose grace expired. Returns hwnds whose state changed.
    QList<quintptr> tick(qint64 now)
    {
        QList<quintptr> changed;
        for (auto it = m_active.begin(); it != m_active.end();) {
            if (it->lastToggle + kGraceMs > now) {
                ++it;
                continue;
            }
            const quintptr hwnd = it.key();
            const bool lit = it->lit;
            it = m_active.erase(it);
            const AttentionState next = lit ? AttentionState::Highlighted : AttentionState::None;
            if (m_states.value(hwnd, AttentionState::None) != next) {
                if (next == AttentionState::None)
                    m_states.remove(hwnd);
                else
                    m_states.insert(hwnd, next);
                changed.push_back(hwnd);
            }
        }
        return changed;
    }

    void prune(const QSet<quintptr> &alive)
    {
        for (auto it = m_active.begin(); it != m_active.end();) {
            if (!alive.contains(it.key()))
                it = m_active.erase(it);
            else
                ++it;
        }
        for (auto it = m_states.begin(); it != m_states.end();) {
            if (!alive.contains(it.key()))
                it = m_states.erase(it);
            else
                ++it;
        }
    }

    std::optional<qint64> nextDeadline() const
    {
        std::optional<qint64> best;
        for (const Active &a : m_active) {
            const qint64 deadline = a.lastToggle + kGraceMs;
            if (!best || deadline < *best)
                best = deadline;
        }
        return best;
    }

    AttentionState state(quintptr hwnd) const
    {
        return m_states.value(hwnd, AttentionState::None);
    }

private:
    struct Active {
        bool lit = true;
        qint64 lastToggle = 0;
    };

    QHash<quintptr, Active> m_active;
    QHash<quintptr, AttentionState> m_states;
};
