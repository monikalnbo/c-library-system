/*
 * 第 1 层：领域层（Domain）
 * 包含：错误码、Book/Member/Loan 实体、核心业务校验、模糊查找、手写快速排序、馆藏统计。
 * 特点：不依赖界面输入输出（stdio），也不依赖数据库（sqlite3）。
 */

#include <ctype.h>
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

const char *lib_error_str(LibError err) {
    switch (err) {
        case LIB_OK:                  return "操作成功";
        case LIB_ERR_INVALID_ARG:     return "输入参数不合法";
        case LIB_ERR_NOT_FOUND:       return "找不到对应的图书、读者或借阅记录";
        case LIB_ERR_ALREADY_EXISTS:  return "记录已存在（如已借阅该书尚未归还）";
        case LIB_ERR_NO_COPIES:       return "当前图书可借库存不足";
        case LIB_ERR_ALL_RETURNED:    return "该书或该借阅记录已全部归还";
        case LIB_ERR_BORROW_LIMIT:    return "已达到单人最大可借数量上限（3 本）";
        case LIB_ERR_ALREADY_RENEWED: return "每笔借阅最多只能续借 1 次";
        case LIB_ERR_IN_USE:          return "仍有在借记录未归还，禁止删除";
        case LIB_ERR_AUTH:            return "账号或密码错误";
        case LIB_ERR_FORBIDDEN:       return "权限不足：仅管理员可执行此操作";
        case LIB_ERR_DB:              return "数据库读写失败";
        default:                      return "未知错误";
    }
}

static bool is_blank(const char *s) {
    return s == NULL || s[0] == '\0';
}

static void copy_str_safe(char *dst, size_t dst_size, const char *src) {
    if (dst_size == 0) {
        return;
    }
    strncpy(dst, src, dst_size - 1);
    dst[dst_size - 1] = '\0';
}

/* ==================== 实体行为与不变量保护 ==================== */

LibError book_init(Book *book,
                   int id,
                   const char *isbn,
                   const char *title,
                   const char *author,
                   int total_copies) {
    if (book == NULL || id <= 0 || total_copies <= 0 ||
        is_blank(isbn) || is_blank(title) || is_blank(author)) {
        return LIB_ERR_INVALID_ARG;
    }
    book->id = id;
    copy_str_safe(book->isbn, sizeof(book->isbn), isbn);
    copy_str_safe(book->title, sizeof(book->title), title);
    copy_str_safe(book->author, sizeof(book->author), author);
    book->total_copies = total_copies;
    book->available_copies = total_copies;
    book->borrow_count = 0;
    return LIB_OK;
}

LibError book_borrow_one(Book *book) {
    if (book == NULL) {
        return LIB_ERR_INVALID_ARG;
    }
    if (book->available_copies <= 0) {
        return LIB_ERR_NO_COPIES;
    }
    book->available_copies--;
    book->borrow_count++;
    return LIB_OK;
}

LibError book_return_one(Book *book) {
    if (book == NULL) {
        return LIB_ERR_INVALID_ARG;
    }
    if (book->available_copies >= book->total_copies) {
        return LIB_ERR_ALL_RETURNED;
    }
    book->available_copies++;
    return LIB_OK;
}

LibError book_update(Book *book,
                     const char *isbn,
                     const char *title,
                     const char *author,
                     int new_total_copies) {
    if (book == NULL || new_total_copies <= 0 ||
        is_blank(isbn) || is_blank(title) || is_blank(author)) {
        return LIB_ERR_INVALID_ARG;
    }
    int borrowed = book->total_copies - book->available_copies;
    if (new_total_copies < borrowed) {
        return LIB_ERR_INVALID_ARG;
    }
    copy_str_safe(book->isbn, sizeof(book->isbn), isbn);
    copy_str_safe(book->title, sizeof(book->title), title);
    copy_str_safe(book->author, sizeof(book->author), author);
    book->total_copies = new_total_copies;
    book->available_copies = new_total_copies - borrowed;
    return LIB_OK;
}

LibError book_can_delete(const Book *book) {
    if (book == NULL) {
        return LIB_ERR_INVALID_ARG;
    }
    if (book->available_copies < book->total_copies) {
        return LIB_ERR_IN_USE;
    }
    return LIB_OK;
}

LibError member_init(Member *member, int id, const char *name, const char *phone, const char *password) {
    if (member == NULL || id <= 0 || is_blank(name) || is_blank(phone) || is_blank(password)) {
        return LIB_ERR_INVALID_ARG;
    }
    member->id = id;
    copy_str_safe(member->name, sizeof(member->name), name);
    copy_str_safe(member->phone, sizeof(member->phone), phone);
    copy_str_safe(member->password, sizeof(member->password), password);
    return LIB_OK;
}

