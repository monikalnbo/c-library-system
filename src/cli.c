/*
 * 第 4 层：表现层（Interfaces）
 * 包含：先登录门户（用户设密注册/登录、管理员登录），按角色隔离的中文控制台菜单。
 */

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

typedef enum LibError {
    LIB_OK = 0,
    LIB_ERR_INVALID_ARG,
    LIB_ERR_NOT_FOUND,
    LIB_ERR_ALREADY_EXISTS,
    LIB_ERR_NO_COPIES,
    LIB_ERR_ALL_RETURNED,
    LIB_ERR_BORROW_LIMIT,
    LIB_ERR_ALREADY_RENEWED,
    LIB_ERR_IN_USE,
    LIB_ERR_AUTH,
    LIB_ERR_FORBIDDEN,
    LIB_ERR_DB
} LibError;

typedef enum UserRole {
    ROLE_NONE = 0,
    ROLE_USER,
    ROLE_ADMIN
} UserRole;

typedef struct Book {
    int id;
    char isbn[24];
    char title[64];
    char author[48];
    int total_copies;
    int available_copies;
    int borrow_count;
} Book;

typedef struct Member {
    int id;
    char name[48];
    char phone[24];
    char password[32];
} Member;

typedef struct Loan {
    int loan_id;
    int book_id;
    int member_id;
    int days_limit;
    bool active;
    bool renewed;
} Loan;

typedef struct LibraryStats {
    size_t book_titles;
    int total_copies;
    int available_copies;
    int borrowed_copies;
    int total_borrow_events;
} LibraryStats;

typedef struct AuthSession {
    UserRole role;
    int user_id;
    char display_name[48];
} AuthSession;

typedef struct SqliteStore SqliteStore;

extern const char *lib_error_str(LibError err);
extern LibError app_register_book(SqliteStore *store, const char *isbn, const char *title, const char *author, int copies, int *out_book_id);
extern size_t app_list_books(SqliteStore *store, Book *out_books, size_t max_count);
extern LibError app_update_book(SqliteStore *store, int book_id, const char *isbn, const char *title, const char *author, int new_total_copies);
extern LibError app_delete_book(SqliteStore *store, int book_id);
extern size_t app_search_books(SqliteStore *store, const char *keyword, Book *out_books, size_t max_count);
extern size_t app_get_popular_books(SqliteStore *store, Book *out_books, size_t max_count);
extern LibraryStats app_get_stats(SqliteStore *store);
extern LibError app_register_member(SqliteStore *store, const char *name, const char *phone, const char *password, int *out_member_id);
extern size_t app_list_members(SqliteStore *store, Member *out_members, size_t max_count);
extern LibError app_update_member(SqliteStore *store, int member_id, const char *name, const char *phone);
extern LibError app_delete_member(SqliteStore *store, int member_id);
extern LibError app_login_user(SqliteStore *store, const char *account, const char *password, AuthSession *out_session);
extern LibError app_login_admin(SqliteStore *store, const char *username, const char *password, AuthSession *out_session);
extern LibError app_change_member_password(SqliteStore *store, int member_id, const char *old_pwd, const char *new_pwd);
extern LibError app_borrow_book(SqliteStore *store, int book_id, int member_id, int *out_loan_id);
extern LibError app_renew_book(SqliteStore *store, int book_id, int member_id);
extern LibError app_return_book(SqliteStore *store, int book_id, int member_id);
extern size_t app_list_loans(SqliteStore *store, Loan *out_loans, size_t max_count);
extern size_t app_list_loans_by_member(SqliteStore *store, int member_id, Loan *out_loans, size_t max_count);

#define CLI_BUF_CAP 256

static bool read_line(const char *prompt, char *buf, size_t size) {
    printf("%s", prompt);
    if (fgets(buf, (int)size, stdin) == NULL) {
        return false;
    }
    buf[strcspn(buf, "\r\n")] = '\0';
    return true;
}

static bool read_int(const char *prompt, int *out_val) {
    char line[64];
    if (!read_line(prompt, line, sizeof(line))) {
        return false;
    }
    return sscanf(line, "%d", out_val) == 1;
}

