#pragma once

#include "core/Win32Util.h"

#include <QImage>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVector>

#include <QTimer>

class IconStore;
class Settings;

/// Tender clipboard history (Win+V takeover).
///
/// User-mode only: listens for WM_CLIPBOARDUPDATE on a hidden message window
/// (plus a cheap sequence-number poll fallback), records text / image / file
/// list entries, persists metadata in %APPDATA%\Tender\clipboard and serves
/// thumbnails/icons through the shared IconStore.
class ClipboardService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY itemsChanged)
    Q_PROPERTY(int count READ count NOTIFY itemsChanged)

public:
    ClipboardService(Settings *settings, IconStore *icons, QObject *parent = nullptr);
    ~ClipboardService() override;

    QVariantList items() const { return m_items; }
    int count() const { return m_items.size(); }

    void start();
    void stop();
    void setEnabled(bool enabled);
    bool enabled() const { return m_enabled; }

    /// Read the current clipboard into history. Returns the number of items
    /// added/moved (0 when skipped). Safe to call from probes without start().
    int captureCurrent(bool force = false);

    /// Rebuild any missing IconStore thumbnails for persisted entries.
    void prepareVisuals();

    /// Probe JSON snapshot (used by --clipboard-probe).
    QJsonObject probeJson() const;

    Q_INVOKABLE void removeItem(const QString &id);
    Q_INVOKABLE void clearAll();
    /// Put the entry back on the system clipboard. Returns false on failure.
    Q_INVOKABLE bool activateItem(const QString &id);

signals:
    void itemsChanged();

private:
    struct Item {
        QString id;
        QString kind; // "text" | "image" | "files"
        QString text;
        QStringList paths;
        QString imageFile; // relative to clipboard dir
        QString hash;
        int width = 0;
        int height = 0;
        qint64 timestamp = 0;
    };

    void onClipboardUpdate();
    void scheduleCapture();
    static LRESULT CALLBACK clipboardWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void load();
    void save() const;
    void deleteItemFiles(const Item &item);
    void ensureVisuals(const Item &item);
    QVariantMap itemToVariant(const Item &item) const;
    QJsonObject itemToJson(const Item &item) const;
    static bool itemFromJson(const QJsonObject &obj, Item *out);
    void addItem(Item item);
    QString clipboardDir() const;

    Settings *m_settings = nullptr;
    IconStore *m_icons = nullptr;
    QVector<Item> m_store;
    QVariantList m_items;
    bool m_enabled = false;
    bool m_listening = false;
    void *m_hwnd = nullptr;
    DWORD m_lastSeq = 0;
    QTimer m_pollTimer;
    QTimer m_captureTimer;
    int m_captureAttempts = 0;
    qint64 m_nextId = 0;
};
