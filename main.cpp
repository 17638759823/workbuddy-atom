#include "atomisland.h"
#include "nativesource.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include <QLocalServer>
#include <QLocalSocket>
#include <QSystemTrayIcon>
#include <QMenu>
#include <QAction>
#include <QPixmap>
#include <QPainter>
#include <QLinearGradient>
#include <QPainterPath>
#ifdef Q_OS_WIN
#  include <windows.h>
#endif

// 生成托盘/任务栏图标：原子岛风格（圆角渐变方块 + 中心节点 + 轨道）
static QIcon makeAppIcon()
{
    const int S = 64;
    QPixmap pm(S, S);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);

    QRectF bg(5, 5, S - 10, S - 10);
    QLinearGradient g(bg.topLeft(), bg.bottomRight());
    g.setColorAt(0.0, QColor(0x2b, 0x6c, 0xff));
    g.setColorAt(1.0, QColor(0x18, 0xe0, 0xc8));
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawRoundedRect(bg, 16, 16);

    const QPointF c(S / 2.0, S / 2.0);
    p.setBrush(QColor(255, 255, 255, 235));
    p.drawEllipse(c, 8, 8);
    p.setPen(QPen(QColor(255, 255, 255, 200), 3));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(c, 16, 9);
    p.drawEllipse(c, 9, 16);
    p.end();
    return QIcon(pm);
}

// ---------------------------------------------------------------------------
// WorkBuddy 原子岛 —— 常态显示当前任务状态、积分用量等信息
//
// 默认【原生读取】WorkBuddy 自身状态：直接以只读方式打开
//   ~/.workbuddy/workbuddy.db（SQLite / WAL），读取 sessions 与 session_usage
//   两个表，得到真实任务状态与积分用量，无需任何中间 JSON 文件。
//
// 仅在显式指定 JSON 源时降级为「读取本地 JSON 文件」模式：
//   1) 命令行第一个参数指向一个 .json 文件：  WBTools /path/to/status.json
//   2) 环境变量 WB_STATUS_JSON 指向一个 .json 文件
// 这种情况下若文件不存在，会在该路径自动生成一个示例文件，开箱即用。
//
// 可用环境变量：
//   WB_NATIVE_DB    指定 workbuddy.db 的路径（原生模式）
//   WB_STATUS_JSON  指定要读取的 JSON 状态文件路径（切换到 JSON 模式）
// ---------------------------------------------------------------------------

