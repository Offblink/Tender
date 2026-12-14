#include <QtTest>

#include "core/SearchService.h"
#include "core/Settings.h"
#include "core/WindowFilter.h"
#include "shell/HotkeyState.h"

#include <QDir>
#include <QTemporaryDir>
#include <QVariantMap>

namespace {

QVariantMap makeApp(const QString &name, const QString &group)
{
    QVariantMap m;
    m.insert(QStringLiteral("appId"), QStringLiteral("id:") + name);
    m.insert(QStringLiteral("name"), name);
    m.insert(QStringLiteral("group"), group);
    m.insert(QStringLiteral("iconKey"), QStringLiteral("i1"));
    m.insert(QStringLiteral("kind"), QStringLiteral("lnk"));
    return m;
}

QVariantList namesOf(const QVariantList &apps)
{
    QVariantList out;
    for (const QVariant &v : apps)
        out.push_back(v.toMap().value(QStringLiteral("name")));
    return out;
}

} // namespace

class TestCore : public QObject
{
    Q_OBJECT

private slots:
    void settingsDefaultsAndPersistence();
    void searchRanking();
    void windowFilter();
    void hotkeyWinTap();
    void hotkeyWinComboForwards();
    void hotkeyWinCharms();
    void hotkeyWinTabEnabledAndDisabled();
    void hotkeyAltTab();
    void hotkeyAltComboForwards();
    void hotkeyDisabledPassThrough();
};

void TestCore::settingsDefaultsAndPersistence()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    qputenv("ELEVENTOEIGHT_CONFIG_DIR", dir.path().toUtf8());

    {
        Settings s;
        QCOMPARE(s.accent(), QStringLiteral("cobalt"));
        QCOMPARE(s.hotkeyStart(), QStringLiteral("win"));
        QCOMPARE(s.hotkeyCharms(), QStringLiteral("win+c"));
        QCOMPARE(s.taskbarMode(), QStringLiteral("native"));
        QCOMPARE(s.closeOnLaunch(), true);
        QCOMPARE(s.showAllApps(), true);
        QCOMPARE(s.switcherAltTab(), true);
        QCOMPARE(s.switcherWinTab(), true);
        QCOMPARE(s.switcherThumbnails(), true);
        QCOMPARE(s.autostart(), false);

        s.setAccent(QStringLiteral("teal"));
        s.setReducedMotion(true);
        s.setTaskbarMode(QStringLiteral("metro"));
        s.setTaskbarMode(QStringLiteral("bogus"));
        s.setHotkeyStart(QStringLiteral("off"));
        s.setSwitcherThumbnails(false);
    }
    {
        Settings s2;
        QCOMPARE(s2.accent(), QStringLiteral("teal"));
        QCOMPARE(s2.reducedMotion(), true);
        QCOMPARE(s2.taskbarMode(), QStringLiteral("native"));
        QCOMPARE(s2.hotkeyStart(), QStringLiteral("off"));
        QCOMPARE(s2.switcherThumbnails(), false);
    }
    qunsetenv("ELEVENTOEIGHT_CONFIG_DIR");
}

void TestCore::searchRanking()
{
    QVariantList apps{
        makeApp(QStringLiteral("Visual Studio Code"), QStringLiteral("开发")),
        makeApp(QStringLiteral("Codex"), QStringLiteral("开发")),
        makeApp(QStringLiteral("微信"), QStringLiteral("社交")),
        makeApp(QStringLiteral("计算器"), QStringLiteral("系统")),
    };

    QVERIFY(SearchService::search(apps, QStringLiteral("  ")).isEmpty());

    const QVariantList code = SearchService::search(apps, QStringLiteral("code"));
    QCOMPARE(namesOf(code), (QVariantList{QStringLiteral("Codex"), QStringLiteral("Visual Studio Code")}));

    const QVariantList wechat = SearchService::search(apps, QStringLiteral("微信"));
    QCOMPARE(wechat.size(), 1);
    QCOMPARE(wechat.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("微信"));

    const QVariantList group = SearchService::search(apps, QStringLiteral("开发"));
    QCOMPARE(group.size(), 2);

    QVERIFY(SearchService::search(apps, QStringLiteral("zzz")).isEmpty());

    QCOMPARE(SearchService::score(QStringLiteral("Calculator"), QStringLiteral("系统"), QStringLiteral("calc")), 0);
    QCOMPARE(SearchService::score(QStringLiteral("My Calculator"), QStringLiteral("系统"), QStringLiteral("calc")), 1);
    QCOMPARE(SearchService::score(QStringLiteral("Supercalculator"), QStringLiteral("系统"), QStringLiteral("calc")), 2);
    QCOMPARE(SearchService::score(QStringLiteral("Foo"), QStringLiteral("系统工具"), QStringLiteral("工具")), 3);
}

