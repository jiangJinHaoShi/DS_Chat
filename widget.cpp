#include "widget.h"
#include "ui_widget.h"
#include <QSettings>
#include "settingsdialog.h"

Widget::Widget(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::Widget)
{
    ui->setupUi(this);
    ui->InputEdit->installEventFilter(this);

    m_net = new QNetworkAccessManager(this);
    // m_apiKey = qEnvironmentVariable("DEEPSEEK_API_KEY");
    QSettings s("DSChat", "DS_Chat");
    m_apiKey = s.value("apikey").toString();                  // 第一级：界面保存的
    if (m_apiKey.isEmpty())
        m_apiKey = qEnvironmentVariable("DEEPSEEK_API_KEY");  // 第二级：开发者环境变量

    // AI 正文的显式字符格式（属性必须显式设置，"未设置"的属性在合并时不会覆盖标签样式）
    m_msgFmt.setForeground(QColor("#e6e9ec"));
    m_msgFmt.setFontWeight(QFont::Normal);
    m_msgFmt.setFontFamilies({"Microsoft YaHei UI"});
    m_msgFmt.setFontPointSize(10);

    // 初始化聊天历史：先放 system 消息
    QJsonObject sysMsg;
    sysMsg["role"] = "system";
    sysMsg["content"] = "You are a helpful assistant.";
    m_history.append(sysMsg);

    this->setStyleSheet(R"(
    Widget { background: #1b1d21; }

    QTextEdit#chatView {
        background: #222529;
        border: 1px solid #3a3e45;
        border-radius: 6px;
        padding: 8px;
        color: #e6e9ec;
        font: 10pt "Microsoft YaHei UI";
    }

    QTextEdit#InputEdit {
        background: #26292e;
        border: 1px solid #3a3e45;
        border-radius: 6px;
        padding: 6px 10px;
        color: #e6e9ec;
    }
    QTextEdit#InputEdit:focus {
        border: 1px solid #2ea467;      /* 输入框聚焦时绿色描边 */
    }

    QPushButton#pushButton {
        background: #2ea467;
        color: white;
        border: none;
        border-radius: 6px;
        padding: 8px 24px;
        font-weight: bold;
    }
    QPushButton#pushButton:hover  { background: #37b874; }   /* 悬停 */
    QPushButton#pushButton:pressed{ background: #268a56; }   /* 按下 */
    QPushButton#pushButton:disabled { background: #3a3e45; color: #7a7f86; }  /* 你防连发的禁用态也会自动匹配 */
    )");
    connect(ui->pushButton, &QPushButton::clicked, this, &Widget::onPushButtonClicked);
    connect(ui->btnSettings,&QPushButton::clicked, this, &Widget::onSettingsClicked);

    if (m_apiKey.isEmpty()){
        qDebug() << "警告: 未设置 DEEPSEEK_API_KEY 环境变量";
        onSettingsClicked();        //启动时 Key 为空就主动弹一次设置框（首次运行体验）。
    }
}

Widget::~Widget()
{
    delete ui;
}

void Widget::onPushButtonClicked()
{
    QString Inputtext = ui->InputEdit->toPlainText();    //获取输入框内的文本信息，赋值给Inputtext
    if(Inputtext.isEmpty()) return;

    if(m_apiKey.isEmpty()){
        onSettingsClicked();
        return;
    }

    QNetworkRequest request;            //请求声明
    request.setUrl(QUrl("https://api.deepseek.com/chat/completions"));
    request.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
    request.setRawHeader("Authorization",QByteArray("Bearer ") + m_apiKey.toUtf8());
    request.setRawHeader("Accept-Encoding", "identity");   //禁止压缩，防止流式数据换行符被传输层处理干扰
    request.setTransferTimeout(20000);                     //20秒无数据则中止并报错，不再无限卡住

    QJsonObject userMsg;
    userMsg["role"] = "user";
    userMsg["content"] = Inputtext;
    m_history.append(userMsg);

    QJsonObject body;

    body["messages"] = m_history;
    body["model"] = "deepseek-chat";
    body["max_tokens"] = 2048;
    body["stream"] = true;

    ui->chatView->append("<span style='color:#5ba8f5;font-weight:600'>你：</span>" + Inputtext.toHtmlEscaped()); //用户名着色显示，toHtmlEscaped防止输入内容被当作HTML解析
    ui->InputEdit->clear();                             //发送之后清空输入框消息

    m_pendingAnswer.clear();

    QNetworkReply *reply = m_net->post(request,QJsonDocument(body).toJson());

    connect(reply,&QNetworkReply::finished,this,&Widget::onReplyFnished);
    connect(reply, &QNetworkReply::readyRead, this, &Widget::onReadyRead);


    ui->InputEdit->setEnabled(false);
    ui->pushButton->setEnabled(false);   // 防连发

    // qDebug()<<"你发送了："<< Inputtext;                    //把输入信息打印在终端控制台上
    // qDebug() << ">>> 请求已发出, stream =" << body["stream"];
}