static void print_book_list(const Book *books, size_t count) {
    printf("\n------------------------------------------------------------------------\n");
    for (size_t i = 0; i < count; i++) {
        printf("[%d] 《%s》 | 作者: %s | ISBN: %s | 可借/总计: %d/%d | 累计借阅: %d\n",
               books[i].id, books[i].title, books[i].author, books[i].isbn,
               books[i].available_copies, books[i].total_copies, books[i].borrow_count);
    }
    printf("------------------------------------------------------------------------\n");
}

static void print_loans(const Loan *loans, size_t n) {
    if (n == 0) {
        printf("（当前暂无借阅记录）\n");
        return;
    }
    printf("\n=== 借阅记录列表（共 %zu 条）===\n", n);
    printf("----------------------------------------------------------------\n");
    for (size_t i = 0; i < n; i++) {
        printf("[记录 %d] 图书 ID: %d | 读者 ID: %d | 期限: %d 天 | 已续借: %s | 状态: %s\n",
               loans[i].loan_id, loans[i].book_id, loans[i].member_id,
               loans[i].days_limit,
               loans[i].renewed ? "是" : "否",
               loans[i].active ? "在借中" : "已归还");
    }
    printf("----------------------------------------------------------------\n");
}

static void handle_list_books(SqliteStore *store) {
    Book books[CLI_BUF_CAP];
    size_t n = app_list_books(store, books, CLI_BUF_CAP);
    if (n == 0) {
        printf("（当前馆内暂无图书）\n");
        return;
    }
    printf("\n=== 馆藏图书列表（共 %zu 种）===", n);
    print_book_list(books, n);
}

static void handle_search_books(SqliteStore *store) {
    char keyword[64];
    if (!read_line("请输入关键字（书名或作者）: ", keyword, sizeof(keyword)) || keyword[0] == '\0') {
        printf("[提示] 关键字不能为空。\n");
        return;
    }
    Book matches[CLI_BUF_CAP];
    size_t n = app_search_books(store, keyword, matches, CLI_BUF_CAP);
    if (n == 0) {
        printf("（未找到匹配的图书）\n");
        return;
    }
    printf("\n共找到 %zu 本匹配图书：", n);
    print_book_list(matches, n);
}

static void handle_popular_books(SqliteStore *store) {
    Book ranked[CLI_BUF_CAP];
    size_t n = app_get_popular_books(store, ranked, CLI_BUF_CAP);
    if (n == 0) {
        printf("（当前馆内暂无图书）\n");
        return;
    }
    printf("\n=== 热门图书借阅排行榜（快速排序）===");
    print_book_list(ranked, n);
}

/* ==================== 管理员专属操作 ==================== */

static void handle_add_book(SqliteStore *store) {
    char isbn[24], title[64], author[48];
    int copies = 0;
    if (!read_line("请输入 ISBN 编号: ", isbn, sizeof(isbn)) ||
        !read_line("请输入书名: ", title, sizeof(title)) ||
        !read_line("请输入作者: ", author, sizeof(author)) ||
        !read_int("请输入入库总册数: ", &copies)) {
        printf("[提示] 输入格式无效。\n");
        return;
    }
    int new_id = 0;
    LibError err = app_register_book(store, isbn, title, author, copies, &new_id);
    if (err == LIB_OK) {
        printf("[成功] 新书入库成功！图书 ID = %d\n", new_id);
    } else {
        printf("[失败] %s\n", lib_error_str(err));
    }
}

static void handle_update_book(SqliteStore *store) {
    int book_id = 0, copies = 0;
    char isbn[24], title[64], author[48];
    if (!read_int("请输入要修改的图书 ID: ", &book_id) ||
        !read_line("请输入新 ISBN 编号: ", isbn, sizeof(isbn)) ||
        !read_line("请输入新书名: ", title, sizeof(title)) ||
        !read_line("请输入新作者: ", author, sizeof(author)) ||
        !read_int("请输入新总册数: ", &copies)) {
        printf("[提示] 输入格式无效。\n");
        return;
    }
    LibError err = app_update_book(store, book_id, isbn, title, author, copies);
    if (err == LIB_OK) {
        printf("[成功] 图书信息修改成功！\n");
    } else {
        printf("[失败] %s\n", lib_error_str(err));
    }
}

