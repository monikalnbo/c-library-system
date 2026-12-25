/*
 * 第 2 层：基础设施层（Infrastructure）
 * 包含：SQLite 数据库打开/建表/关闭，以及图书、读者、借阅记录的增删改查。
 */

#include <sqlite3.h>
#include <stdbool.h>
#include <stddef.h>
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

typedef struct SqliteStore {
    sqlite3 *db;
} SqliteStore;

static void copy_col_text(sqlite3_stmt *stmt, int col, char *dst, size_t dst_size) {
    if (dst_size == 0) {
        return;
    }
    const unsigned char *txt = sqlite3_column_text(stmt, col);
    if (txt == NULL) {
        dst[0] = '\0';
        return;
    }
    strncpy(dst, (const char *)txt, dst_size - 1);
    dst[dst_size - 1] = '\0';
}

int db_next_id(SqliteStore *store, const char *sql) {
    sqlite3_stmt *stmt = NULL;
    int next_id = 1;
    if (sqlite3_prepare_v2(store->db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            next_id = sqlite3_column_int(stmt, 0);
        }
        sqlite3_finalize(stmt);
    }
    return next_id > 0 ? next_id : 1;
}

LibError db_open(SqliteStore *store, const char *db_path) {
    if (store == NULL || db_path == NULL || db_path[0] == '\0') {
        return LIB_ERR_INVALID_ARG;
    }
    store->db = NULL;
    if (sqlite3_open(db_path, &store->db) != SQLITE_OK) {
        if (store->db != NULL) {
            sqlite3_close(store->db);
            store->db = NULL;
        }
        return LIB_ERR_DB;
    }

    const char *schema_sql =
        "CREATE TABLE IF NOT EXISTS books ("
        "  id INTEGER PRIMARY KEY,"
        "  isbn TEXT NOT NULL,"
        "  title TEXT NOT NULL,"
        "  author TEXT NOT NULL,"
        "  total_copies INTEGER NOT NULL,"
        "  available_copies INTEGER NOT NULL,"
        "  borrow_count INTEGER NOT NULL DEFAULT 0"
        ");"
        "CREATE TABLE IF NOT EXISTS members ("
        "  id INTEGER PRIMARY KEY,"
        "  name TEXT NOT NULL,"
        "  phone TEXT NOT NULL,"
        "  password TEXT NOT NULL DEFAULT '123456'"
        ");"
        "CREATE TABLE IF NOT EXISTS admins ("
        "  id INTEGER PRIMARY KEY,"
        "  username TEXT NOT NULL UNIQUE,"
        "  password TEXT NOT NULL"
        ");"
        "CREATE TABLE IF NOT EXISTS loans ("
        "  loan_id INTEGER PRIMARY KEY,"
        "  book_id INTEGER NOT NULL,"
        "  member_id INTEGER NOT NULL,"
        "  days_limit INTEGER NOT NULL,"
        "  active INTEGER NOT NULL,"
        "  renewed INTEGER NOT NULL DEFAULT 0"
        ");";

    if (sqlite3_exec(store->db, schema_sql, NULL, NULL, NULL) != SQLITE_OK) {
        sqlite3_close(store->db);
        store->db = NULL;
        return LIB_ERR_DB;
    }

    /* 兼容旧版 library.db：若 members 表尚无 password 列则自动补齐，并确保存在默认管理员 admin/admin123 */
    sqlite3_exec(store->db, "ALTER TABLE members ADD COLUMN password TEXT NOT NULL DEFAULT '123456';",
                 NULL, NULL, NULL);
    sqlite3_exec(store->db, "INSERT OR IGNORE INTO admins (id, username, password) VALUES (1, 'admin', 'admin123');",
                 NULL, NULL, NULL);
    return LIB_OK;
}

void db_close(SqliteStore *store) {
    if (store != NULL && store->db != NULL) {
        sqlite3_close(store->db);
        store->db = NULL;
    }
}

LibError db_save_book(SqliteStore *store, const Book *book) {
    const char *sql =
        "INSERT OR REPLACE INTO books "
        "(id, isbn, title, author, total_copies, available_copies, borrow_count) "
        "VALUES (?, ?, ?, ?, ?, ?, ?);";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(store->db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return LIB_ERR_DB;
    }
    sqlite3_bind_int(stmt, 1, book->id);
    sqlite3_bind_text(stmt, 2, book->isbn, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, book->title, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, book->author, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 5, book->total_copies);
    sqlite3_bind_int(stmt, 6, book->available_copies);
    sqlite3_bind_int(stmt, 7, book->borrow_count);

    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE ? LIB_OK : LIB_ERR_DB;
}

