#ifndef STATUSDATA_H
#define STATUSDATA_H

#include <QString>
#include <QColor>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonValue>
#include <QDateTime>

// ---------------------------------------------------------------------------
// StatusData —— 原子岛展示的数据模型
//
// 对应本地 JSON 文件 (默认 workbuddy_status.json) 的结构，例如：
// {
//   "updatedAt": "2026-07-16T17:30:00+08:00",
//   "task": {
//     "state": "running",        // idle | running | success | error
//     "title": "构建原子岛工具",
//     "detail": "正在编译 Qt 项目...",
//     "progress": 0.65,           // 0.0 ~ 1.0，可选
//     "elapsedSec": 128           // 已耗时（秒），可选
//   },
//   "credits": {
//     "used": 3200,
//     "total": 10000,
//     "unit": "积分"
//   },
//   "tokens": {
//     "input": 125000,
//     "output": 45000
//   },
//   "session": {
//     "model": "Hy3",
//     "requests": 42
//   }
// }
// ---------------------------------------------------------------------------

enum class TaskState {
    Idle,
    Running,
    Success,
    Error
};

struct StatusData
{
    // 任务
    TaskState state = TaskState::Idle;
    QString   taskTitle  = QStringLiteral("暂无任务");
    QString   taskDetail;
    double    progress   = -1.0;   // <0 表示无进度
    long long elapsedSec = -1;     // <0 表示未提供

    // 积分
    long long creditsUsed  = 0;
    long long creditsTotal = 0;    // 0 表示未提供总额
    long long creditsCumulative = 0; // 跨会话累计用量（原生读取时填充）
    QString   creditsUnit  = QStringLiteral("积分");

    // Tokens
    long long tokensInput  = 0;
    long long tokensOutput = 0;

    // 会话
    QString   model    = QStringLiteral("WorkBuddy");
    long long requests = 0;

    // 元信息
    QDateTime updatedAt;
    bool      valid = false;   // 解析是否成功

    // -------------------------------------------------------------------
    // 展示辅助
    // -------------------------------------------------------------------
    QString stateText() const
    {
        switch (state) {
        case TaskState::Idle:    return QStringLiteral("空闲");
        case TaskState::Running: return QStringLiteral("运行中");
        case TaskState::Success: return QStringLiteral("已完成");
        case TaskState::Error:   return QStringLiteral("出错");
        }
        return QString();
    }

    QColor stateColor() const
    {
        switch (state) {
        case TaskState::Idle:    return QColor(0x9C, 0xA3, 0xAF); // 灰
        case TaskState::Running: return QColor(0x3B, 0x82, 0xF6); // 蓝
        case TaskState::Success: return QColor(0x22, 0xC5, 0x5E); // 绿
        case TaskState::Error:   return QColor(0xEF, 0x44, 0x44); // 红
        }
        return QColor(Qt::white);
    }

    double creditsRatio() const
    {
        if (creditsTotal <= 0) return -1.0;
        double r = double(creditsUsed) / double(creditsTotal);
        if (r < 0) r = 0;
        if (r > 1) r = 1;
        return r;
    }

    QString elapsedText() const
    {
        if (elapsedSec < 0) return QString();
        long long s = elapsedSec;
        long long h = s / 3600; s %= 3600;
        long long m = s / 60;   s %= 60;
        if (h > 0) return QString::asprintf("%lld:%02lld:%02lld", h, m, s);
        return QString::asprintf("%lld:%02lld", m, s);
    }

    // 千分位格式化
    static QString grouped(long long n)
    {
        QString s = QString::number(n);
        int i = s.length() - 3;
        while (i > 0) {
            s.insert(i, QLatin1Char(','));
            i -= 3;
        }
        return s;
    }

    // -------------------------------------------------------------------
    // 从 JSON 解析
    // -------------------------------------------------------------------
    static TaskState parseState(const QString &s)
    {
        const QString v = s.trimmed().toLower();
        if (v == QLatin1String("running") || v == QLatin1String("busy"))    return TaskState::Running;
        if (v == QLatin1String("success") || v == QLatin1String("done") ||
            v == QLatin1String("completed"))                                return TaskState::Success;
        if (v == QLatin1String("error")   || v == QLatin1String("failed"))  return TaskState::Error;
        return TaskState::Idle;
    }

    static StatusData fromJson(const QByteArray &raw, QString *errorOut = nullptr)
    {
        StatusData d;
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(raw, &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) {
            if (errorOut) *errorOut = err.errorString();
            return d; // valid = false
        }

        const QJsonObject root = doc.object();

        const QJsonObject task = root.value(QStringLiteral("task")).toObject();
        d.state      = parseState(task.value(QStringLiteral("state")).toString(QStringLiteral("idle")));
        d.taskTitle  = task.value(QStringLiteral("title")).toString(d.taskTitle);
        d.taskDetail = task.value(QStringLiteral("detail")).toString();
        if (task.contains(QStringLiteral("progress")))
            d.progress = task.value(QStringLiteral("progress")).toDouble(-1.0);
        if (task.contains(QStringLiteral("elapsedSec")))
            d.elapsedSec = (long long)task.value(QStringLiteral("elapsedSec")).toDouble(-1.0);

        const QJsonObject credits = root.value(QStringLiteral("credits")).toObject();
        d.creditsUsed  = (long long)credits.value(QStringLiteral("used")).toDouble(0);
        d.creditsTotal = (long long)credits.value(QStringLiteral("total")).toDouble(0);
        d.creditsUnit  = credits.value(QStringLiteral("unit")).toString(d.creditsUnit);

        const QJsonObject tokens = root.value(QStringLiteral("tokens")).toObject();
        d.tokensInput  = (long long)tokens.value(QStringLiteral("input")).toDouble(0);
        d.tokensOutput = (long long)tokens.value(QStringLiteral("output")).toDouble(0);

        const QJsonObject session = root.value(QStringLiteral("session")).toObject();
        d.model    = session.value(QStringLiteral("model")).toString(d.model);
        d.requests = (long long)session.value(QStringLiteral("requests")).toDouble(0);

        const QString ts = root.value(QStringLiteral("updatedAt")).toString();
        if (!ts.isEmpty())
            d.updatedAt = QDateTime::fromString(ts, Qt::ISODate);
        if (!d.updatedAt.isValid())
            d.updatedAt = QDateTime::currentDateTime();

        d.valid = true;
        return d;
    }
};

#endif // STATUSDATA_H
