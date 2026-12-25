/*
 * 第 3 层：应用层（Application）
 * 包含：把领域规则和数据库操作串起来的业务用例函数。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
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

typedef struct AuthSession {
    UserRole role;
    int user_id;
    char display_name[48];
} AuthSession;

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

typedef struct SqliteStore SqliteStore;

/* 引用 domain.c 和 sqlite_repo.c 的函数 */
extern LibError book_init(Book *book, int id, const char *isbn, const char *title, const char *author, int total_copies);
extern LibError book_borrow_one(Book *book);
extern LibError book_return_one(Book *book);
extern LibError book_update(Book *book, const char *isbn, const char *title, const char *author, int new_total_copies);
extern LibError book_can_delete(const Book *book);
extern LibError member_init(Member *member, int id, const char *name, const char *phone, const char *password);
extern LibError member_update(Member *member, const char *name, const char *phone);
extern LibError member_change_password(Member *member, const char *old_pwd, const char *new_pwd);
extern bool member_verify_password(const Member *member, const char *password);
extern LibError loan_init(Loan *loan, int loan_id, int book_id, int member_id, int days_limit);
extern LibError loan_renew(Loan *loan, int extra_days);
extern LibError loan_mark_returned(Loan *loan);
extern size_t book_search_by_keyword(const Book *books, size_t count, const char *keyword, Book *out_matches, size_t max_matches);
extern void book_sort_by_popularity(Book *books, size_t count);
extern LibraryStats book_compute_stats(const Book *books, size_t count);

extern int db_next_id(SqliteStore *store, const char *sql);
extern LibError db_save_book(SqliteStore *store, const Book *book);
extern LibError db_delete_book(SqliteStore *store, int book_id);
extern LibError db_find_book(SqliteStore *store, int book_id, Book *out_book);
extern size_t db_list_books(SqliteStore *store, Book *out_books, size_t max_count);
extern LibError db_save_member(SqliteStore *store, const Member *member);
extern LibError db_delete_member(SqliteStore *store, int member_id);
extern LibError db_find_member(SqliteStore *store, int member_id, Member *out_member);
extern LibError db_find_member_by_name(SqliteStore *store, const char *name, Member *out_member);
extern bool db_verify_admin(SqliteStore *store, const char *username, const char *password);
extern size_t db_list_members(SqliteStore *store, Member *out_members, size_t max_count);
extern LibError db_save_loan(SqliteStore *store, const Loan *loan);
extern LibError db_find_active_loan(SqliteStore *store, int book_id, int member_id, Loan *out_loan);
extern int db_count_active_loans_by_member(SqliteStore *store, int member_id);
extern size_t db_list_loans(SqliteStore *store, Loan *out_loans, size_t max_count);

#define MAX_ACTIVE_LOANS_PER_MEMBER 3
#define DEFAULT_LOAN_DAYS           30
#define RENEW_EXTRA_DAYS            15
#define QUERY_BUF_CAP               256

LibError app_register_book(SqliteStore *store,
                           const char *isbn,
                           const char *title,
                           const char *author,
                           int copies,
                           int *out_book_id) {
    int new_id = db_next_id(store, "SELECT COALESCE(MAX(id), 0) + 1 FROM books;");
    Book book;
    LibError err = book_init(&book, new_id, isbn, title, author, copies);
    if (err != LIB_OK) {
        return err;
    }
    err = db_save_book(store, &book);
    if (err == LIB_OK && out_book_id != NULL) {
        *out_book_id = new_id;
    }
    return err;
}

size_t app_list_books(SqliteStore *store, Book *out_books, size_t max_count) {
    return db_list_books(store, out_books, max_count);
}

LibError app_update_book(SqliteStore *store,
                         int book_id,
                         const char *isbn,
                         const char *title,
                         const char *author,
                         int new_total_copies) {
    if (book_id <= 0) {
        return LIB_ERR_INVALID_ARG;
    }
    Book book;
    LibError err = db_find_book(store, book_id, &book);
    if (err != LIB_OK) {
        return err;
    }
    err = book_update(&book, isbn, title, author, new_total_copies);
    if (err != LIB_OK) {
        return err;
    }
    return db_save_book(store, &book);
}