LibError db_delete_book(SqliteStore *store, int book_id) {
    const char *sql = "DELETE FROM books WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(store->db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return LIB_ERR_DB;
    }
    sqlite3_bind_int(stmt, 1, book_id);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE ? LIB_OK : LIB_ERR_DB;
}

LibError db_find_book(SqliteStore *store, int book_id, Book *out_book) {
    const char *sql =
        "SELECT id, isbn, title, author, total_copies, available_copies, borrow_count "
        "FROM books WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(store->db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return LIB_ERR_DB;
    }
    sqlite3_bind_int(stmt, 1, book_id);

    LibError res = LIB_ERR_NOT_FOUND;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        out_book->id = sqlite3_column_int(stmt, 0);
        copy_col_text(stmt, 1, out_book->isbn, sizeof(out_book->isbn));
        copy_col_text(stmt, 2, out_book->title, sizeof(out_book->title));
        copy_col_text(stmt, 3, out_book->author, sizeof(out_book->author));
        out_book->total_copies = sqlite3_column_int(stmt, 4);
        out_book->available_copies = sqlite3_column_int(stmt, 5);
        out_book->borrow_count = sqlite3_column_int(stmt, 6);
        res = LIB_OK;
    }
    sqlite3_finalize(stmt);
    return res;
}

size_t db_list_books(SqliteStore *store, Book *out_books, size_t max_count) {
    const char *sql =
        "SELECT id, isbn, title, author, total_copies, available_copies, borrow_count "
        "FROM books ORDER BY id ASC;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(store->db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return 0;
    }
    size_t count = 0;
    while (count < max_count && sqlite3_step(stmt) == SQLITE_ROW) {
        Book *b = &out_books[count++];
        b->id = sqlite3_column_int(stmt, 0);
        copy_col_text(stmt, 1, b->isbn, sizeof(b->isbn));
        copy_col_text(stmt, 2, b->title, sizeof(b->title));
        copy_col_text(stmt, 3, b->author, sizeof(b->author));
        b->total_copies = sqlite3_column_int(stmt, 4);
        b->available_copies = sqlite3_column_int(stmt, 5);
        b->borrow_count = sqlite3_column_int(stmt, 6);
    }
    sqlite3_finalize(stmt);
    return count;
}

LibError db_save_member(SqliteStore *store, const Member *member) {
    const char *sql = "INSERT OR REPLACE INTO members (id, name, phone, password) VALUES (?, ?, ?, ?);";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(store->db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return LIB_ERR_DB;
    }
    sqlite3_bind_int(stmt, 1, member->id);
    sqlite3_bind_text(stmt, 2, member->name, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, member->phone, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, member->password, -1, SQLITE_TRANSIENT);

    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE ? LIB_OK : LIB_ERR_DB;
}

LibError db_delete_member(SqliteStore *store, int member_id) {
    const char *sql = "DELETE FROM members WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(store->db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return LIB_ERR_DB;
    }
    sqlite3_bind_int(stmt, 1, member_id);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE ? LIB_OK : LIB_ERR_DB;
}

LibError db_find_member(SqliteStore *store, int member_id, Member *out_member) {
    const char *sql = "SELECT id, name, phone, password FROM members WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(store->db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return LIB_ERR_DB;
    }
    sqlite3_bind_int(stmt, 1, member_id);

    LibError res = LIB_ERR_NOT_FOUND;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        out_member->id = sqlite3_column_int(stmt, 0);
        copy_col_text(stmt, 1, out_member->name, sizeof(out_member->name));
        copy_col_text(stmt, 2, out_member->phone, sizeof(out_member->phone));
        copy_col_text(stmt, 3, out_member->password, sizeof(out_member->password));
        res = LIB_OK;
    }
    sqlite3_finalize(stmt);
    return res;
}

LibError db_find_member_by_name(SqliteStore *store, const char *name, Member *out_member) {
    const char *sql = "SELECT id, name, phone, password FROM members WHERE name = ? LIMIT 1;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(store->db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return LIB_ERR_DB;
    }
    sqlite3_bind_text(stmt, 1, name, -1, SQLITE_TRANSIENT);

    LibError res = LIB_ERR_NOT_FOUND;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        out_member->id = sqlite3_column_int(stmt, 0);
        copy_col_text(stmt, 1, out_member->name, sizeof(out_member->name));
        copy_col_text(stmt, 2, out_member->phone, sizeof(out_member->phone));
        copy_col_text(stmt, 3, out_member->password, sizeof(out_member->password));
        res = LIB_OK;
    }
    sqlite3_finalize(stmt);
    return res;
}