void Widget::onReplyFnished()
{

    auto *reply = qobject_cast<QNetworkReply*>(sender());
    // qDebug() << ">>> finished 触发, error =" << reply->error();

    if (reply->error() != QNetworkReply::NoError) {
        ui->chatView->append("❌ 错误: " + reply->errorString());
        // 回滚本次追加的用户消息，避免历史里出现没有回答的悬空提问（会诱发模型输出混乱）
        if (!m_history.isEmpty())
            m_history.removeAt(m_history.size() - 1);
    } else {
        // 把 AI 回复也追加到历史（否则下一轮 AI 就忘了自己说过啥）
        // 注意：回复为空时不追加，避免历史里出现空 assistant 消息导致模型输出混乱
        if (!m_pendingAnswer.isEmpty()) {
            QJsonObject aiMsg;
            aiMsg["role"] = "assistant";
            aiMsg["content"] = m_pendingAnswer;
            m_history.append(aiMsg);
        }
    }

    // 恢复输入
    ui->InputEdit->setEnabled(true);
    ui->pushButton->setEnabled(true);
    reply->deleteLater();
}


void Widget::onReadyRead()
{
    QNetworkReply *reply = qobject_cast<QNetworkReply*>(sender());

    // qDebug() << ">>> readyRead 触发, 缓冲字节:" << reply->bytesAvailable()
    //          << "canReadLine:" << reply->canReadLine()
    //          << "前150字节:" << reply->peek(150);

    while (reply->canReadLine()) {                  // ① 循环处理每一行
        QByteArray line = reply->readLine();        // 读一行（含换行符）
        // qDebug() << ">>> 原始行:" << line;
        line = line.trimmed();                      // 去掉空白和换行
        if (line.isEmpty()) continue;               // SSE 行间有空行，跳过

        if (!line.startsWith("data:")) continue;    // ② 只认 data: 开头的行

        QByteArray payload = line.mid(5).trimmed(); // ③ 去掉 "data:" 前缀
        if (payload == "[DONE]") continue;          // 结束标记，无内容

        // ④ 解析 JSON，取 delta.content（带错误报告）
        QJsonParseError parseErr;
        QJsonDocument doc = QJsonDocument::fromJson(payload, &parseErr);
        if (doc.isNull()) {
            qDebug() << "!!! JSON解析失败:" << parseErr.errorString() << "payload =" << payload;
            continue;
        }
        QJsonArray choices = doc.object()["choices"].toArray();
        if (choices.isEmpty()) {
            qDebug() << "!!! choices为空:" << payload;
            continue;
        }
        QJsonObject choice = choices.at(0).toObject();
        QString delta = choice["delta"].toObject()["content"].toString();

        if (delta.isEmpty()) continue;              // 有些块不带内容（如开头的 role 块）

        // ⑤ 显示到界面 + 累积
        if (m_pendingAnswer.isEmpty()) {
            ui->chatView->append("<span style='color:#43c783;font-weight:600'>AI：</span>"); //AI名着色
        }
        ui->chatView->moveCursor(QTextCursor::End);
        ui->chatView->setCurrentCharFormat(m_msgFmt);   //每次插入前显式设置正文格式，防止继承标签样式
        ui->chatView->insertPlainText(delta);           // 光标移到末尾，原样插入（不换行）
        m_pendingAnswer += delta;
    }
}

bool Widget::eventFilter(QObject *obj, QEvent *event)
{
    if(event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Return && obj == ui->InputEdit)
    {
        onPushButtonClicked();
        return true;
    }
    return QWidget::eventFilter(obj, event);
}

void Widget::onSettingsClicked()
{
    SettingsDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        m_apiKey = dlg.apiKey();                          // 更新内存
        if(m_apiKey.isEmpty())
        {
            qDebug()<<"输入API_KEY为空，不写入";
        }
        QSettings s("DSChat", "DS_Chat");                    // 持久化
        s.setValue("apikey", m_apiKey);
    }
}