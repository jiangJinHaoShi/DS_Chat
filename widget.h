#ifndef WIDGET_H
#define WIDGET_H

#include <QWidget>
#include <QString>
#include <QFont>
#include <QTextCharFormat>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QKeyEvent>

QT_BEGIN_NAMESPACE
namespace Ui {
class Widget;
}
QT_END_NAMESPACE

class Widget : public QWidget
{
    Q_OBJECT

public:
    explicit Widget(QWidget *parent = nullptr);
    ~Widget() override;

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;

private slots:
    void onPushButtonClicked();
    void onReplyFnished();
    void onReadyRead();
    void onSettingsClicked();

private:
    Ui::Widget *ui;
    QNetworkAccessManager *m_net;   // 长期复用，构造函数里 new 一次
    QJsonArray m_history;           // 完整聊天记录
    QString m_apiKey;
    QString m_pendingAnswer;
    QTextCharFormat m_msgFmt;       // AI 正文的显式格式，防止继承标签的绿色加粗
};
#endif // WIDGET_H