int main(int argc, char *argv[])
{
    // —— 高分辨率（HiDPI）适配 ——
    // 必须在构造 QApplication 之前开启：窗口几何/字体/绘制会自动按屏幕 DPR 缩放，
    // 4K / 150% 缩放下不再显得又小又糊；AA_UseHighDpiPixmaps 让图标等像素图更锐利。
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling, true);
    QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps, true);

    QApplication a(argc, argv);
    a.setApplicationName(QStringLiteral("WBTools"));
    // 隐藏到托盘时窗口关闭不应退出程序（程序始终常驻托盘）
    a.setQuitOnLastWindowClosed(false);

    // ----------------------------------------------------------------------
    // 单实例限制：禁止多个原子岛同时运行
    // 用一个以用户名唯一的本地服务名做仲裁。第二个实例启动时尝试连接
    // 已存在的服务，连上了就通知已有实例把窗口提到前台并退出；连不上才真
    // 正启动。这样无论 Qt Creator 调试、双击 exe 还是重复点击都只会有一份。
    // ----------------------------------------------------------------------
    const QString serverName = QStringLiteral("WBTools_AtomIsland_SingleInstance_") +
                               QString::fromLocal8Bit(qgetenv("USERNAME"));

    {
        QLocalSocket probe;
        probe.connectToServer(serverName);
        if (probe.waitForConnected(400)) {
            // 已有实例在运行：请它把窗口提到最前，然后自己退出
            probe.write("show");
            probe.waitForBytesWritten(400);
#ifdef Q_OS_WIN
            // 允许目标进程抢占前台（否则 Windows 可能拒绝置前）
            AllowSetForegroundWindow(ASFW_ANY);
#endif
            probe.disconnectFromServer();
            return 0;
        }
        // 没连上：说明没有运行中的实例（或上次崩溃残留了同名 socket）
    }

    const QStringList args = a.arguments();
    const QString arg1 = (args.size() > 1) ? args.at(1).trimmed() : QString();
    const QByteArray envJson = qgetenv("WB_STATUS_JSON");

    // 是否显式进入 JSON 模式？
    QString jsonPath;
    if (!arg1.isEmpty() && arg1.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
        jsonPath = QFileInfo(arg1).absoluteFilePath();
    else if (!envJson.isEmpty())
        jsonPath = QFileInfo(QString::fromLocal8Bit(envJson)).absoluteFilePath();

    AtomIsland *island = nullptr;
    if (!jsonPath.isEmpty()) {
        // JSON 模式：文件不存在则自动生成示例，避免一直「等待 status.json…」
        if (!QFile::exists(jsonPath)) {
            QFile f(jsonPath);
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                f.write(QByteArray(
                    "{\n"
                    "  \"updatedAt\": \"2026-07-17T08:30:00+08:00\",\n"
                    "  \"task\": {\n"
                    "    \"state\": \"running\",\n"
                    "    \"title\": \"原子岛正在运行\",\n"
                    "    \"detail\": \"这是示例数据。把真实状态写入该 JSON 即可实时刷新。\",\n"
                    "    \"progress\": 0.42\n"
                    "  },\n"
                    "  \"credits\": { \"used\": 3200, \"total\": 10000, \"unit\": \"积分\" },\n"
                    "  \"session\": { \"model\": \"Hy3\", \"requests\": 42 }\n"
                    "}\n"));
                f.close();
            }
        }
        island = new AtomIsland(AtomIsland::SourceMode::JsonFile, jsonPath);
    } else {
        // 原生模式（默认）：直接读 WorkBuddy 自己的 workbuddy.db
        island = new AtomIsland(AtomIsland::SourceMode::Native,
                               NativeSource::defaultDbPath());
    }

    island->show();

    // 启动本地服务，接收后续重复启动实例的「show」请求 -> 把窗口提到最前
    QLocalServer *server = new QLocalServer(&a);
    QLocalServer::removeServer(serverName);   // 清理可能残留的同名 socket
    if (server->listen(serverName)) {
        QObject::connect(server, &QLocalServer::newConnection, &a, [island, server]() {
            QLocalSocket *s = server->nextPendingConnection();
            if (s) s->deleteLater();
            island->bringToFront();
        });
    }

    // ----------------------------------------------------------------------
    // 系统托盘常驻：即便窗口隐藏，程序也一直留在托盘
    // ----------------------------------------------------------------------
    QSystemTrayIcon *tray = new QSystemTrayIcon(&a);
    tray->setIcon(makeAppIcon());
    tray->setToolTip(QStringLiteral("WorkBuddy 原子岛"));

    QMenu *trayMenu = new QMenu;
    QAction *actToggle   = trayMenu->addAction(QStringLiteral("显示 / 隐藏原子岛"));
    QAction *actRefresh  = trayMenu->addAction(QStringLiteral("立即刷新"));
    QAction *actRecenter = trayMenu->addAction(QStringLiteral("回到顶部居中"));
    trayMenu->addSeparator();
    QAction *actQuit     = trayMenu->addAction(QStringLiteral("退出"));

    QObject::connect(actToggle, &QAction::triggered, &a, [island]() {
        if (island->isVisible())
            island->hide();
        else
            island->bringToFront();
    });
    QObject::connect(actRefresh, &QAction::triggered, island, &AtomIsland::refresh);
    QObject::connect(actRecenter, &QAction::triggered, island, &AtomIsland::recenter);
    QObject::connect(actQuit, &QAction::triggered, &a, &QApplication::quit);

    // 单击托盘图标：显示 / 隐藏切换
    QObject::connect(tray, &QSystemTrayIcon::activated, &a,
                     [island](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger) {
            if (island->isVisible())
                island->hide();
            else
                island->bringToFront();
        }
    });

    tray->setContextMenu(trayMenu);
    tray->show();

    return a.exec();
}
