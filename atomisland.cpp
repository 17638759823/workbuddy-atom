#include "atomisland.h"
#include "nativesource.h"

#include <QPainter>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QLinearGradient>
#include <QFile>
#include <QFileInfo>
#include <QTimer>
#include <QFileSystemWatcher>
#include <QPropertyAnimation>
#include <QEasingCurve>
#include <QGuiApplication>
#include <QScreen>
#include <QMouseEvent>
#include <QContextMenuEvent>
#include <QMenu>
#include <QFontMetrics>
#include <QtMath>
#include <QApplication>

// 兼容 Qt 5.12（globalPosition() 自 5.14 起才有）
static inline QPoint evGlobalPos(QMouseEvent *e)
{
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
    return e->globalPosition().toPoint();
#else
    return e->globalPos();
#endif
}

// ---------------------------------------------------------------------------
AtomIsland::AtomIsland(SourceMode mode, const QString &path, QWidget *parent)
    : QWidget(parent)
    , m_mode(mode)
    , m_sourcePath(path)
{
    setWindowTitle(QStringLiteral("WorkBuddy 原子岛"));
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
    setMinimumSize(m_expandedW, m_expandedH);
    resize(m_expandedW, m_expandedH);

    m_anim = new QPropertyAnimation(this, "expand", this);
    m_anim->setDuration(260);
    m_anim->setEasingCurve(QEasingCurve::OutCubic);

    // 文件监听：监听数据源文件（JSON 或 db），文件变动即刷新；
    // 对 db(WAL) 不一定每次都触发，所以另有定时轮询兜底
    m_watcher = new QFileSystemWatcher(this);
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this, [this]() {
        QTimer::singleShot(80, this, [this]() {
            if (!m_watcher->files().contains(m_sourcePath) && QFile::exists(m_sourcePath))
                m_watcher->addPath(m_sourcePath);
            reload();
        });
    });
    if (QFile::exists(m_sourcePath))
        m_watcher->addPath(m_sourcePath);

    // 定时兜底轮询（原生 db 在 WAL 下变化未必触发 watcher）
    m_poll = new QTimer(this);
    m_poll->setInterval(2000);
    connect(m_poll, &QTimer::timeout, this, &AtomIsland::reload);
    m_poll->start();

    reload();
    snapToTop();
}

AtomIsland::~AtomIsland() = default;

// ---------------------------------------------------------------------------
void AtomIsland::setExpand(qreal v)
{
    m_expand = v;
    update();
}

// ---------------------------------------------------------------------------
void AtomIsland::bringToFront()
{
    show();
    raise();
    activateWindow();

    // 折叠态下做一下短暂展开脉冲，提醒用户窗口已就绪
    if (!m_pinned && !m_expanded) {
        animateTo(true);
        QTimer::singleShot(1200, this, [this]() {
            if (!m_pinned)
                animateTo(false);
        });
    }
}

void AtomIsland::refresh()
{
    reload();
}

void AtomIsland::recenter()
{
    m_userMoved = false;
    snapToTop();
}

QRectF AtomIsland::collapsedGeom() const
{
    // 相对窗口客户区，水平居中，靠上
    const qreal x = (width()  - m_collapsedW) / 2.0;
    const qreal y = 6;
    return QRectF(x, y, m_collapsedW, m_collapsedH);
}

QRectF AtomIsland::expandedGeom() const
{
    const qreal x = (width() - m_expandedW) / 2.0;
    const qreal y = 6;
    return QRectF(x, y, m_expandedW, m_expandedH);
}

// ---------------------------------------------------------------------------
void AtomIsland::snapToTop()
{
    QScreen *scr = QGuiApplication::primaryScreen();
    if (!scr) return;
    const QRect avail = scr->availableGeometry();
    const int x = avail.x() + (avail.width() - width()) / 2;
    const int y = avail.y() + m_topMargin;
    move(x, y);
}