LibError app_delete_book(SqliteStore *store, int book_id) {
    if (book_id <= 0) {
        return LIB_ERR_INVALID_ARG;
    }
    Book book;
    LibError err = db_find_book(store, book_id, &book);
    if (err != LIB_OK) {
        return err;
    }
    err = book_can_delete(&book);
    if (err != LIB_OK) {
        return err;
    }
    return db_delete_book(store, book_id);
}

size_t app_search_books(SqliteStore *store,
                        const char *keyword,
                        Book *out_books,
                        size_t max_count) {
    Book all_books[QUERY_BUF_CAP];
    size_t total = db_list_books(store, all_books, QUERY_BUF_CAP);
    return book_search_by_keyword(all_books, total, keyword, out_books, max_count);
}

size_t app_get_popular_books(SqliteStore *store, Book *out_books, size_t max_count) {
    Book all_books[QUERY_BUF_CAP];
    size_t total = db_list_books(store, all_books, QUERY_BUF_CAP);
    book_sort_by_popularity(all_books, total);

    size_t n = total < max_count ? total : max_count;
    for (size_t i = 0; i < n; i++) {
        out_books[i] = all_books[i];
    }
    return n;
}

LibraryStats app_get_stats(SqliteStore *store) {
    Book all_books[QUERY_BUF_CAP];
    size_t total = db_list_books(store, all_books, QUERY_BUF_CAP);
    return book_compute_stats(all_books, total);
}

LibError app_register_member(SqliteStore *store,
                             const char *name,
                             const char *phone,
                             const char *password,
                             int *out_member_id) {
    if (name == NULL || name[0] == '\0') {
        return LIB_ERR_INVALID_ARG;
    }
    Member dup;
    if (db_find_member_by_name(store, name, &dup) == LIB_OK) {
        return LIB_ERR_ALREADY_EXISTS;
    }

    int new_id = db_next_id(store, "SELECT COALESCE(MAX(id), 0) + 1 FROM members;");
    Member member;
    LibError err = member_init(&member, new_id, name, phone, password);
    if (err != LIB_OK) {
        return err;
    }
    err = db_save_member(store, &member);
    if (err == LIB_OK && out_member_id != NULL) {
        *out_member_id = new_id;
    }
    return err;
}

LibError app_login_user(SqliteStore *store,
                        const char *account,
                        const char *password,
                        AuthSession *out_session) {
    if (account == NULL || account[0] == '\0' || password == NULL || out_session == NULL) {
        return LIB_ERR_INVALID_ARG;
    }

    Member m;
    LibError err = LIB_ERR_NOT_FOUND;
    int maybe_id = atoi(account);
    if (maybe_id > 0 && strspn(account, "0123456789") == strlen(account)) {
        err = db_find_member(store, maybe_id, &m);
    } else {
        err = db_find_member_by_name(store, account, &m);
    }

    if (err != LIB_OK || !member_verify_password(&m, password)) {
        return LIB_ERR_AUTH;
    }

    out_session->role = ROLE_USER;
    out_session->user_id = m.id;
    strncpy(out_session->display_name, m.name, sizeof(out_session->display_name) - 1);
    out_session->display_name[sizeof(out_session->display_name) - 1] = '\0';
    return LIB_OK;
}

LibError app_login_admin(SqliteStore *store,
                         const char *username,
                         const char *password,
                         AuthSession *out_session) {
    if (username == NULL || username[0] == '\0' || password == NULL || out_session == NULL) {
        return LIB_ERR_INVALID_ARG;
    }
    if (!db_verify_admin(store, username, password)) {
        return LIB_ERR_AUTH;
    }
    out_session->role = ROLE_ADMIN;
    out_session->user_id = 0;
    strncpy(out_session->display_name, username, sizeof(out_session->display_name) - 1);
    out_session->display_name[sizeof(out_session->display_name) - 1] = '\0';
    return LIB_OK;
}

LibError app_change_member_password(SqliteStore *store,
                                    int member_id,
                                    const char *old_pwd,
                                    const char *new_pwd) {
    if (member_id <= 0) {
        return LIB_ERR_INVALID_ARG;
    }
    Member m;
    LibError err = db_find_member(store, member_id, &m);
    if (err != LIB_OK) {
        return err;
    }
    err = member_change_password(&m, old_pwd, new_pwd);
    if (err != LIB_OK) {
        return err;
    }
    return db_save_member(store, &m);
}

size_t app_list_members(SqliteStore *store, Member *out_members, size_t max_count) {
    return db_list_members(store, out_members, max_count);
}