void TestCore::windowFilter()
{
    WindowCandidate base;
    base.className = QStringLiteral("Notepad");
    base.title = QStringLiteral("Untitled");
    base.visible = true;
    base.width = 800;
    base.height = 600;
    QVERIFY(isCandidateWindow(base));

    WindowCandidate w = base;
    w.visible = false;
    QVERIFY(!isCandidateWindow(w));
    w = base;
    w.cloaked = true;
    QVERIFY(!isCandidateWindow(w));
    w = base;
    w.title = QStringLiteral("   ");
    QVERIFY(!isCandidateWindow(w));
    w = base;
    w.width = 0;
    QVERIFY(!isCandidateWindow(w));
    w = base;
    w.toolWindow = true;
    QVERIFY(!isCandidateWindow(w));
    w.appWindow = true;
    QVERIFY(isCandidateWindow(w));
    w = base;
    w.hasOwner = true;
    QVERIFY(!isCandidateWindow(w));
    w.appWindow = true;
    QVERIFY(isCandidateWindow(w));
    w = base;
    w.className = QStringLiteral("Progman");
    QVERIFY(!isCandidateWindow(w));
    w = base;
    w.ownProcess = true;
    QVERIFY(!isCandidateWindow(w));
}

void TestCore::hotkeyWinTap()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);

    auto r = st.onKey(HotkeyState::KeyLWin, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.inject.isEmpty());

    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("start"));
    QVERIFY(r.inject.isEmpty());
}

void TestCore::hotkeyWinComboForwards()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);

    // Win+E -> synthesize Win down + E down, then up pairs.
    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(0x45, true, false); // E
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QCOMPARE(r.inject.size(), 2);
    QCOMPARE(r.inject[0].vk, HotkeyState::KeyLWin);
    QVERIFY(r.inject[0].down);
    QCOMPARE(r.inject[1].vk, 0x45);
    QVERIFY(r.inject[1].down);

    // Auto-repeat of E must not duplicate injection.
    r = st.onKey(0x45, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.inject.isEmpty());

    r = st.onKey(0x45, false, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.inject.size(), 1);
    QCOMPARE(r.inject[0].vk, 0x45);
    QVERIFY(!r.inject[0].down);

    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QCOMPARE(r.inject.size(), 1);
    QCOMPARE(r.inject[0].vk, HotkeyState::KeyLWin);
    QVERIFY(!r.inject[0].down);

    // Injected events pass straight through.
    r = st.onKey(HotkeyState::KeyLWin, true, true);
    QVERIFY(!r.swallow);
    QVERIFY(r.inject.isEmpty());
}

void TestCore::hotkeyWinCharms()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);

    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(HotkeyState::KeyC, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("charms"));
    QVERIFY(r.inject.isEmpty());

    r = st.onKey(HotkeyState::KeyC, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    r = st.onKey(HotkeyState::KeyC, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.inject.isEmpty());
}

void TestCore::hotkeyWinTabEnabledAndDisabled()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);

    QVERIFY(st.onKey(HotkeyState::KeyLWin, true, false).swallow);
    auto r = st.onKey(HotkeyState::KeyTab, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("winTabShow"));
    QVERIFY(r.inject.isEmpty());
    r = st.onKey(HotkeyState::KeyTab, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    // Second Tab while Win is held cycles the Win+Tab switcher.
    r = st.onKey(HotkeyState::KeyTab, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("winTabNext"));
    r = st.onKey(HotkeyState::KeyTab, false, false);
    QVERIFY(r.swallow);
    // Shift+Tab goes backward.
    QVERIFY(!st.onKey(HotkeyState::KeyLShift, true, false).swallow);
    r = st.onKey(HotkeyState::KeyTab, true, false);
    QCOMPARE(r.action, QStringLiteral("winTabPrev"));
    QVERIFY(st.onKey(HotkeyState::KeyTab, false, false).swallow);
    QVERIFY(!st.onKey(HotkeyState::KeyLShift, false, false).swallow);
    // Releasing Win commits the switcher.
    r = st.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("winTabCommit"));
    QVERIFY(r.inject.isEmpty());

    // Disabled: Win+Tab is forwarded as a native combo.
    HotkeyState st2;
    st2.setEnabled(true, true, false, true);
    QVERIFY(st2.onKey(HotkeyState::KeyLWin, true, false).swallow);
    r = st2.onKey(HotkeyState::KeyTab, true, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QCOMPARE(r.inject.size(), 2);
    QCOMPARE(r.inject[0].vk, HotkeyState::KeyLWin);
    QCOMPARE(r.inject[1].vk, HotkeyState::KeyTab);
    r = st2.onKey(HotkeyState::KeyTab, false, false);
    QCOMPARE(r.inject.size(), 1);
    QVERIFY(!r.inject[0].down);
    r = st2.onKey(HotkeyState::KeyLWin, false, false);
    QCOMPARE(r.inject.size(), 1);
    QCOMPARE(r.inject[0].vk, HotkeyState::KeyLWin);
}

