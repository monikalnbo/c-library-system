/*
 * 程序主入口（Main）与内置测试
 * 仅使用编译器自带头文件，无任何自定义 .h 头文件。
 */

#include <assert.h>
#include <sqlite3.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#endif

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
extern LibError app_change_member_password(SqliteStore *store, int member_id, const char *old_pwd, const char *new_pwd);
extern LibError app_borrow_book(SqliteStore *store, int book_id, int member_id, int *out_loan_id);
extern LibError app_renew_book(SqliteStore *store, int book_id, int member_id);
extern LibError app_return_book(SqliteStore *store, int book_id, int member_id);
extern size_t app_list_loans(SqliteStore *store, Loan *out_loans, size_t max_count);
extern size_t app_list_loans_by_member(SqliteStore *store, int member_id, Loan *out_loans, size_t max_count);
extern void cli_run(SqliteStore *store);

static void run_all_tests(void) {
    /* 1. 登录、权限与借还增删改查测试 */
    SqliteStore s1;
    assert(db_open(&s1, ":memory:") == LIB_OK);

    int book_id = 0, m1 = 0, m2 = 0;
    assert(app_register_book(&s1, "978-0131103627", "C Programming", "K&R", 1, &book_id) == LIB_OK);
    assert(app_register_member(&s1, "Alice", "13800010001", "pass1", &m1) == LIB_OK);
    assert(app_register_member(&s1, "Bob", "13800010002", "pass2", &m2) == LIB_OK);
    assert(app_register_member(&s1, "Alice", "13800010009", "pass9", NULL) == LIB_ERR_ALREADY_EXISTS);

    AuthSession ses;
    assert(app_login_user(&s1, "Alice", "wrong", &ses) == LIB_ERR_AUTH);
    assert(app_login_user(&s1, "Alice", "pass1", &ses) == LIB_OK);
    assert(ses.role == ROLE_USER && ses.user_id == m1);
    assert(app_login_user(&s1, "2", "pass2", &ses) == LIB_OK && ses.user_id == m2);
    assert(app_login_admin(&s1, "admin", "bad", &ses) == LIB_ERR_AUTH);
    assert(app_login_admin(&s1, "admin", "admin123", &ses) == LIB_OK && ses.role == ROLE_ADMIN);

    assert(app_change_member_password(&s1, m1, "wrong", "newp") == LIB_ERR_AUTH);
    assert(app_change_member_password(&s1, m1, "pass1", "newp") == LIB_OK);
    assert(app_login_user(&s1, "Alice", "newp", &ses) == LIB_OK);

    assert(app_borrow_book(&s1, book_id, 999, NULL) == LIB_ERR_NOT_FOUND);
    assert(app_borrow_book(&s1, book_id, m1, NULL) == LIB_OK);
    assert(app_renew_book(&s1, book_id, m1) == LIB_OK);
    assert(app_renew_book(&s1, book_id, m1) == LIB_ERR_ALREADY_RENEWED);
    assert(app_borrow_book(&s1, book_id, m2, NULL) == LIB_ERR_NO_COPIES);
    assert(app_borrow_book(&s1, book_id, m1, NULL) == LIB_ERR_ALREADY_EXISTS);
    assert(app_return_book(&s1, book_id, m1) == LIB_OK);
    assert(app_borrow_book(&s1, book_id, m2, NULL) == LIB_OK);

    int b2 = 0, b3 = 0, b4 = 0, b5 = 0;
    assert(app_register_book(&s1, "ISBN-2", "Book 2", "A", 1, &b2) == LIB_OK);
    assert(app_register_book(&s1, "ISBN-3", "Book 3", "B", 1, &b3) == LIB_OK);
    assert(app_register_book(&s1, "ISBN-4", "Book 4", "C", 1, &b4) == LIB_OK);
    assert(app_register_book(&s1, "ISBN-5", "Book 5", "D", 1, &b5) == LIB_OK);
    assert(app_borrow_book(&s1, b2, m1, NULL) == LIB_OK);
    assert(app_borrow_book(&s1, b3, m1, NULL) == LIB_OK);
    assert(app_borrow_book(&s1, b4, m1, NULL) == LIB_OK);
    assert(app_borrow_book(&s1, b5, m1, NULL) == LIB_ERR_BORROW_LIMIT);

    Loan m1_loans[10];
    assert(app_list_loans_by_member(&s1, m1, m1_loans, 10) == 4);

    assert(app_update_book(&s1, b2, "ISBN-2X", "Book 2 New", "A2", 2) == LIB_OK);
    assert(app_update_book(&s1, b2, "ISBN-2X", "Book 2 New", "A2", 0) == LIB_ERR_INVALID_ARG);
    assert(app_delete_book(&s1, b2) == LIB_ERR_IN_USE);
    assert(app_delete_member(&s1, m1) == LIB_ERR_IN_USE);
    assert(app_return_book(&s1, b2, m1) == LIB_OK);
    assert(app_delete_book(&s1, b2) == LIB_OK);
    assert(app_update_member(&s1, m2, "Bob New", "13800019999") == LIB_OK);
    assert(app_delete_member(&s1, m2) == LIB_ERR_IN_USE);
    assert(app_return_book(&s1, book_id, m2) == LIB_OK);
    assert(app_delete_member(&s1, m2) == LIB_OK);
    db_close(&s1);

    /* 2. 搜索、快排与统计测试 */
    SqliteStore s2;
    assert(db_open(&s2, ":memory:") == LIB_OK);
    int r1 = 0, r2 = 0, k1 = 0, k2 = 0, k3 = 0;
    assert(app_register_member(&s2, "Dave", "13800010004", "111", &r1) == LIB_OK);
    assert(app_register_member(&s2, "Eve", "13800010005", "222", &r2) == LIB_OK);
    assert(app_register_book(&s2, "ISBN-1", "The C Programming Language", "Kernighan", 3, &k1) == LIB_OK);
    assert(app_register_book(&s2, "ISBN-2", "Domain-Driven Design", "Eric Evans", 3, &k2) == LIB_OK);
    assert(app_register_book(&s2, "ISBN-3", "Algorithms in C", "Robert Sedgewick", 3, &k3) == LIB_OK);

    assert(app_borrow_book(&s2, k2, r1, NULL) == LIB_OK);
    assert(app_borrow_book(&s2, k2, r2, NULL) == LIB_OK);
    assert(app_borrow_book(&s2, k3, r1, NULL) == LIB_OK);

    Book matches[10];
    assert(app_search_books(&s2, "c prog", matches, 10) == 1 && matches[0].id == k1);
    assert(app_search_books(&s2, "EVANS", matches, 10) == 1 && matches[0].id == k2);

    Book ranked[10];
    assert(app_get_popular_books(&s2, ranked, 10) == 3);
    assert(ranked[0].id == k2 && ranked[0].borrow_count == 2);
    assert(ranked[1].id == k3 && ranked[1].borrow_count == 1);
    assert(ranked[2].id == k1 && ranked[2].borrow_count == 0);

    LibraryStats st = app_get_stats(&s2);
    assert(st.book_titles == 3 && st.total_copies == 9 && st.borrowed_copies == 3);
    db_close(&s2);

    /* 3. 文件持久化往返测试 */
    const char *test_db = "build/test_persistence.db";
    remove(test_db);
    {
        SqliteStore fs;
        assert(db_open(&fs, test_db) == LIB_OK);
        int bid = 0, mid = 0;
        assert(app_register_book(&fs, "978-111", "SQLite 实战", "作者", 2, &bid) == LIB_OK);
        assert(app_register_member(&fs, "王五", "13900001111", "pwd5", &mid) == LIB_OK);
        assert(app_borrow_book(&fs, bid, mid, NULL) == LIB_OK);
        assert(app_renew_book(&fs, bid, mid) == LIB_OK);
        db_close(&fs);
    }
    {
        SqliteStore fs;
        assert(db_open(&fs, test_db) == LIB_OK);
        AuthSession s;
        assert(app_login_user(&fs, "王五", "pwd5", &s) == LIB_OK);
        Book bs[4];
        Loan ls[4];
        assert(app_list_books(&fs, bs, 4) == 1 && bs[0].available_copies == 1 && bs[0].borrow_count == 1);
        assert(app_list_loans(&fs, ls, 4) == 1 && ls[0].days_limit == 45 && ls[0].renewed);
        db_close(&fs);
    }
    remove(test_db);

    printf("All domain, auth, application, and SQLite tests passed!\n");
}

static void init_console_utf8(void) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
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
    init_console_utf8();

    if (argc > 1 && strcmp(argv[1], "--test") == 0) {
        run_all_tests();
        return 0;
    }

    SqliteStore store;
    if (db_open(&store, "library.db") != LIB_OK) {
        printf("[致命错误] 无法打开 SQLite 数据库 library.db\n");
        return 1;
    }

    seed_if_empty(&store);
    cli_run(&store);

    db_close(&store);
    return 0;
}