LibError member_update(Member *member, const char *name, const char *phone) {
    if (member == NULL || is_blank(name) || is_blank(phone)) {
        return LIB_ERR_INVALID_ARG;
    }
    copy_str_safe(member->name, sizeof(member->name), name);
    copy_str_safe(member->phone, sizeof(member->phone), phone);
    return LIB_OK;
}

LibError member_change_password(Member *member, const char *old_pwd, const char *new_pwd) {
    if (member == NULL || is_blank(old_pwd) || is_blank(new_pwd)) {
        return LIB_ERR_INVALID_ARG;
    }
    if (strcmp(member->password, old_pwd) != 0) {
        return LIB_ERR_AUTH;
    }
    copy_str_safe(member->password, sizeof(member->password), new_pwd);
    return LIB_OK;
}

bool member_verify_password(const Member *member, const char *password) {
    if (member == NULL || password == NULL) {
        return false;
    }
    return strcmp(member->password, password) == 0;
}

LibError loan_init(Loan *loan, int loan_id, int book_id, int member_id, int days_limit) {
    if (loan == NULL || loan_id <= 0 || book_id <= 0 || member_id <= 0 || days_limit <= 0) {
        return LIB_ERR_INVALID_ARG;
    }
    loan->loan_id = loan_id;
    loan->book_id = book_id;
    loan->member_id = member_id;
    loan->days_limit = days_limit;
    loan->active = true;
    loan->renewed = false;
    return LIB_OK;
}

LibError loan_renew(Loan *loan, int extra_days) {
    if (loan == NULL || extra_days <= 0) {
        return LIB_ERR_INVALID_ARG;
    }
    if (!loan->active) {
        return LIB_ERR_ALL_RETURNED;
    }
    if (loan->renewed) {
        return LIB_ERR_ALREADY_RENEWED;
    }
    loan->days_limit += extra_days;
    loan->renewed = true;
    return LIB_OK;
}

LibError loan_mark_returned(Loan *loan) {
    if (loan == NULL) {
        return LIB_ERR_INVALID_ARG;
    }
    if (!loan->active) {
        return LIB_ERR_ALL_RETURNED;
    }
    loan->active = false;
    return LIB_OK;
}

/* ==================== 算法：模糊查找 + 手写快速排序 + 统计 ==================== */

static bool contains_ignore_case(const char *text, const char *pattern) {
    if (text == NULL || pattern == NULL || pattern[0] == '\0') {
        return false;
    }
    for (size_t i = 0; text[i] != '\0'; i++) {
        size_t j = 0;
        while (pattern[j] != '\0' && text[i + j] != '\0') {
            if (tolower((unsigned char)text[i + j]) != tolower((unsigned char)pattern[j])) {
                break;
            }
            j++;
        }
        if (pattern[j] == '\0') {
            return true;
        }
    }
    return false;
}

size_t book_search_by_keyword(const Book *books,
                              size_t count,
                              const char *keyword,
                              Book *out_matches,
                              size_t max_matches) {
    if (books == NULL || out_matches == NULL || is_blank(keyword)) {
        return 0;
    }
    size_t matched = 0;
    for (size_t i = 0; i < count && matched < max_matches; i++) {
        if (contains_ignore_case(books[i].title, keyword) ||
            contains_ignore_case(books[i].author, keyword)) {
            out_matches[matched++] = books[i];
        }
    }
    return matched;
}

static bool is_more_popular(const Book *a, const Book *b) {
    if (a->borrow_count != b->borrow_count) {
        return a->borrow_count > b->borrow_count;
    }
    return a->id < b->id;
}

static void swap_books(Book *a, Book *b) {
    Book tmp = *a;
    *a = *b;
    *b = tmp;
}

static void quicksort_books(Book *books, size_t left, size_t right) {
    if (left >= right) {
        return;
    }
    Book pivot = books[right];
    size_t i = left;
    for (size_t j = left; j < right; j++) {
        if (is_more_popular(&books[j], &pivot)) {
            swap_books(&books[i], &books[j]);
            i++;
        }
    }
    swap_books(&books[i], &books[right]);

    if (i > 0) {
        quicksort_books(books, left, i - 1);
    }
    quicksort_books(books, i + 1, right);
}

void book_sort_by_popularity(Book *books, size_t count) {
    if (books == NULL || count < 2) {
        return;
    }
    quicksort_books(books, 0, count - 1);
}

LibraryStats book_compute_stats(const Book *books, size_t count) {
    LibraryStats stats = {0, 0, 0, 0, 0};
    if (books == NULL || count == 0) {
        return stats;
    }
    stats.book_titles = count;
    for (size_t i = 0; i < count; i++) {
        stats.total_copies += books[i].total_copies;
        stats.available_copies += books[i].available_copies;
        stats.borrowed_copies += (books[i].total_copies - books[i].available_copies);
        stats.total_borrow_events += books[i].borrow_count;
    }
    return stats;
}