// ---------------------------------------------------------------------------
void AtomIsland::reload()
{
    if (m_mode == SourceMode::Native)
        reloadNative();
    else
        reloadJson();
}

void AtomIsland::reloadNative()
{
    QString err;
    StatusData d = NativeSource::read(m_sourcePath, &err);
    if (d.valid) {
        m_data = d;
        update();
    } else {
        m_data = StatusData();
        m_data.taskTitle  = QStringLiteral("无法读取 WorkBuddy 状态");
        m_data.taskDetail = err.isEmpty()
                                ? QStringLiteral("请确认 WorkBuddy 正在运行")
                                : err;
        update();
    }
}

void AtomIsland::reloadJson()
{
    if (!QFile::exists(m_sourcePath)) {
        m_data = StatusData();
        m_data.taskTitle  = QStringLiteral("未找到 status.json");
        m_data.taskDetail = QStringLiteral("期望路径：") + m_sourcePath;
        update();
        return;
    }
    QFile f(m_sourcePath);
    if (!f.open(QIODevice::ReadOnly)) return;
    const QByteArray raw = f.readAll();
    f.close();

    StatusData d = StatusData::fromJson(raw);
    if (d.valid) {
        m_data = d;
        update();
    }
}

// ---------------------------------------------------------------------------
void AtomIsland::animateTo(bool expanded)
{
    if (m_expanded == expanded) return;
    m_expanded = expanded;
    m_anim->stop();
    m_anim->setStartValue(m_expand);
    m_anim->setEndValue(expanded ? 1.0 : 0.0);
    m_anim->start();
}

void AtomIsland::enterEvent(
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    QEnterEvent *
#else
    QEvent *
#endif
    )
{
    animateTo(true);
}

void AtomIsland::leaveEvent(QEvent *)
{
    if (!m_pinned)
        animateTo(false);
}

// ---------------------------------------------------------------------------
void AtomIsland::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) {
        m_dragging   = true;
        m_dragOffset = evGlobalPos(e) - frameGeometry().topLeft();
    }
    QWidget::mousePressEvent(e);
}

void AtomIsland::mouseMoveEvent(QMouseEvent *e)
{
    if (m_dragging && (e->buttons() & Qt::LeftButton)) {
        move(evGlobalPos(e) - m_dragOffset);
        m_userMoved = true;
    }
    QWidget::mouseMoveEvent(e);
}

void AtomIsland::mouseReleaseEvent(QMouseEvent *e)
{
    const bool wasDragging = m_dragging;
    m_dragging = false;

    // 未发生明显拖动 → 视为单击，切换固定展开
    if (e->button() == Qt::LeftButton && wasDragging) {
        const QPoint delta = evGlobalPos(e) - (frameGeometry().topLeft() + m_dragOffset);
        if (delta.manhattanLength() < 4) {
            m_pinned = !m_pinned;
            animateTo(m_pinned ? true : underMouse());
        }
    }
    QWidget::mouseReleaseEvent(e);
}

// ---------------------------------------------------------------------------
void AtomIsland::contextMenuEvent(QContextMenuEvent *e)
{
    QMenu menu(this);
    menu.setStyleSheet(QStringLiteral(
        "QMenu{background:#1c1c1e;color:#e5e5e7;border:1px solid #333;border-radius:8px;padding:4px;}"
        "QMenu::item{padding:6px 22px;border-radius:6px;}"
        "QMenu::item:selected{background:#3b82f6;}"));

    QAction *aPin     = menu.addAction(m_pinned ? QStringLiteral("取消固定展开")
                                                : QStringLiteral("固定展开"));
    QAction *aRefresh = menu.addAction(QStringLiteral("立即刷新"));
    QAction *aTop     = menu.addAction(QStringLiteral("回到顶部居中"));
    menu.addSeparator();
    QAction *aQuit    = menu.addAction(QStringLiteral("退出"));

    QAction *chosen = menu.exec(e->globalPos());
    if (chosen == aPin) {
        m_pinned = !m_pinned;
        animateTo(m_pinned ? true : underMouse());
    } else if (chosen == aRefresh) {
        reload();
    } else if (chosen == aTop) {
        m_userMoved = false;
        snapToTop();
    } else if (chosen == aQuit) {
        qApp->quit();
    }
}

