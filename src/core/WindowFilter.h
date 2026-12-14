#pragma once

#include <QString>

struct WindowCandidate {
    QString className;
    QString title;
    bool visible = false;
    bool cloaked = false;
    bool toolWindow = false;
    bool appWindow = false;
    bool ownProcess = false;
    bool hasOwner = false;
    int width = 0;
    int height = 0;
};

/// Pure predicate: is this top-level window eligible for taskbar / Alt+Tab?
bool isCandidateWindow(const WindowCandidate &w);