LibError app_update_member(SqliteStore *store, int member_id, const char *name, const char *phone) {
    if (member_id <= 0) {
        return LIB_ERR_INVALID_ARG;
    }
    Member member;
    LibError err = db_find_member(store, member_id, &member);
    if (err != LIB_OK) {
        return err;
    }
    err = member_update(&member, name, phone);
    if (err != LIB_OK) {
        return err;
    }
    return db_save_member(store, &member);
}

LibError app_delete_member(SqliteStore *store, int member_id) {
    if (member_id <= 0) {
        return LIB_ERR_INVALID_ARG;
    }
    Member member;
    LibError err = db_find_member(store, member_id, &member);
    if (err != LIB_OK) {
        return err;
    }
    if (db_count_active_loans_by_member(store, member_id) > 0) {
        return LIB_ERR_IN_USE;
    }
    return db_delete_member(store, member_id);
}

LibError app_borrow_book(SqliteStore *store, int book_id, int member_id, int *out_loan_id) {
    if (book_id <= 0 || member_id <= 0) {
        return LIB_ERR_INVALID_ARG;
    }

    Member member;
    LibError err = db_find_member(store, member_id, &member);
    if (err != LIB_OK) {
        return err;
    }

    if (db_count_active_loans_by_member(store, member_id) >= MAX_ACTIVE_LOANS_PER_MEMBER) {
        return LIB_ERR_BORROW_LIMIT;
    }

    Loan existing;
    if (db_find_active_loan(store, book_id, member_id, &existing) == LIB_OK) {
        return LIB_ERR_ALREADY_EXISTS;
    }

    Book book;
    err = db_find_book(store, book_id, &book);
    if (err != LIB_OK) {
        return err;
    }

    err = book_borrow_one(&book);
    if (err != LIB_OK) {
        return err;
    }

    int new_loan_id = db_next_id(store, "SELECT COALESCE(MAX(loan_id), 0) + 1 FROM loans;");
    Loan loan;
    err = loan_init(&loan, new_loan_id, book_id, member_id, DEFAULT_LOAN_DAYS);
    if (err != LIB_OK) {
        return err;
    }

    err = db_save_book(store, &book);
    if (err != LIB_OK) {
        return err;
    }

    err = db_save_loan(store, &loan);
    if (err == LIB_OK && out_loan_id != NULL) {
        *out_loan_id = new_loan_id;
    }
    return err;
}

LibError app_renew_book(SqliteStore *store, int book_id, int member_id) {
    if (book_id <= 0 || member_id <= 0) {
        return LIB_ERR_INVALID_ARG;
    }
    Loan loan;
    LibError err = db_find_active_loan(store, book_id, member_id, &loan);
    if (err != LIB_OK) {
        return err;
    }
    err = loan_renew(&loan, RENEW_EXTRA_DAYS);
    if (err != LIB_OK) {
        return err;
    }
    return db_save_loan(store, &loan);
}

LibError app_return_book(SqliteStore *store, int book_id, int member_id) {
    if (book_id <= 0 || member_id <= 0) {
        return LIB_ERR_INVALID_ARG;
    }
    Loan loan;
    LibError err = db_find_active_loan(store, book_id, member_id, &loan);
    if (err != LIB_OK) {
        return err;
    }
    Book book;
    err = db_find_book(store, book_id, &book);
    if (err != LIB_OK) {
        return err;
    }
    err = loan_mark_returned(&loan);
    if (err != LIB_OK) {
        return err;
    }
    err = book_return_one(&book);
    if (err != LIB_OK) {
        return err;
    }
    err = db_save_loan(store, &loan);
    if (err != LIB_OK) {
        return err;
    }
    return db_save_book(store, &book);
}

size_t app_list_loans(SqliteStore *store, Loan *out_loans, size_t max_count) {
    return db_list_loans(store, out_loans, max_count);
}

size_t app_list_loans_by_member(SqliteStore *store, int member_id, Loan *out_loans, size_t max_count) {
    Loan all_loans[QUERY_BUF_CAP];
    size_t total = db_list_loans(store, all_loans, QUERY_BUF_CAP);
    size_t n = 0;
    for (size_t i = 0; i < total && n < max_count; i++) {
        if (all_loans[i].member_id == member_id) {
            out_loans[n++] = all_loans[i];
        }
    }
    return n;
}
