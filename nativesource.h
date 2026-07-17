#ifndef NATIVESOURCE_H
#define NATIVESOURCE_H

#include <QString>
#include "statusdata.h"

// ---------------------------------------------------------------------------
// nativesource —— 原生读取 WorkBuddy 自身状态
//
// WorkBuddy 把运行状态持久化在 ~/.workbuddy/workbuddy.db（SQLite，WAL 模式）：
//   - sessions        表：当前/最近任务的 状态 / 标题 / 模型 / 最后活跃时间
//   - session_usage   表：积分用量（used / size 配额 / credit_json 明细）
//
// 这里以「只读」方式并发打开该库（WorkBuddy 运行时也在写，SQLite 支持并发读），
// 无需任何中间 JSON 文件，原子岛即可显示真实状态。
// ---------------------------------------------------------------------------

class NativeSource
{
public:
    // 默认库路径：~/.workbuddy/workbuddy.db
    static QString defaultDbPath();

    // 从 workbuddy.db 读取当前状态；失败时在 errorOut 返回原因，返回的 data.valid=false
    static StatusData read(const QString &dbPath, QString *errorOut = nullptr);
};

#endif // NATIVESOURCE_H
