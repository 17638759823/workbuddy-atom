#ifndef ATOMISLAND_H
#define ATOMISLAND_H

#include <QWidget>
#include <QString>
#include "statusdata.h"

class QTimer;
class QFileSystemWatcher;
class QPropertyAnimation;
class QMenu;

// ---------------------------------------------------------------------------
// AtomIsland —— 灵动岛风格的 WorkBuddy 状态悬浮胶囊
//
//  - 无边框 / 置顶 / 半透明，屏幕顶部居中常驻
//  - 折叠态：小胶囊（状态点 + 简要文字 + 积分）
//  - 展开态：卡片（任务标题、详情、进度、积分条、tokens、模型、更新时间）
//  - 悬停自动展开，单击可固定展开，可拖拽移动
//  - 通过 QFileSystemWatcher + 定时器监听本地 JSON，自动刷新
// ---------------------------------------------------------------------------

class AtomIsland : public QWidget
{
    Q_OBJECT
    Q_PROPERTY(qreal expand READ expand WRITE setExpand)

public:
    enum class SourceMode { Native, JsonFile };

    explicit AtomIsland(SourceMode mode, const QString &path, QWidget *parent = nullptr);
    ~AtomIsland() override;

    qreal expand() const { return m_expand; }
    void  setExpand(qreal v);

    // 被重复启动的实例请求时，把窗口提到最前（并做一下脉冲提示）
    void  bringToFront();

    // 立即重新读取数据源并刷新显示
    void  refresh();

    // 将窗口重新吸附到屏幕顶部居中
    void  recenter();

protected:
    void paintEvent(QPaintEvent *) override;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    void enterEvent(QEnterEvent *) override;
#else
    void enterEvent(QEvent *) override;
#endif
    void leaveEvent(QEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;

private slots:
    void reload();

private:
    void   reloadNative();
    void   reloadJson();
    void   animateTo(bool expanded);
    void   snapToTop();
    QRectF collapsedGeom() const;
    QRectF expandedGeom() const;
    void   paintCollapsed(QPainter &p, const QRectF &card);
    void   paintExpanded(QPainter &p, const QRectF &card);
    static void drawBar(QPainter &p, const QRectF &r, double ratio,
                        const QColor &fg, const QColor &bg);

    // 配置
    SourceMode           m_mode = SourceMode::Native;
    QString              m_sourcePath;   // db 路径（Native）或 json 路径（JsonFile）
    StatusData           m_data;

    // 状态
    bool                 m_expanded = false;
    bool                 m_pinned   = false;   // 单击固定展开
    qreal                m_expand   = 0.0;     // 0 折叠 ~ 1 展开（动画驱动）
    QPropertyAnimation  *m_anim     = nullptr;

    // 尺寸
    int m_collapsedW = 320;
    int m_collapsedH = 44;
    int m_expandedW  = 400;
    int m_expandedH  = 250;
    int m_topMargin  = 12;

    // 拖拽
    bool   m_dragging = false;
    QPoint m_dragOffset;
    bool   m_userMoved = false;   // 用户拖动后不再自动吸附顶部

    // 数据刷新
    QFileSystemWatcher  *m_watcher = nullptr;
    QTimer              *m_poll    = nullptr;
};

#endif // ATOMISLAND_H