static void handle_delete_book(SqliteStore *store) {
    int book_id = 0;
    if (!read_int("请输入要删除的图书 ID: ", &book_id)) {
        printf("[提示] 请输入有效的图书 ID。\n");
        return;
    }
    LibError err = app_delete_book(store, book_id);
    if (err == LIB_OK) {
        printf("[成功] 图书已删除！\n");
    } else {
        printf("[失败] %s\n", lib_error_str(err));
    }
}

static void handle_register_member_flow(SqliteStore *store) {
    char name[48], phone[24], pwd[32];
    if (!read_line("请输入用户名（姓名）: ", name, sizeof(name)) ||
        !read_line("请输入联系电话: ", phone, sizeof(phone)) ||
        !read_line("请设置登录密码: ", pwd, sizeof(pwd))) {
        printf("[提示] 输入格式无效。\n");
        return;
    }
    int new_id = 0;
    LibError err = app_register_member(store, name, phone, pwd, &new_id);
    if (err == LIB_OK) {
        printf("[成功] 注册成功！您的读者 ID = %d（可用 ID 或用户名 + 密码登录）\n", new_id);
    } else {
        printf("[失败] %s\n", lib_error_str(err));
    }
}

static void handle_list_members(SqliteStore *store) {
    Member members[CLI_BUF_CAP];
    size_t n = app_list_members(store, members, CLI_BUF_CAP);
    if (n == 0) {
        printf("（当前暂无注册读者）\n");
        return;
    }
    printf("\n=== 注册读者列表（共 %zu 人）===\n", n);
    printf("----------------------------------------\n");
    for (size_t i = 0; i < n; i++) {
        printf("[读者 ID: %d] 用户名: %s | 电话: %s\n",
               members[i].id, members[i].name, members[i].phone);
    }
    printf("----------------------------------------\n");
}

static void handle_update_member(SqliteStore *store) {
    int member_id = 0;
    char name[48], phone[24];
    if (!read_int("请输入要修改的读者 ID: ", &member_id) ||
        !read_line("请输入新用户名（姓名）: ", name, sizeof(name)) ||
        !read_line("请输入新电话: ", phone, sizeof(phone))) {
        printf("[提示] 输入格式无效。\n");
        return;
    }
    LibError err = app_update_member(store, member_id, name, phone);
    if (err == LIB_OK) {
        printf("[成功] 读者信息修改成功！\n");
    } else {
        printf("[失败] %s\n", lib_error_str(err));
    }
}

static void handle_delete_member(SqliteStore *store) {
    int member_id = 0;
    if (!read_int("请输入要删除的读者 ID: ", &member_id)) {
        printf("[提示] 请输入有效的读者 ID。\n");
        return;
    }
    LibError err = app_delete_member(store, member_id);
    if (err == LIB_OK) {
        printf("[成功] 读者已删除！\n");
    } else {
        printf("[失败] %s\n", lib_error_str(err));
    }
}

static void handle_borrow_with_member(SqliteStore *store, int member_id) {
    int book_id = 0;
    if (!read_int("请输入图书 ID: ", &book_id)) {
        printf("[提示] 请输入有效的图书 ID。\n");
        return;
    }
    int loan_id = 0;
    LibError err = app_borrow_book(store, book_id, member_id, &loan_id);
    if (err == LIB_OK) {
        printf("[成功] 借书成功！借阅记录编号 = %d\n", loan_id);
    } else {
        printf("[失败] %s\n", lib_error_str(err));
    }
}

static void handle_renew_with_member(SqliteStore *store, int member_id) {
    int book_id = 0;
    if (!read_int("请输入要续借的图书 ID: ", &book_id)) {
        printf("[提示] 请输入有效的图书 ID。\n");
        return;
    }
    LibError err = app_renew_book(store, book_id, member_id);
    if (err == LIB_OK) {
        printf("[成功] 续借成功！借期已延长 15 天。\n");
    } else {
        printf("[失败] %s\n", lib_error_str(err));
    }
}