// ---------------------------------------------------------------------------
// 绘制
// ---------------------------------------------------------------------------
void AtomIsland::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    // 折叠 → 展开的几何插值
    const QRectF c = collapsedGeom();
    const QRectF x = expandedGeom();
    const qreal t = m_expand;
    const QRectF card(
        c.x() + (x.x() - c.x()) * t,
        c.y() + (x.y() - c.y()) * t,
        c.width()  + (x.width()  - c.width())  * t,
        c.height() + (x.height() - c.height()) * t);

    const qreal radius = card.height() / 2.0 * (1.0 - t) + 22.0 * t;

    // 阴影（简易多层描边）
    for (int i = 6; i >= 1; --i) {
        QPainterPath sp;
        sp.addRoundedRect(card.adjusted(-i, -i + 2, i, i + 2), radius + i, radius + i);
        QColor sc(0, 0, 0, 12);
        p.fillPath(sp, sc);
    }

    // 背景
    QPainterPath bg;
    bg.addRoundedRect(card, radius, radius);
    QLinearGradient g(card.topLeft(), card.bottomLeft());
    g.setColorAt(0.0, QColor(0x24, 0x25, 0x28, 244));
    g.setColorAt(1.0, QColor(0x16, 0x16, 0x18, 244));
    p.fillPath(bg, g);

    // 边框高光
    QPen border(QColor(255, 255, 255, 26));
    border.setWidthF(1.0);
    p.setPen(border);
    p.drawPath(bg);

    p.setClipPath(bg);

    if (t < 0.5)
        paintCollapsed(p, card);
    else
        paintExpanded(p, card);
}

// ---------------------------------------------------------------------------
void AtomIsland::paintCollapsed(QPainter &p, const QRectF &card)
{
    const qreal alpha = 1.0 - m_expand * 2.0; // 0.5→0 时淡出
    p.setOpacity(qMax(0.0, alpha));

    const qreal cy = card.center().y();
    qreal cx = card.left() + 18;

    // 状态点（Running 带脉冲光晕）
    const QColor sc = m_data.stateColor();
    if (m_data.state == TaskState::Running) {
        QRadialGradient rg(QPointF(cx, cy), 12);
        rg.setColorAt(0.0, QColor(sc.red(), sc.green(), sc.blue(), 130));
        rg.setColorAt(1.0, QColor(sc.red(), sc.green(), sc.blue(), 0));
        p.setBrush(rg);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(cx, cy), 12, 12);
    }
    p.setBrush(sc);
    p.setPen(Qt::NoPen);
    p.drawEllipse(QPointF(cx, cy), 5, 5);
    cx += 16;

    // 任务标题（省略号裁剪）
    QFont ft = font();
    ft.setPointSizeF(14 * 0.75);
    ft.setBold(true);
    p.setFont(ft);
    p.setPen(QColor(0xF2, 0xF3, 0xF5));

    const qreal rightZone = 118; // 右侧积分区域预留
    const qreal titleW = card.right() - cx - rightZone;
    QFontMetrics fm(ft);
    const QString title = fm.elidedText(m_data.taskTitle, Qt::ElideRight, int(titleW));
    p.drawText(QRectF(cx, card.top(), titleW, card.height()),
               Qt::AlignVCenter | Qt::AlignLeft, title);

    // 右侧：积分用量
    QFont fs = font();
    fs.setPointSizeF(13 * 0.75);
    fs.setBold(true);
    p.setFont(fs);
    p.setPen(QColor(0x8B, 0xC7, 0xFF));

    QString credit;
    if (m_data.creditsTotal > 0)
        credit = QString(QStringLiteral("%1/%2"))
                     .arg(StatusData::grouped(m_data.creditsUsed),
                          StatusData::grouped(m_data.creditsTotal));
    else
        credit = StatusData::grouped(m_data.creditsUsed);

    p.drawText(QRectF(card.right() - rightZone, card.top(), rightZone - 16, card.height()),
               Qt::AlignVCenter | Qt::AlignRight, credit);

    p.setOpacity(1.0);
}

