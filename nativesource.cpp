#include "nativesource.h"

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QVariant>
#include <QStandardPaths>
#include <QDir>
#include <QCoreApplication>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

// ---------------------------------------------------------------------------
QString NativeSource::defaultDbPath()
{
    // 优先环境变量，其次默认 ~/.workbuddy/workbuddy.db
    const QByteArray env = qgetenv("WB_NATIVE_DB");
    if (!env.isEmpty())
        return QFileInfo(QString::fromLocal8Bit(env)).absoluteFilePath();

    const QString home = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
    return QDir(home).absoluteFilePath(QStringLiteral(".workbuddy/workbuddy.db"));
}

// ---------------------------------------------------------------------------
static TaskState mapSessionStatus(const QString &s)
{
    const QString v = s.trimmed().toLower();
    if (v == QLatin1String("working") || v == QLatin1String("busy") ||
        v == QLatin1String("running"))
        return TaskState::Running;
    if (v == QLatin1String("completed") || v == QLatin1String("done") ||
        v == QLatin1String("success"))
        return TaskState::Success;
    if (v == QLatin1String("error") || v == QLatin1String("failed") ||
        v == QLatin1String("aborted"))
        return TaskState::Error;
    return TaskState::Idle;
}

// ---------------------------------------------------------------------------
StatusData NativeSource::read(const QString &dbPath, QString *errorOut)
{
    StatusData d;

    if (!QFile::exists(dbPath)) {
        if (errorOut) *errorOut = QStringLiteral("数据库不存在：") + dbPath;
        return d; // valid = false
    }

    // 每次读取都新建/销毁一个命名连接，避免跨函数持有连接导致告警
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                    QStringLiteral("wb_native"));
        db.setDatabaseName(dbPath);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (!db.open()) {
            if (errorOut) *errorOut = db.lastError().text();
            QSqlDatabase::removeDatabase(QStringLiteral("wb_native"));
            return d;
        }

        const QString sid = [db]() -> QString {
            QSqlQuery q(db);
            if (!q.exec(QStringLiteral(
                    "SELECT id,title,status,model,mode,last_activity_at "
                    "FROM sessions WHERE deleted_at IS NULL "
                    "ORDER BY (status='working') DESC, last_activity_at DESC LIMIT 1")))
                return QString();
            if (!q.next()) return QString();
            return q.value(0).toString();
        }();

        if (sid.isEmpty()) {
            if (errorOut) *errorOut = QStringLiteral("sessions 表无有效记录");
            db.close();
            QSqlDatabase::removeDatabase(QStringLiteral("wb_native"));
            return d;
        }

        // 当前会话基本信息
        {
            QSqlQuery q(db);
            q.prepare(QStringLiteral(
                "SELECT id,title,status,model,mode,last_activity_at "
                "FROM sessions WHERE id=?"));
            q.addBindValue(sid);
            if (q.exec() && q.next()) {
                d.state     = mapSessionStatus(q.value(2).toString());
                d.taskTitle = q.value(1).toString();
                d.model     = q.value(3).toString();
                const qlonglong last = q.value(5).toLongLong();
                if (last > 0)
                    d.updatedAt = QDateTime::fromMSecsSinceEpoch(last);
            }
        }

        // 当前会话积分用量 + 明细
        {
            QSqlQuery q(db);
            q.prepare(QStringLiteral(
                "SELECT used,size,credit_json FROM session_usage WHERE session_id=?"));
            q.addBindValue(sid);
            if (q.exec() && q.next()) {
                d.creditsUsed  = q.value(0).toLongLong();
                d.creditsTotal = q.value(1).toLongLong();
                const QString cj = q.value(2).toString();
                if (!cj.isEmpty()) {
                    QJsonParseError err{};
                    const QJsonDocument doc = QJsonDocument::fromJson(cj.toUtf8(), &err);
                    if (err.error == QJsonParseError::NoError && doc.isObject()) {
                        const QJsonObject o = doc.object();
                        double sum = 0;
                        for (auto it = o.constBegin(); it != o.constEnd(); ++it)
                            sum += it.value().toDouble();
                        if (sum > 0)
                            d.creditsCumulative = (long long)sum; // 明细之和作为补充
                    }
                }
            }
        }

        // 跨会话累计用量
        {
            QSqlQuery q(db);
            if (q.exec(QStringLiteral("SELECT COALESCE(SUM(used),0) FROM session_usage")) &&
                q.next())
                d.creditsCumulative = q.value(0).toLongLong();
        }

        if (!d.updatedAt.isValid())
            d.updatedAt = QDateTime::currentDateTime();
        if (d.model.isEmpty())
            d.model = QStringLiteral("WorkBuddy");

        db.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("wb_native"));

    d.valid = true;
    return d;
}
