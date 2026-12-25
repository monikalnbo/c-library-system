/*
 * GUI 版程序主入口（Main）与内置测试
 * 复用 domain.c / sqlite_repo.c / app.c，仅将表现层从 cli.c 替换为 Win32 gui.c。
 */

#include <assert.h>
#include <sqlite3.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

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

typedef struct SqliteStore {
    sqlite3 *db;
} SqliteStore;

extern LibError db_open(SqliteStore *store, const char *db_path);
extern void db_close(SqliteStore *store);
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
extern LibError app_borrow_book(SqliteStore *store, int book_id, int member_id, int *out_loan_id);
extern LibError app_renew_book(SqliteStore *store, int book_id, int member_id);
extern LibError app_return_book(SqliteStore *store, int book_id, int member_id);
extern size_t app_list_loans(SqliteStore *store, Loan *out_loans, size_t max_count);
extern size_t app_list_loans_by_member(SqliteStore *store, int member_id, Loan *out_loans, size_t max_count);
extern void gui_run(SqliteStore *store);

static void run_all_tests(void) {
    SqliteStore s1;
    assert(db_open(&s1, ":memory:") == LIB_OK);

    int book_id = 0, m1 = 0, m2 = 0;
    assert(app_register_book(&s1, "978-0131103627", "C Programming", "K&R", 1, &book_id) == LIB_OK);
    assert(app_register_member(&s1, "Alice", "13800010001", "pass1", &m1) == LIB_OK);
    assert(app_register_member(&s1, "Bob", "13800010002", "pass2", &m2) == LIB_OK);

    AuthSession ses;
    assert(app_login_user(&s1, "Alice", "bad", &ses) == LIB_ERR_AUTH);
    assert(app_login_user(&s1, "Alice", "pass1", &ses) == LIB_OK && ses.user_id == m1);
    assert(app_login_admin(&s1, "admin", "admin123", &ses) == LIB_OK && ses.role == ROLE_ADMIN);

    assert(app_borrow_book(&s1, book_id, 999, NULL) == LIB_ERR_NOT_FOUND);
    assert(app_borrow_book(&s1, book_id, m1, NULL) == LIB_OK);
    assert(app_renew_book(&s1, book_id, m1) == LIB_OK);
    assert(app_renew_book(&s1, book_id, m1) == LIB_ERR_ALREADY_RENEWED);
    assert(app_borrow_book(&s1, book_id, m2, NULL) == LIB_ERR_NO_COPIES);
    assert(app_delete_book(&s1, book_id) == LIB_ERR_IN_USE);
    assert(app_delete_member(&s1, m1) == LIB_ERR_IN_USE);
    assert(app_return_book(&s1, book_id, m1) == LIB_OK);
    assert(app_update_book(&s1, book_id, "978-0131103627", "C Programming 2e", "K&R", 2) == LIB_OK);

    Book ranked[4];
    assert(app_get_popular_books(&s1, ranked, 4) == 1 && ranked[0].borrow_count == 1);

    assert(app_delete_book(&s1, book_id) == LIB_OK);
    assert(app_update_member(&s1, m2, "Bob New", "13800019999") == LIB_OK);
    assert(app_delete_member(&s1, m2) == LIB_OK);
    db_close(&s1);

    printf("GUI backend tests passed!\n");
}

static void seed_if_empty(SqliteStore *store) {
    Book books[1];
    if (app_list_books(store, books, 1) == 0) {
        app_register_book(store, "978-0131103627", "C程序设计语言", "K & R", 3, NULL);
        app_register_book(store, "978-0321125217", "领域驱动设计", "Eric Evans", 2, NULL);
        app_register_book(store, "978-0201896831", "算法（C语言实现）", "Robert Sedgewick", 2, NULL);
    }

    Member members[1];
    if (app_list_members(store, members, 1) == 0) {
        app_register_member(store, "张三", "13800000001", "123456", NULL);
        app_register_member(store, "李四", "13800000002", "123456", NULL);
    }
}

int main(int argc, char *argv[]) {
    if (argc > 1 && strcmp(argv[1], "--test") == 0) {
        run_all_tests();
        return 0;
    }

    SqliteStore store;
    if (db_open(&store, "library.db") != LIB_OK) {
        MessageBoxW(NULL, L"无法打开 SQLite 数据库 library.db", L"致命错误", MB_OK | MB_ICONERROR);
        return 1;
    }

    seed_if_empty(&store);
    gui_run(&store);

    db_close(&store);
    return 0;
}