static void handle_return_with_member(SqliteStore *store, int member_id) {
    int book_id = 0;
    if (!read_int("请输入要归还的图书 ID: ", &book_id)) {
        printf("[提示] 请输入有效的图书 ID。\n");
        return;
    }
    LibError err = app_return_book(store, book_id, member_id);
    if (err == LIB_OK) {
        printf("[成功] 还书成功！\n");
    } else {
        printf("[失败] %s\n", lib_error_str(err));
    }
}

static void handle_admin_borrow(SqliteStore *store) {
    int member_id = 0;
    if (!read_int("请输入读者 ID: ", &member_id)) {
        printf("[提示] 请输入有效的读者 ID。\n");
        return;
    }
    handle_borrow_with_member(store, member_id);
}

static void handle_admin_renew(SqliteStore *store) {
    int member_id = 0;
    if (!read_int("请输入读者 ID: ", &member_id)) {
        printf("[提示] 请输入有效的读者 ID。\n");
        return;
    }
    handle_renew_with_member(store, member_id);
}

static void handle_admin_return(SqliteStore *store) {
    int member_id = 0;
    if (!read_int("请输入读者 ID: ", &member_id)) {
        printf("[提示] 请输入有效的读者 ID。\n");
        return;
    }
    handle_return_with_member(store, member_id);
}

static void handle_stats(SqliteStore *store) {
    LibraryStats s = app_get_stats(store);
    double rate = s.total_copies > 0 ? (100.0 * s.borrowed_copies / s.total_copies) : 0.0;
    printf("\n=== 馆藏与借阅统计 ===\n");
    printf("馆藏图书种数   : %zu 种\n", s.book_titles);
    printf("馆藏图书总册数 : %d 册\n", s.total_copies);
    printf("当前在馆可借   : %d 册\n", s.available_copies);
    printf("当前已借出     : %d 册（借出率 %.1f%%）\n", s.borrowed_copies, rate);
    printf("历史累计借阅   : %d 人次\n", s.total_borrow_events);
}

static void handle_change_my_password(SqliteStore *store, int member_id) {
    char old_pwd[32], new_pwd[32];
    if (!read_line("请输入原密码: ", old_pwd, sizeof(old_pwd)) ||
        !read_line("请输入新密码: ", new_pwd, sizeof(new_pwd))) {
        printf("[提示] 输入格式无效。\n");
        return;
    }
    LibError err = app_change_member_password(store, member_id, old_pwd, new_pwd);
    if (err == LIB_OK) {
        printf("[成功] 密码修改成功！\n");
    } else {
        printf("[失败] %s\n", lib_error_str(err));
    }
}

/* ==================== 角色主菜单与登录门户 ==================== */

/* 返回 true 表示“退出登录切换账号”，false 表示“退出整个程序” */
static bool run_admin_menu(SqliteStore *store, const AuthSession *session) {
    while (1) {
        printf("\n====== 图书管理系统【管理员：%s】======\n", session->display_name);
        printf(" 【图书管理】\n");
        printf("  1. 新书入库            2. 查看全部图书\n");
        printf("  3. 搜索图书            4. 热门图书排行（快排）\n");
        printf("  5. 修改图书信息        6. 删除图书\n");
        printf(" 【读者管理】\n");
        printf("  7. 注册读者（设密码）  8. 查看全部读者\n");
        printf("  9. 修改读者信息       10. 删除读者\n");
        printf(" 【借还与统计】\n");
        printf(" 11. 办理借书           12. 办理续借（+15天）\n");
        printf(" 13. 办理还书           14. 查看全部借阅记录\n");
        printf(" 15. 馆藏统计           99. 退出登录（切换账号）\n");
        printf("  0. 退出系统\n");
        printf("==============================================\n");

        int choice = -1;
        if (!read_int("请选择操作编号: ", &choice)) {
            return false;
        }
        if (choice == 0) {
            return false;
        }
        if (choice == 99) {
            printf("已退出管理员登录。\n");
            return true;
        }

        switch (choice) {
            case 1:  handle_add_book(store);             break;
            case 2:  handle_list_books(store);           break;
            case 3:  handle_search_books(store);         break;
            case 4:  handle_popular_books(store);        break;
            case 5:  handle_update_book(store);          break;
            case 6:  handle_delete_book(store);          break;
            case 7:  handle_register_member_flow(store); break;
            case 8:  handle_list_members(store);         break;
            case 9:  handle_update_member(store);        break;
            case 10: handle_delete_member(store);        break;
            case 11: handle_admin_borrow(store);         break;
            case 12: handle_admin_renew(store);          break;
            case 13: handle_admin_return(store);         break;
            case 14: {
                Loan loans[CLI_BUF_CAP];
                print_loans(loans, app_list_loans(store, loans, CLI_BUF_CAP));
                break;
            }
            case 15: handle_stats(store);                break;
            default: printf("[提示] 无效的操作编号。\n");  break;
        }
    }
}

