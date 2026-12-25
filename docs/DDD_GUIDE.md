# 分层架构阅读指南（DDD 四层 · 零自定义头文件）

整个项目按 **DDD 四层思想** 拆分，仅依赖编译器自带头文件与 `sqlite3`，CLI 与 Win32 GUI 共用完全相同的核心三层：

1. **[../src/domain.c](../src/domain.c)（领域层）**
   放 `Book`、`Member`、`Loan` 结构体、业务规则（限借 3 本、限续借 1 次），以及手写的**模糊查找**和**快速排序（QuickSort）**算法。完全不碰界面打印和 SQL。
2. **[../src/sqlite_repo.c](../src/sqlite_repo.c)（基础设施层）**
   只管 SQLite 数据库（`books`、`members`、`loans` 三张表的建表和增删改查）。
3. **[../src/app.c](../src/app.c)（应用层）**
   把领域规则、认证鉴权和数据库操作串起来（例如 `app_borrow_book`、`app_return_book`、`app_login_user`）。
4. **[../src/cli.c](../src/cli.c) / [../src/gui.c](../src/gui.c)（表现层）**
   两套可互换的用户界面：跨平台中文控制台菜单，以及 Windows 原生 Win32 控件界面（`<windows.h>` + `<commctrl.h>`）。
5. **[../src/main_cli.c](../src/main_cli.c) / [../src/main_gui.c](../src/main_gui.c)（入口装配 + 测试）**
   打开 `library.db`、写入演示数据并启动界面；带 `--test` 参数时使用 SQLite 内存模式跑全套自测（CLI 版同时覆盖文件持久化往返测试）。
