#pragma once

#include <QImage>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

#include <atomic>
#include <mutex>
#include <thread>

/// 本地 OCR（Windows.Media.Ocr）：工作线程识别，结果排队回 UI 线程。
/// result map: ok(bool), error(QString), language(QString), text(QString),
/// ms(qint64), lines: QVariantList of {text,x,y,w,h}（原始图像像素坐标）。
class OcrService : public QObject
{
    Q_OBJECT
public:
    explicit OcrService(QObject *parent = nullptr);
    ~OcrService() override;

    // 异步：在工作线程识别，完成后在本对象线程发 finished(result)。会先取消上一个任务。
    void recognize(const QImage &image, const QString &languagePreference = QStringLiteral("auto"));
    void cancel();
    bool busy() const;

    // 同步阻塞识别（任意线程可调；首次在线程上调用时初始化 MTA 公寓）。
    static QVariantMap recognizeSync(const QImage &image, const QString &languagePreference);
    static QVariantMap recognizeFile(const QString &imagePath, const QString &languagePreference);
    static QStringList availableLanguages();
    static int maxImageDimension();

    // 测试辅助：用 \n 连接非空行。
    static QString joinLines(const QVector<QString> &lines);

signals:
    void finished(const QVariantMap &result);

private:
    std::atomic<quint64> m_generation{0};
    std::atomic<bool> m_busy{false};
    std::thread m_thread;
    std::mutex m_mutex;
    QImage m_pendingImage;
    QString m_pendingLanguage;
};