static bool run_user_menu(SqliteStore *store, const AuthSession *session) {
    while (1) {
        printf("\n====== 图书管理系统【用户：%s (ID:%d)】======\n",
               session->display_name, session->user_id);
        printf("  1. 查看全部图书        2. 搜索图书\n");
        printf("  3. 热门图书排行        4. 我要借书\n");
        printf("  5. 我要续借（+15天）   6. 我要还书\n");
        printf("  7. 我的借阅记录        8. 修改我的密码\n");
        printf("  9. 退出登录（切换账号）0. 退出系统\n");
        printf("==============================================\n");

        int choice = -1;
        if (!read_int("请选择操作编号: ", &choice)) {
            return false;
        }
        if (choice == 0) {
            return false;
        }
        if (choice == 9) {
            printf("已退出用户登录。\n");
            return true;
        }

        switch (choice) {
            case 1: handle_list_books(store);                           break;
            case 2: handle_search_books(store);                         break;
            case 3: handle_popular_books(store);                        break;
            case 4: handle_borrow_with_member(store, session->user_id); break;
            case 5: handle_renew_with_member(store, session->user_id);  break;
            case 6: handle_return_with_member(store, session->user_id); break;
            case 7: {
                Loan loans[CLI_BUF_CAP];
                size_t n = app_list_loans_by_member(store, session->user_id, loans, CLI_BUF_CAP);
                print_loans(loans, n);
                break;
            }
            case 8: handle_change_my_password(store, session->user_id); break;
            default: printf("[提示] 无效的操作编号。\n");                  break;
        }
    }
}

void cli_run(SqliteStore *store) {
    while (1) {
        printf("\n========== 欢迎使用图书借阅管理系统（请先登录）==========\n");
        printf("  1. 普通用户登录（示例：张三 / 123456）\n");
        printf("  2. 普通用户注册（自设登录密码）\n");
        printf("  3. 管理员登录  （默认：admin / admin123）\n");
        printf("  0. 退出系统\n");
        printf("========================================================\n");

        int choice = -1;
        if (!read_int("请选择: ", &choice) || choice == 0) {
            printf("感谢使用图书借阅管理系统，再见！\n");
            break;
        }

        if (choice == 1) {
            char acc[48], pwd[32];
            if (!read_line("请输入用户名或读者 ID: ", acc, sizeof(acc)) ||
                !read_line("请输入密码: ", pwd, sizeof(pwd))) {
                break;
            }
            AuthSession session;
            LibError err = app_login_user(store, acc, pwd, &session);
            if (err == LIB_OK) {
                printf("[成功] 登录成功！欢迎您，%s\n", session.display_name);
                if (!run_user_menu(store, &session)) {
                    printf("感谢使用图书借阅管理系统，再见！\n");
                    break;
                }
            } else {
                printf("[登录失败] %s\n", lib_error_str(err));
            }
        } else if (choice == 2) {
            handle_register_member_flow(store);
        } else if (choice == 3) {
            char user[32], pwd[32];
            if (!read_line("请输入管理员账号: ", user, sizeof(user)) ||
                !read_line("请输入管理员密码: ", pwd, sizeof(pwd))) {
                break;
            }
            AuthSession session;
            LibError err = app_login_admin(store, user, pwd, &session);
            if (err == LIB_OK) {
                printf("[成功] 管理员登录成功！\n");
                if (!run_admin_menu(store, &session)) {
                    printf("感谢使用图书借阅管理系统，再见！\n");
                    break;
                }
            } else {
                printf("[登录失败] %s\n", lib_error_str(err));
            }
        } else {
            printf("[提示] 无效的选择。\n");
        }
    }
}
