# 🏝️ WorkBuddy 原子岛 (WBTools)

> 屏幕顶部常驻的**灵动岛风格悬浮胶囊**，实时显示当前 WorkBuddy 任务状态、积分用量、模型等信息。

原生读取 WorkBuddy 自己的运行数据库，**无需任何中间文件、无需联网**。
已适配高分辨率（HiDPI）屏：在 4K / 150% 等缩放下自动按 DPR 缩放、字体清晰不糊，并开启进程级 DPI 感知，跨不同缩放比屏幕拖动也保持锐利。

---

## ✨ 特性

- 🟢 **原生数据**：默认直读 `~/.workbuddy/workbuddy.db`（SQLite / WAL），实时反映你在 WorkBuddy 里干的活，零配置。
- 🖱️ **灵动岛交互**：悬停自动展开、单击固定、按住拖拽、右键菜单。
- 🎨 **状态可视化**：空闲=灰、运行中=蓝（带脉冲光晕）、已完成=绿、出错=红。
- 🖥️ **HiDPI 适配**：4K / 高缩放比下窗口与字体依旧锐利。
- 🔌 **双模式**：除了原生模式，也支持读取本地 JSON 文件（兼容旧用法 / 外部喂数据）。
- 📌 **系统托盘常驻**：最小化到托盘仍持续运行与刷新。
- 🚫 **单实例**：重复启动自动唤起已有窗口，避免多份叠加。

---

## 📖 目录

- [交互](#交互)
- [数据来源（原生读取）](#数据来源原生读取)
- [JSON 文件模式（可选）](#json-文件模式可选)
- [更新状态（仅 JSON 模式）](#更新状态仅-json-模式需要)
- [构建](#构建)
- [许可证](#许可证)

---

## 交互

- **折叠态**：小胶囊 —— 状态点（颜色区分状态）+ 任务标题 + 积分用量
- **展开态**：卡片 —— 状态、任务标题、积分条、本会话积分、累计积分、模型、更新时间
- **鼠标悬停** 自动展开；**单击** 固定 / 取消固定展开
- **按住拖拽** 可移动位置
- **右键** 菜单：固定展开 / 立即刷新 / 回到顶部居中 / 退出

状态颜色：空闲=灰、运行中=蓝（带脉冲光晕）、已完成=绿、出错=红。

---

## 数据来源（原生读取）

默认**直读 WorkBuddy 自身的 SQLite 数据库** `~/.workbuddy/workbuddy.db`
（运行时处于 WAL 模式，原子岛以「只读」方式并发打开，WorkBuddy 边写我们边读，互不干扰）：

| 显示项 | 来源表 / 字段 |
| --- | --- |
| 任务标题 | `sessions.title`（最近活跃会话） |
| 任务状态 | `sessions.status`（`working`→运行中 / `completed`→已完成 / `error`→出错） |
| 模型 | `sessions.model` |
| 积分用量 | `session_usage.used` / `session_usage.size`（配额） |
| 累计积分 | 所有会话 `session_usage.used` 之和 |
| 更新时间 | `sessions.last_activity_at` |

> 也就是说：你正在 WorkBuddy 里干活，原子岛就会实时显示「当前任务 + 运行中 + 积分消耗」，
> 完全不用手动维护任何 JSON。

### 相关环境变量

- `WB_NATIVE_DB`：指定原生模式下要读取的 `workbuddy.db` 路径（默认 `~/.workbuddy/workbuddy.db`）
- `WB_STATUS_JSON`：指定要读取的 JSON 状态文件路径（切换到 JSON 模式）

---

## JSON 文件模式（可选）

如果不想读原生库，可以显式指定一个 JSON 文件来喂数据：

1. 命令行参数：`WBTools /path/to/status.json`
2. 环境变量：`WB_STATUS_JSON=/path/to/status.json`

该模式下若文件不存在，会在该路径自动生成一份示例 JSON（演示用）。

#### JSON 格式

```json
{
  "updatedAt": "2026-07-16T17:30:00+08:00",
  "task": {
    "state": "running",          // idle | running | success | error
    "title": "构建原子岛工具",
    "detail": "正在编译…",        // 可选
    "progress": 0.65,             // 可选，0.0~1.0
    "elapsedSec": 128             // 可选，已耗时（秒）
  },
  "credits": {
    "used": 3200,
    "total": 10000,               // 0 或省略表示不显示总额
    "unit": "积分"
  },
  "tokens": { "input": 125000, "output": 45000 },
  "session": { "model": "Hy3", "requests": 42 }
}
```

所有字段均可缺省，解析器会使用合理默认值。

---

## 更新状态（仅 JSON 模式需要）

`update_status.py` 只在「JSON 模式」下用于向文件写入状态，采用原子写入（先写临时文件再替换，避免读到半截内容）：

```bash
python update_status.py --state running --title "重构支付模块" --progress 0.1
python update_status.py --progress 0.6 --credits-used 4200
python update_status.py --add-input 1200 --add-output 800 --add-requests 1
```

> 默认原生模式下**无需**此脚本——WorkBuddy 自己就在写 `workbuddy.db`。

---

## 构建

依赖 **Qt 5.12+**（已用 5.12.12 MinGW 实测编译通过，同时兼容 Qt 6）的 Widgets 模块。

**Qt Creator**：直接打开 `WBTools.pro`，点击构建 / 运行。

**命令行（qmake）**：

```bash
qmake WBTools.pro
# Windows (MSVC): nmake      /  (MinGW): mingw32-make
# Linux/macOS:    make
```

运行后原子岛会出现在主屏幕顶部居中位置，并常驻系统托盘。

### 源码结构

| 文件 | 作用 |
| --- | --- |
| `main.cpp` | 程序入口：单实例仲裁、数据源选择、托盘与生命周期 |
| `atomisland.cpp/.h` | 灵动岛窗口：绘制、展开动画、拖拽、交互 |
| `nativesource.cpp/.h` | 原生读取 `workbuddy.db`，转换为统一状态结构 |
| `statusdata.h` | 统一状态数据结构定义 |
| `update_status.py` | JSON 模式下增量更新状态文件 |

---

## 许可证

本项目基于 **[Apache License 2.0](LICENSE)** 开源。

Copyright © 2026 王家俊 (Wang Jiajun)