void TestCore::hotkeyAltTab()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);

    // Alt down is swallowed; bare Alt tap injects nothing.
    QVERIFY(st.onKey(HotkeyState::KeyLMenu, true, false).swallow);

    auto r = st.onKey(HotkeyState::KeyTab, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("altTabShowFwd"));
    QVERIFY(r.inject.isEmpty());

    r = st.onKey(HotkeyState::KeyTab, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());

    r = st.onKey(HotkeyState::KeyTab, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("altTabNext"));

    // Shift+Tab -> backward
    r = st.onKey(HotkeyState::KeyLShift, true, false);
    QVERIFY(!r.swallow);
    r = st.onKey(HotkeyState::KeyTab, true, false);
    QCOMPARE(r.action, QStringLiteral("altTabPrev"));
    r = st.onKey(HotkeyState::KeyLShift, false, false);
    QVERIFY(!r.swallow);

    // Esc cancels
    r = st.onKey(HotkeyState::KeyEscape, true, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.action, QStringLiteral("altTabCancel"));
    r = st.onKey(HotkeyState::KeyEscape, false, false);
    QVERIFY(r.swallow);

    r = st.onKey(HotkeyState::KeyLMenu, false, false);
    QVERIFY(r.swallow);
    QVERIFY(r.action.isEmpty());
    QVERIFY(r.inject.isEmpty());

    // Backward start with Shift held.
    QVERIFY(!st.onKey(HotkeyState::KeyLShift, true, false).swallow);
    QVERIFY(st.onKey(HotkeyState::KeyLMenu, true, false).swallow);
    r = st.onKey(HotkeyState::KeyTab, true, false);
    QCOMPARE(r.action, QStringLiteral("altTabShowBack"));
    QVERIFY(st.onKey(HotkeyState::KeyTab, false, false).swallow);
    r = st.onKey(HotkeyState::KeyLMenu, false, false);
    QCOMPARE(r.action, QStringLiteral("altTabCommit"));
    QVERIFY(st.onKey(HotkeyState::KeyLShift, false, false).swallow == false);
}

void TestCore::hotkeyAltComboForwards()
{
    HotkeyState st;
    st.setEnabled(true, true, true, true);

    QVERIFY(st.onKey(HotkeyState::KeyLMenu, true, false).swallow);
    auto r = st.onKey(0x73, true, false); // F4
    QVERIFY(r.swallow);
    QCOMPARE(r.inject.size(), 2);
    QCOMPARE(r.inject[0].vk, HotkeyState::KeyLMenu);
    QVERIFY(r.inject[0].down);
    QCOMPARE(r.inject[1].vk, 0x73);
    QVERIFY(r.inject[1].down);

    r = st.onKey(0x73, false, false);
    QCOMPARE(r.inject.size(), 1);
    QVERIFY(!r.inject[0].down);

    r = st.onKey(HotkeyState::KeyLMenu, false, false);
    QVERIFY(r.swallow);
    QCOMPARE(r.inject.size(), 1);
    QCOMPARE(r.inject[0].vk, HotkeyState::KeyLMenu);
    QVERIFY(!r.inject[0].down);
    QVERIFY(r.action.isEmpty());
}

void TestCore::hotkeyDisabledPassThrough()
{
    HotkeyState st;
    st.setEnabled(true, true, true, false); // Alt+Tab hook disabled

    auto r = st.onKey(HotkeyState::KeyLMenu, true, false);
    QVERIFY(!r.swallow);
    QVERIFY(r.inject.isEmpty());
    r = st.onKey(HotkeyState::KeyTab, true, false);
    QVERIFY(!r.swallow);

    HotkeyState st2;
    st2.setEnabled(false, false, false, true); // all Win features disabled
    r = st2.onKey(HotkeyState::KeyLWin, true, false);
    QVERIFY(!r.swallow);
    r = st2.onKey(HotkeyState::KeyLWin, false, false);
    QVERIFY(!r.swallow);
}

QTEST_MAIN(TestCore)
#include "test_core.moc"
