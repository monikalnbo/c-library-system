# C 语言图书借阅管理系统（DDD 分层 · SQLite · CLI + Win32 GUI）

[![CI](https://github.com/monikalnbo/c-library-system/actions/workflows/ci.yml/badge.svg)](https://github.com/monikalnbo/c-library-system/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](./LICENSE)

一个用 **纯 C（C23）** 编写的轻量级图书借阅管理系统，同时提供 **跨平台中文控制台版（CLI）** 和 **Windows 原生桌面图形界面版（Win32 GUI）**。

项目采用 **DDD（领域驱动设计）四层结构**，全程仅使用编译器自带头文件与 `sqlite3`，**零自定义 `.h` 头文件、零第三方 UI 框架**；CLI 与 GUI 两套前端 **一行不改地共享同一套领域层、数据库层与应用层**。

---

## 界面预览

| CLI 登录与馆藏列表 | Win32 GUI 登录窗口 |
| :---: | :---: |
| ![CLI 登录与列表](docs/images/fig4_1_cli_login.png) | ![GUI 登录窗口](docs/images/fig4_4_gui_login.png) |

| CLI 交互操作 | Win32 GUI 主界面 |
| :---: | :---: |
| ![CLI 操作](docs/images/fig4_2_cli_ops.png) | ![GUI 主界面](docs/images/fig4_5_gui_main.png) |

---

## 核心特性

- **DDD 四层解耦架构**：
  - `src/domain.c`：领域实体（`Book`、`Member`、`Loan`、`LibraryStats`）、借还/续借业务规则（限借 3 本、限续借 1 次/+15 天）、模糊查找、**手写快速排序（QuickSort）** 热门排行算法。不依赖任何 SQL 或 UI。
  - `src/sqlite_repo.c`：SQLite 持久化仓储（`books`、`members`、`loans` 三表建表与 CRUD，支持 `:memory:` 内存模式测试）。
  - `src/app.c`：业务用例编排与认证/权限控制（普通读者 / 管理员双角色登录、改密、借书、续借、还书、增删改查校验）。
  - `src/cli.c` / `src/gui.c`：两套完全独立、可互换的表现层（终端中文菜单 vs Win32 `<windows.h>` + `<commctrl.h>` 原生界面）。
- **零自定义 `.h` 头文件**：每个 `.c` 文件自包含，结构直观，适合 C 语言课程设计、分层架构教学与代码阅读。
- **内置自动化自测**：`--test` 参数直接启动 SQLite 内存模式 + 文件持久化往返测试，覆盖登录鉴权、借还续借边界、限借、引用保护、模糊搜索、快排与统计。

![系统分层架构](docs/images/fig2_1_arch.png)

---

## 目录结构

```text
c-library-system/
├── src/
│   ├── domain.c          # 领域层：实体、业务规则、模糊查找、手写快排（CLI/GUI 共享）
│   ├── sqlite_repo.c     # 基础设施层：SQLite 建表与增删改查（CLI/GUI 共享）
│   ├── app.c             # 应用层：认证与业务用例编排（CLI/GUI 共享）
│   ├── cli.c             # 表现层（CLI）：中文控制台菜单
│   ├── gui.c             # 表现层（GUI）：Win32 原生桌面界面
│   ├── main_cli.c        # CLI 入口装配与自测 (--test)
│   └── main_gui.c        # GUI 入口装配与自测 (--test)
├── docs/
│   ├── DDD_GUIDE.md      # 分层架构阅读指南
│   └── images/           # 架构图、流程图与运行截图
├── .github/workflows/
│   └── ci.yml            # GitHub Actions 跨平台构建与自测
├── Makefile
├── LICENSE
└── README.md
```

---

## 编译、运行与测试

### 依赖
- 支持 **C23** 的 `gcc`（例如 MSYS2 MinGW-w64 / GCC 14+）
- `libsqlite3` 开发库（Ubuntu：`sudo apt install libsqlite3-dev`；MSYS2：`pacman -S mingw-w64-ucrt-x86_64-sqlite3`）

### Windows（MSYS2 / MinGW）

```powershell
mingw32-make cli       # 编译 CLI 版 -> build/library.exe
mingw32-make gui       # 编译 Win32 GUI 版 -> build/library_gui.exe
mingw32-make test      # 编译并运行 CLI + GUI 全部内置自测
mingw32-make run       # 启动 CLI 控制台版
mingw32-make run-gui   # 启动 Win32 GUI 桌面版
```

### Linux / macOS（CLI 版）

```bash
make cli               # 编译 CLI 版 -> build/library
make test              # 运行内存数据库 + 持久化自测
make run               # 启动 CLI 控制台版
```

---

## 默认演示账号

首次启动且数据库为空时，会自动创建 `library.db` 并写入示例图书与读者数据：

| 角色 | 账号 | 默认密码 | 说明 |
| :--- | :--- | :--- | :--- |
| 管理员 | `admin` | `admin123` | 图书/读者增删改查、借还管理 |
| 普通用户 | `张三`（或 ID `1`） | `123456` | 查询、排行、借还续借、改密 |
| 普通用户 | `李四`（或 ID `2`） | `123456` | 同上 |

> ⚠️ 默认密码仅用于本地学习与演示，若用于真实场景请务必修改密码并引入密码哈希。

---

## 流程图与文档

- 架构说明见 [docs/DDD_GUIDE.md](docs/DDD_GUIDE.md)
- 借阅业务流程：[docs/images/fig3_1_borrow_flow.png](docs/images/fig3_1_borrow_flow.png)
- 快速排序流程：[docs/images/fig3_2_quicksort_flow.png](docs/images/fig3_2_quicksort_flow.png)

## 开源协议

基于 [MIT License](LICENSE) 开源。
