# DS_Chat — 基于 Qt 的 DeepSeek 流式 AI 聊天客户端

基于 **Qt Widgets + QtNetwork + QJson** 开发的桌面 AI 聊天客户端，接入 DeepSeek Chat API。
支持 **SSE 流式逐字输出**、**多轮上下文对话**、**回车发送**，内置 **API Key 设置界面与本地持久化**，并针对网络异常做了超时保护与历史记录回滚。

<!-- TODO: 录制运行 GIF 后替换下方引用
![演示](docs/demo.gif)
-->

[![Download](https://img.shields.io/badge/下载-v1.0-green)](https://github.com/jiangJinHaoShi/DS_Chat/releases/download/v1.0/DS_Chat_v1.0_win64.zip)

## 功能特性

- **流式输出**：SSE（Server-Sent Events）逐块接收、逐字渲染，非整段刷新
- **多轮上下文**：完整维护对话历史数组，每轮请求携带全部上下文
- **回车发送**：通过 `eventFilter` 拦截输入框按键，Enter 发送，体验对齐主流聊天软件
- **暗色主题**：QSS 定制整套界面，用户/AI 消息前缀着色区分
- **网络健壮性**：传输超时保护、失败回滚历史记录、防连发（请求期间禁用输入）
- **Key 配置界面**：设置对话框密文输入，QSettings 持久化，环境变量兜底；首次运行自动引导
- **中英文翻译**：基于 `qt_add_translations` 的多语言支持
- **一键打包**：CMake 部署脚本生成免安装可执行文件

## 技术架构

<!-- TODO: 用 draw.io 画一张架构框图，导出 PNG 放 docs/architecture.png
     建议画三层：UI 层 → 应用层（请求构造 / SSE 解析）→ 网络层 -->

```
┌─────────────────────────────────────────────┐
│ UI 层  QWidget + .ui                         │
│   chatView(输出) / InputEdit(输入) / 按钮    │
├─────────────────────────────────────────────┤
│ 应用层                                       │
│   请求构造: m_history → JSON body            │
│   流式解析: SSE data: 行 → delta.content     │
│   状态管理: m_history / m_pendingAnswer      │
├─────────────────────────────────────────────┤
│ 网络层  QNetworkAccessManager                │
│   POST stream=true → readyRead 逐行回调      │
└─────────────────────────────────────────────┘
          │ HTTPS (https://api.deepseek.com)
          ▼
      DeepSeek Chat API
```

## 核心实现

### 1. SSE 流式响应解析

`stream=true` 时服务器返回 SSE 格式（逐行 `data: {...}`），**不能**用 `readAll()` 一次性读取——数据是分批到达的。正确做法是在 `readyRead` 信号里用 `canReadLine()` 循环消费缓冲区：

```cpp
while (reply->canReadLine()) {              // 循环处理每一行
    QByteArray line = reply->readLine();
    line = line.trimmed();
    if (line.isEmpty()) continue;           // SSE 行间空行
    if (!line.startsWith("data:")) continue;
    QByteArray payload = line.mid(5).trimmed();
    if (payload == "[DONE]") continue;      // 流结束标记
    // 解析 JSON，取 choices[0].delta.content（流式字段是 delta 不是 message）
}
```

两个细节：
- 流式响应的增量文本在 `choices[0].delta.content`，与普通请求的 `message.content` 不同；
- `choices` 取 `at(0)` 前必须判空，空数组 `at(0)` 是未定义行为。

### 2. 流式插入与字符格式控制

AI 回复追加到 `QTextEdit` 时，先显式设置字符格式再插入，否则新文本会**继承前一行 HTML 标签的样式**（绿色加粗的"AI："前缀）。根因在于 `QTextCharFormat` 默认构造的属性全部处于"未设置"状态，而 `setCurrentCharFormat` 是合并语义——未设置的属性不会覆盖已有样式：

```cpp
// 构造函数中：显式设置全部属性，一个都不能省
m_msgFmt.setForeground(QColor("#e6e9ec"));
m_msgFmt.setFontWeight(QFont::Normal);
m_msgFmt.setFontFamilies({"Microsoft YaHei UI"});
m_msgFmt.setFontPointSize(10);

// 每次插入前：
ui->chatView->moveCursor(QTextCursor::End);
ui->chatView->setCurrentCharFormat(m_msgFmt);
ui->chatView->insertPlainText(delta);
```

### 3. 网络健壮性设计

- **传输超时**：`setTransferTimeout(20000)`，服务器偶发连接悬挂时 20 秒主动中止，不再无限等待；
- **禁用传输压缩**：`Accept-Encoding: identity`，避免压缩层对流式数据的换行边界做处理，干扰逐行解析；
- **失败回滚**：请求失败时移除本轮追加的 user 消息——历史里若残留"没有回答的悬空提问"，会污染下一轮上下文导致模型输出混乱；
- **空回复不入历史**：回复为空时不追加 assistant 消息，理由同上；
- **防连发**：请求期间禁用输入框和发送按钮，`finished` 后恢复。

### 4. 回车发送

在输入框上安装事件过滤器，拦截 `Key_Return` 直接触发发送：

```cpp
bool Widget::eventFilter(QObject *obj, QEvent *event) {
    if (event->type() == QEvent::KeyPress
        && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Return
        && obj == ui->InputEdit) {
        onPushButtonClicked();
        return true;    // 事件已消费
    }
    return QWidget::eventFilter(obj, event);
}
```

### 5. API Key 配置：设置对话框 + 两级读取

程序不内置任何 Key，用户在设置对话框中输入自己的 Key。职责划分：**对话框只收集、不存储**——`SettingsDialog` 仅暴露 `apiKey()` 读取输入（密文显示），存取由主窗口负责：

```cpp
void Widget::onSettingsClicked() {
    SettingsDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted) {   // 取消分支不改动任何状态
        m_apiKey = dlg.apiKey();
        QSettings s("DSChat", "DS_Chat");    // 持久化到当前用户注册表
        s.setValue("apikey", m_apiKey);
    }
}
```

启动时两级读取，兼顾普通用户与开发者：

```cpp
QSettings s("DSChat", "DS_Chat");
m_apiKey = s.value("apikey").toString();                  // 第一级：界面保存的
if (m_apiKey.isEmpty())
    m_apiKey = qEnvironmentVariable("DEEPSEEK_API_KEY");  // 第二级：开发者环境变量
```

- **空 Key 引导**：启动时或发送前检测到 Key 为空，自动弹出设置框，不发无效请求；
- **存储安全考量**：QSettings 写入 `HKEY_CURRENT_USER` 下用户私有区域，无需提权、随用户隔离、可逆；更高安全等级可改用 QtKeychain 接入系统凭据管理器做加密存储。

## 构建

环境要求：**Qt 6.5+**（Core / Widgets / Network）、**CMake 3.19+**。

```bash
cmake -B build -S .
cmake --build build
```

**API Key 配置**（二选一）：

- 普通用户：首次启动自动弹出设置框，粘贴自己的 DeepSeek API Key，永久保存；
- 开发者调试：设置环境变量 `DEEPSEEK_API_KEY`（PowerShell：`$env:DEEPSEEK_API_KEY = "你的Key"`）。

## 打包发布

项目在 CMake 中配置了 `qt_generate_deploy_app_script`，安装时自动收集运行时依赖（Qt DLL、翻译文件、插件）：

```bash
cmake --install build --prefix ./deploy
```

生成的 `deploy/DS_Chat.exe` 拷贝到无 Qt 环境的机器上即可直接运行。

## 目录结构

```
DS_Chat/
├── CMakeLists.txt        # 构建配置（含部署脚本）
├── main.cpp              # 入口，加载翻译
├── widget.h/.cpp         # 核心逻辑：请求构造、SSE 解析、UI 状态
├── widget.ui             # 主窗口界面文件
├── settingsdialog.h/.cpp/.ui  # API Key 设置对话框
└── DS_Chat_zh_CN.ts      # 中文翻译源
```

## 后续计划

- [ ] 聊天记录本地持久化（SQLite / JSON）
- [ ] Markdown 渲染支持（代码块高亮）
- [ ] 模型参数设置（temperature / max_tokens）
- [ ] 自动滚动到最新消息（当前流式输出后视图不跟随）