bool db_verify_admin(SqliteStore *store, const char *username, const char *password) {
    const char *sql = "SELECT COUNT(*) FROM admins WHERE username = ? AND password = ?;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(store->db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return false;
    }
    sqlite3_bind_text(stmt, 1, username, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, password, -1, SQLITE_TRANSIENT);
    bool ok = false;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        ok = sqlite3_column_int(stmt, 0) > 0;
    }
    sqlite3_finalize(stmt);
    return ok;
}

size_t db_list_members(SqliteStore *store, Member *out_members, size_t max_count) {
    const char *sql = "SELECT id, name, phone, password FROM members ORDER BY id ASC;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(store->db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return 0;
    }
    size_t count = 0;
    while (count < max_count && sqlite3_step(stmt) == SQLITE_ROW) {
        Member *m = &out_members[count++];
        m->id = sqlite3_column_int(stmt, 0);
        copy_col_text(stmt, 1, m->name, sizeof(m->name));
        copy_col_text(stmt, 2, m->phone, sizeof(m->phone));
        copy_col_text(stmt, 3, m->password, sizeof(m->password));
    }
    sqlite3_finalize(stmt);
    return count;
}

LibError db_save_loan(SqliteStore *store, const Loan *loan) {
    const char *sql =
        "INSERT OR REPLACE INTO loans "
        "(loan_id, book_id, member_id, days_limit, active, renewed) "
        "VALUES (?, ?, ?, ?, ?, ?);";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(store->db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return LIB_ERR_DB;
    }
    sqlite3_bind_int(stmt, 1, loan->loan_id);
    sqlite3_bind_int(stmt, 2, loan->book_id);
    sqlite3_bind_int(stmt, 3, loan->member_id);
    sqlite3_bind_int(stmt, 4, loan->days_limit);
    sqlite3_bind_int(stmt, 5, loan->active ? 1 : 0);
    sqlite3_bind_int(stmt, 6, loan->renewed ? 1 : 0);

    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE ? LIB_OK : LIB_ERR_DB;
}

LibError db_find_active_loan(SqliteStore *store, int book_id, int member_id, Loan *out_loan) {
    const char *sql =
        "SELECT loan_id, book_id, member_id, days_limit, active, renewed "
        "FROM loans WHERE book_id = ? AND member_id = ? AND active = 1 LIMIT 1;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(store->db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return LIB_ERR_DB;
    }
    sqlite3_bind_int(stmt, 1, book_id);
    sqlite3_bind_int(stmt, 2, member_id);

    LibError res = LIB_ERR_NOT_FOUND;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        out_loan->loan_id = sqlite3_column_int(stmt, 0);
        out_loan->book_id = sqlite3_column_int(stmt, 1);
        out_loan->member_id = sqlite3_column_int(stmt, 2);
        out_loan->days_limit = sqlite3_column_int(stmt, 3);
        out_loan->active = sqlite3_column_int(stmt, 4) != 0;
        out_loan->renewed = sqlite3_column_int(stmt, 5) != 0;
        res = LIB_OK;
    }
    sqlite3_finalize(stmt);
    return res;
}

int db_count_active_loans_by_member(SqliteStore *store, int member_id) {
    const char *sql = "SELECT COUNT(*) FROM loans WHERE member_id = ? AND active = 1;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(store->db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return 0;
    }
    sqlite3_bind_int(stmt, 1, member_id);
    int total = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        total = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return total;
}

size_t db_list_loans(SqliteStore *store, Loan *out_loans, size_t max_count) {
    const char *sql =
        "SELECT loan_id, book_id, member_id, days_limit, active, renewed "
        "FROM loans ORDER BY loan_id ASC;";
    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(store->db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return 0;
    }
    size_t count = 0;
    while (count < max_count && sqlite3_step(stmt) == SQLITE_ROW) {
        Loan *l = &out_loans[count++];
        l->loan_id = sqlite3_column_int(stmt, 0);
        l->book_id = sqlite3_column_int(stmt, 1);
        l->member_id = sqlite3_column_int(stmt, 2);
        l->days_limit = sqlite3_column_int(stmt, 3);
        l->active = sqlite3_column_int(stmt, 4) != 0;
        l->renewed = sqlite3_column_int(stmt, 5) != 0;
    }
    sqlite3_finalize(stmt);
    return count;
}