// ---------------------------------------------------------------------------
void AtomIsland::paintExpanded(QPainter &p, const QRectF &card)
{
    const qreal alpha = (m_expand - 0.5) * 2.0; // 0.5→1 时淡入
    p.setOpacity(qMax(0.0, qMin(1.0, alpha)));

    const qreal pad = 20;
    qreal y = card.top() + pad;
    const qreal left = card.left() + pad;
    const qreal contentW = card.width() - pad * 2;

    // --- 顶部：状态点 + 状态文字 + 更新时间 -----------------------------
    const QColor sc = m_data.stateColor();
    p.setBrush(sc);
    p.setPen(Qt::NoPen);
    p.drawEllipse(QPointF(left + 5, y + 8), 5, 5);

    QFont fState = font();
    fState.setPointSizeF(13 * 0.75);
    fState.setBold(true);
    p.setFont(fState);
    p.setPen(sc);
    p.drawText(QRectF(left + 18, y, 120, 18),
               Qt::AlignVCenter | Qt::AlignLeft, m_data.stateText());

    QFont fTime = font();
    fTime.setPointSizeF(11 * 0.75);
    p.setFont(fTime);
    p.setPen(QColor(0x8A, 0x8A, 0x90));
    QString when = m_data.updatedAt.isValid()
                       ? m_data.updatedAt.toString(QStringLiteral("HH:mm:ss"))
                       : QString();
    p.drawText(QRectF(card.right() - pad - 140, y, 140, 18),
               Qt::AlignVCenter | Qt::AlignRight,
               when.isEmpty() ? QString() : QStringLiteral("更新于 ") + when);
    y += 26;

    // --- 任务标题 ------------------------------------------------------
    QFont fTitle = font();
    fTitle.setPointSizeF(17 * 0.75);
    fTitle.setBold(true);
    p.setFont(fTitle);
    p.setPen(QColor(0xF4, 0xF5, 0xF7));
    QFontMetrics fmT(fTitle);
    p.drawText(QRectF(left, y, contentW, 24),
               Qt::AlignVCenter | Qt::AlignLeft,
               fmT.elidedText(m_data.taskTitle, Qt::ElideRight, int(contentW)));
    y += 26;

    // --- 任务详情（可换行，最多两行）----------------------------------
    if (!m_data.taskDetail.isEmpty()) {
        QFont fDetail = font();
        fDetail.setPointSizeF(12 * 0.75);
        p.setFont(fDetail);
        p.setPen(QColor(0xB4, 0xB6, 0xBC));
        QRectF dr(left, y, contentW, 34);
        p.drawText(dr, Qt::TextWordWrap | Qt::AlignTop | Qt::AlignLeft, m_data.taskDetail);
        y += 38;
    } else {
        y += 6;
    }

    // --- 进度条 --------------------------------------------------------
    if (m_data.progress >= 0.0) {
        QFont fl = font();
        fl.setPointSizeF(11 * 0.75);
        p.setFont(fl);
        p.setPen(QColor(0x8A, 0x8A, 0x90));
        p.drawText(QRectF(left, y, 120, 16), Qt::AlignVCenter | Qt::AlignLeft,
                   QStringLiteral("进度"));
        QString pct = QString::number(int(m_data.progress * 100)) + QStringLiteral("%");
        if (!m_data.elapsedText().isEmpty())
            pct += QStringLiteral("  ·  ") + m_data.elapsedText();
        p.setPen(QColor(0xC8, 0xCA, 0xD0));
        p.drawText(QRectF(card.right() - pad - 160, y, 160, 16),
                   Qt::AlignVCenter | Qt::AlignRight, pct);
        y += 18;
        drawBar(p, QRectF(left, y, contentW, 6), m_data.progress,
                sc, QColor(255, 255, 255, 28));
        y += 18;
    }

    // --- 积分用量 ------------------------------------------------------
    {
        QFont fl = font();
        fl.setPointSizeF(11 * 0.75);
        p.setFont(fl);
        p.setPen(QColor(0x8A, 0x8A, 0x90));
        p.drawText(QRectF(left, y, 200, 16), Qt::AlignVCenter | Qt::AlignLeft,
                   m_data.creditsUnit + QStringLiteral("用量"));

        QString ctext;
        if (m_data.creditsTotal > 0)
            ctext = QString(QStringLiteral("%1 / %2"))
                        .arg(StatusData::grouped(m_data.creditsUsed),
                             StatusData::grouped(m_data.creditsTotal));
        else
            ctext = StatusData::grouped(m_data.creditsUsed);
        p.setPen(QColor(0x8B, 0xC7, 0xFF));
        QFont fb = fl; fb.setBold(true);
        p.setFont(fb);
        p.drawText(QRectF(card.right() - pad - 200, y, 200, 16),
                   Qt::AlignVCenter | Qt::AlignRight, ctext);
        y += 18;

        double r = m_data.creditsRatio();
        drawBar(p, QRectF(left, y, contentW, 6), r < 0 ? 0.0 : r,
                QColor(0x3B, 0x82, 0xF6), QColor(255, 255, 255, 28));
        y += 20;
    }

    // --- 底部统计：tokens / 请求数 / 模型 -----------------------------
    {
        QFont fk = font(); fk.setPointSizeF(11 * 0.75);
        QFont fv = font(); fv.setPointSizeF(13 * 0.75); fv.setBold(true);

        const qreal colW = contentW / 3.0;
        struct Cell { QString k; QString v; };
        const Cell cells[3] = {
            { QStringLiteral("本会话积分"), StatusData::grouped(m_data.creditsUsed) },
            { QStringLiteral("累计积分"),   StatusData::grouped(m_data.creditsCumulative) },
            { QStringLiteral("模型"),       m_data.model },
        };

        for (int i = 0; i < 3; ++i) {
            const qreal cxl = left + colW * i;
            p.setFont(fk);
            p.setPen(QColor(0x7E, 0x7E, 0x86));
            p.drawText(QRectF(cxl, y, colW - 6, 15),
                       Qt::AlignVCenter | Qt::AlignLeft, cells[i].k);
            p.setFont(fv);
            p.setPen(QColor(0xE8, 0xE9, 0xED));
            QFontMetrics fmv(fv);
            p.drawText(QRectF(cxl, y + 15, colW - 6, 18),
                       Qt::AlignVCenter | Qt::AlignLeft,
                       fmv.elidedText(cells[i].v, Qt::ElideRight, int(colW - 6)));
        }
    }

    p.setOpacity(1.0);
}

// ---------------------------------------------------------------------------
void AtomIsland::drawBar(QPainter &p, const QRectF &r, double ratio,
                         const QColor &fg, const QColor &bg)
{
    if (ratio < 0) ratio = 0;
    if (ratio > 1) ratio = 1;

    QPainterPath track;
    track.addRoundedRect(r, r.height() / 2.0, r.height() / 2.0);
    p.fillPath(track, bg);

    if (ratio > 0.001) {
        QRectF fr(r.left(), r.top(), r.width() * ratio, r.height());
        QPainterPath fill;
        fill.addRoundedRect(fr, r.height() / 2.0, r.height() / 2.0);
        QLinearGradient g(fr.topLeft(), fr.topRight());
        g.setColorAt(0.0, fg.lighter(115));
        g.setColorAt(1.0, fg);
        p.fillPath(fill, g);
    }
}
