/*
 * 第 4 层：图形界面表现层（Interfaces - Win32 GUI，先登录 + 角色权限控制）
 * 只依赖 Windows 自带的 <windows.h> 与 <commctrl.h>，零第三方库、零自定义头文件。
 */

#define UNICODE
#define _UNICODE

#include <windows.h>
#include <commctrl.h>
#include <stdbool.h>
#include <stdio.h>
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
extern LibError app_borrow_book(SqliteStore *store, int book_id, int member_id, int *out_loan_id);
extern LibError app_renew_book(SqliteStore *store, int book_id, int member_id);
extern LibError app_return_book(SqliteStore *store, int book_id, int member_id);
extern size_t app_list_loans(SqliteStore *store, Loan *out_loans, size_t max_count);
extern size_t app_list_loans_by_member(SqliteStore *store, int member_id, Loan *out_loans, size_t max_count);

/* ==================== 通用工具 ==================== */

static void utf8_to_wide(const char *utf8, wchar_t *out, int out_cap) {
    if (out_cap <= 0) {
        return;
    }
    if (utf8 == NULL || utf8[0] == '\0') {
        out[0] = L'\0';
        return;
    }
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, out, out_cap);
}

static void get_edit_utf8(HWND hwnd_edit, char *out, int out_cap) {
    wchar_t wbuf[256];
    GetWindowTextW(hwnd_edit, wbuf, 256);
    WideCharToMultiByte(CP_UTF8, 0, wbuf, -1, out, out_cap, NULL, NULL);
}

static int get_edit_int(HWND hwnd_edit) {
    char buf[32];
    get_edit_utf8(hwnd_edit, buf, sizeof(buf));
    return atoi(buf);
}

static void show_msg(HWND owner, const wchar_t *title, const char *utf8_msg, UINT type) {
    wchar_t wmsg[2048];
    utf8_to_wide(utf8_msg, wmsg, 2048);
    MessageBoxW(owner, wmsg, title, type);
}

static HWND make_ctrl(HWND parent, HFONT font, const wchar_t *cls, const wchar_t *text,
                      DWORD style, int x, int y, int w, int h, int id) {
    HWND ctrl = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style,
                                x, y, w, h, parent, (HMENU)(INT_PTR)id,
                                GetModuleHandleW(NULL), NULL);
    SendMessageW(ctrl, WM_SETFONT, (WPARAM)font, TRUE);
    return ctrl;
}

static HFONT create_ui_font(void) {
    return CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                       L"Microsoft YaHei UI");
}

/* ==================== 1. 登录与注册窗口（先登录才能用） ==================== */

enum {
    ID_LOGIN_ACC = 1001,
    ID_LOGIN_PWD,
    ID_LOGIN_PHONE,
    ID_BTN_LOGIN_USER,
    ID_BTN_REG_USER,
    ID_BTN_LOGIN_ADMIN
};

typedef struct LoginState {
    SqliteStore *store;
    AuthSession session;
    bool logged_in;
    HFONT font;
    HWND edit_acc, edit_pwd, edit_phone;
} LoginState;

static LRESULT CALLBACK login_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    LoginState *ls = (LoginState *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTW *cs = (CREATESTRUCTW *)lp;
            ls = (LoginState *)cs->lpCreateParams;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)ls);
            ls->font = create_ui_font();
            HFONT f = ls->font;

            make_ctrl(hwnd, f, L"STATIC", L"请先登录或注册普通用户账号后使用系统", 0, 24, 16, 360, 22, 0);
            make_ctrl(hwnd, f, L"STATIC", L"账号/姓名:", 0, 24, 52, 82, 22, 0);
            ls->edit_acc = make_ctrl(hwnd, f, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 112, 49, 265, 25, ID_LOGIN_ACC);

            make_ctrl(hwnd, f, L"STATIC", L"登录密码:", 0, 24, 88, 82, 22, 0);
            ls->edit_pwd = make_ctrl(hwnd, f, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | ES_PASSWORD, 112, 85, 265, 25, ID_LOGIN_PWD);

            make_ctrl(hwnd, f, L"STATIC", L"联系电话:", 0, 24, 124, 82, 22, 0);
            ls->edit_phone = make_ctrl(hwnd, f, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 112, 121, 265, 25, ID_LOGIN_PHONE);
            make_ctrl(hwnd, f, L"STATIC", L"(仅注册新用户时填写电话)", 0, 112, 149, 265, 20, 0);

            make_ctrl(hwnd, f, L"BUTTON", L"用户登录", BS_PUSHBUTTON, 24, 182, 108, 32, ID_BTN_LOGIN_USER);
            make_ctrl(hwnd, f, L"BUTTON", L"注册用户(设密)", BS_PUSHBUTTON, 144, 182, 120, 32, ID_BTN_REG_USER);
            make_ctrl(hwnd, f, L"BUTTON", L"管理员登录", BS_PUSHBUTTON, 276, 182, 102, 32, ID_BTN_LOGIN_ADMIN);

            make_ctrl(hwnd, f, L"STATIC",
                      L"示例用户: 张三 / 123456    默认管理员: admin / admin123",
                      0, 24, 228, 412, 24, 0);
            return 0;
        }
        case WM_COMMAND:
            if (ls == NULL) {
                break;
            }
            switch (LOWORD(wp)) {
                case ID_BTN_LOGIN_USER: {
                    char acc[48], pwd[32];
                    get_edit_utf8(ls->edit_acc, acc, sizeof(acc));
                    get_edit_utf8(ls->edit_pwd, pwd, sizeof(pwd));
                    LibError err = app_login_user(ls->store, acc, pwd, &ls->session);
                    if (err == LIB_OK) {
                        ls->logged_in = true;
                        DestroyWindow(hwnd);
                    } else {
                        show_msg(hwnd, L"用户登录失败", lib_error_str(err), MB_OK | MB_ICONWARNING);
                    }
                    break;
                }
                case ID_BTN_REG_USER: {
                    char name[48], pwd[32], phone[24];
                    get_edit_utf8(ls->edit_acc, name, sizeof(name));
                    get_edit_utf8(ls->edit_pwd, pwd, sizeof(pwd));
                    get_edit_utf8(ls->edit_phone, phone, sizeof(phone));
                    int new_id = 0;
                    LibError err = app_register_member(ls->store, name, phone, pwd, &new_id);
                    if (err == LIB_OK) {
                        char msg[160];
                        snprintf(msg, sizeof(msg),
                                 "注册成功！您的读者 ID = %d。\n请直接点击“用户登录”进入系统。", new_id);
                        show_msg(hwnd, L"注册成功", msg, MB_OK | MB_ICONINFORMATION);
                    } else {
                        show_msg(hwnd, L"注册失败", lib_error_str(err), MB_OK | MB_ICONWARNING);
                    }
                    break;
                }
                case ID_BTN_LOGIN_ADMIN: {
                    char user[48], pwd[32];
                    get_edit_utf8(ls->edit_acc, user, sizeof(user));
                    get_edit_utf8(ls->edit_pwd, pwd, sizeof(pwd));
                    LibError err = app_login_admin(ls->store, user, pwd, &ls->session);
                    if (err == LIB_OK) {
                        ls->logged_in = true;
                        DestroyWindow(hwnd);
                    } else {
                        show_msg(hwnd, L"管理员登录失败", lib_error_str(err), MB_OK | MB_ICONWARNING);
                    }
                    break;
                }
                default:
                    break;
            }
            return 0;
        case WM_DESTROY:
            if (ls != NULL && ls->font != NULL) {
                DeleteObject(ls->font);
            }
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static bool show_login_dialog(SqliteStore *store, AuthSession *out_session) {
    const wchar_t *cls_name = L"LibLoginWnd";
    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = login_wnd_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = cls_name;
    RegisterClassExW(&wc);

    LoginState ls = {0};
    ls.store = store;

    HWND hwnd = CreateWindowExW(
        0, cls_name, L"登录 - 图书借阅管理系统",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        CW_USEDEFAULT, CW_USEDEFAULT, 460, 305,
        NULL, NULL, wc.hInstance, &ls);

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (ls.logged_in) {
        *out_session = ls.session;
    }
    return ls.logged_in;
}

/* ==================== 2. 主界面（按角色控制权限） ==================== */

enum {
    ID_EDIT_SEARCH = 101,
    ID_BTN_SEARCH,
    ID_BTN_RANK,
    ID_BTN_SHOW_ALL,
    ID_BTN_LOGOUT,
    ID_LIST_BOOKS,
    ID_STATUS_LABEL,

    ID_EDIT_BOOK_ID = 201,
    ID_EDIT_ISBN,
    ID_EDIT_TITLE,
    ID_EDIT_AUTHOR,
    ID_EDIT_COPIES,
    ID_BTN_ADD_BOOK,
    ID_BTN_UPD_BOOK,
    ID_BTN_DEL_BOOK,

    ID_EDIT_MEMBER_ID = 301,
    ID_EDIT_MEMBER_NAME,
    ID_EDIT_MEMBER_PHONE,
    ID_BTN_ADD_MEMBER,
    ID_BTN_UPD_MEMBER,
    ID_BTN_DEL_MEMBER,
    ID_BTN_LIST_MEMBERS,

    ID_EDIT_LOAN_BOOK_ID = 401,
    ID_EDIT_LOAN_MEMBER_ID,
    ID_BTN_BORROW,
    ID_BTN_RENEW,
    ID_BTN_RETURN,
    ID_BTN_LIST_LOANS
};

typedef struct GuiState {
    SqliteStore *store;
    AuthSession session;
    bool want_relogin;
    HFONT font;
    HWND hwnd_list;
    HWND hwnd_status;
    HWND edit_search;
    HWND edit_book_id, edit_isbn, edit_title, edit_author, edit_copies;
    HWND btn_add_book, btn_upd_book, btn_del_book;
    HWND edit_member_id, edit_member_name, edit_member_phone;
    HWND btn_add_member, btn_upd_member, btn_del_member, btn_list_members;
    HWND edit_loan_book_id, edit_loan_member_id;
} GuiState;

static void refresh_stats(GuiState *gs) {
    LibraryStats s = app_get_stats(gs->store);
    double rate = s.total_copies > 0 ? (100.0 * s.borrowed_copies / s.total_copies) : 0.0;
    wchar_t buf[256];
    swprintf(buf, 256,
             L"馆藏统计：%zu 种图书 | 总计 %d 册 | 可借 %d 册 | 已借出 %d 册（借出率 %.1f%%）| 累计借阅 %d 人次",
             s.book_titles, s.total_copies, s.available_copies,
             s.borrowed_copies, rate, s.total_borrow_events);
    SetWindowTextW(gs->hwnd_status, buf);
}

static void fill_book_table(GuiState *gs, const Book *books, size_t count) {
    SendMessageW(gs->hwnd_list, LVM_DELETEALLITEMS, 0, 0);

    for (size_t i = 0; i < count; i++) {
        wchar_t col0[32], col1[96], col2[64], col3[48], col4[32], col5[32];
        swprintf(col0, 32, L"%d", books[i].id);
        utf8_to_wide(books[i].title, col1, 96);
        utf8_to_wide(books[i].author, col2, 64);
        utf8_to_wide(books[i].isbn, col3, 48);
        swprintf(col4, 32, L"%d / %d", books[i].available_copies, books[i].total_copies);
        swprintf(col5, 32, L"%d", books[i].borrow_count);

        LVITEMW item = {0};
        item.mask = LVIF_TEXT;
        item.iItem = (int)i;
        item.pszText = col0;
        int row = (int)SendMessageW(gs->hwnd_list, LVM_INSERTITEMW, 0, (LPARAM)&item);

        LVITEMW sub = {0};
        sub.pszText = col1; sub.iSubItem = 1;
        SendMessageW(gs->hwnd_list, LVM_SETITEMTEXTW, (WPARAM)row, (LPARAM)&sub);
        sub.pszText = col2; sub.iSubItem = 2;
        SendMessageW(gs->hwnd_list, LVM_SETITEMTEXTW, (WPARAM)row, (LPARAM)&sub);
        sub.pszText = col3; sub.iSubItem = 3;
        SendMessageW(gs->hwnd_list, LVM_SETITEMTEXTW, (WPARAM)row, (LPARAM)&sub);
        sub.pszText = col4; sub.iSubItem = 4;
        SendMessageW(gs->hwnd_list, LVM_SETITEMTEXTW, (WPARAM)row, (LPARAM)&sub);
        sub.pszText = col5; sub.iSubItem = 5;
        SendMessageW(gs->hwnd_list, LVM_SETITEMTEXTW, (WPARAM)row, (LPARAM)&sub);
    }
    refresh_stats(gs);
}

static void reload_all_books(GuiState *gs) {
    Book books[256];
    size_t n = app_list_books(gs->store, books, 256);
    fill_book_table(gs, books, n);
}

static void clear_book_inputs(GuiState *gs) {
    SetWindowTextW(gs->edit_book_id, L"");
    SetWindowTextW(gs->edit_isbn, L"");
    SetWindowTextW(gs->edit_title, L"");
    SetWindowTextW(gs->edit_author, L"");
    SetWindowTextW(gs->edit_copies, L"");
}

static void on_search(HWND hwnd, GuiState *gs) {
    char kw[64];
    get_edit_utf8(gs->edit_search, kw, sizeof(kw));
    if (kw[0] == '\0') {
        reload_all_books(gs);
        return;
    }
    Book matches[256];
    size_t n = app_search_books(gs->store, kw, matches, 256);
    fill_book_table(gs, matches, n);
    if (n == 0) {
        MessageBoxW(hwnd, L"未找到匹配的图书。", L"搜索结果", MB_OK | MB_ICONINFORMATION);
    }
}

static void on_rank(GuiState *gs) {
    Book ranked[256];
    size_t n = app_get_popular_books(gs->store, ranked, 256);
    fill_book_table(gs, ranked, n);
}

static void on_add_book(HWND hwnd, GuiState *gs) {
    char isbn[24], title[64], author[48];
    get_edit_utf8(gs->edit_isbn, isbn, sizeof(isbn));
    get_edit_utf8(gs->edit_title, title, sizeof(title));
    get_edit_utf8(gs->edit_author, author, sizeof(author));
    int copies = get_edit_int(gs->edit_copies);

    int new_id = 0;
    LibError err = app_register_book(gs->store, isbn, title, author, copies, &new_id);
    if (err == LIB_OK) {
        clear_book_inputs(gs);
        reload_all_books(gs);
        char msg[128];
        snprintf(msg, sizeof(msg), "新书入库成功！图书 ID = %d", new_id);
        show_msg(hwnd, L"成功", msg, MB_OK | MB_ICONINFORMATION);
    } else {
        show_msg(hwnd, L"入库失败", lib_error_str(err), MB_OK | MB_ICONWARNING);
    }
}

static void on_update_book(HWND hwnd, GuiState *gs) {
    int book_id = get_edit_int(gs->edit_book_id);
    char isbn[24], title[64], author[48];
    get_edit_utf8(gs->edit_isbn, isbn, sizeof(isbn));
    get_edit_utf8(gs->edit_title, title, sizeof(title));
    get_edit_utf8(gs->edit_author, author, sizeof(author));
    int copies = get_edit_int(gs->edit_copies);

    LibError err = app_update_book(gs->store, book_id, isbn, title, author, copies);
    if (err == LIB_OK) {
        reload_all_books(gs);
        show_msg(hwnd, L"成功", "图书信息已更新！", MB_OK | MB_ICONINFORMATION);
    } else {
        show_msg(hwnd, L"修改失败", lib_error_str(err), MB_OK | MB_ICONWARNING);
    }
}

static void on_delete_book(HWND hwnd, GuiState *gs) {
    int book_id = get_edit_int(gs->edit_book_id);
    LibError err = app_delete_book(gs->store, book_id);
    if (err == LIB_OK) {
        clear_book_inputs(gs);
        reload_all_books(gs);
        show_msg(hwnd, L"成功", "图书已删除！", MB_OK | MB_ICONINFORMATION);
    } else {
        show_msg(hwnd, L"删除失败", lib_error_str(err), MB_OK | MB_ICONWARNING);
    }
}

static void on_add_member(HWND hwnd, GuiState *gs) {
    char name[48], phone[24];
    get_edit_utf8(gs->edit_member_name, name, sizeof(name));
    get_edit_utf8(gs->edit_member_phone, phone, sizeof(phone));

    int new_id = 0;
    LibError err = app_register_member(gs->store, name, phone, "123456", &new_id);
    if (err == LIB_OK) {
        SetWindowTextW(gs->edit_member_name, L"");
        SetWindowTextW(gs->edit_member_phone, L"");
        char msg[160];
        snprintf(msg, sizeof(msg), "读者注册成功！读者 ID = %d（默认密码：123456）", new_id);
        show_msg(hwnd, L"成功", msg, MB_OK | MB_ICONINFORMATION);
    } else {
        show_msg(hwnd, L"注册失败", lib_error_str(err), MB_OK | MB_ICONWARNING);
    }
}

static void on_update_member(HWND hwnd, GuiState *gs) {
    int member_id = get_edit_int(gs->edit_member_id);
    char name[48], phone[24];
    get_edit_utf8(gs->edit_member_name, name, sizeof(name));
    get_edit_utf8(gs->edit_member_phone, phone, sizeof(phone));

    LibError err = app_update_member(gs->store, member_id, name, phone);
    if (err == LIB_OK) {
        show_msg(hwnd, L"成功", "读者信息已修改！", MB_OK | MB_ICONINFORMATION);
    } else {
        show_msg(hwnd, L"修改失败", lib_error_str(err), MB_OK | MB_ICONWARNING);
    }
}

static void on_delete_member(HWND hwnd, GuiState *gs) {
    int member_id = get_edit_int(gs->edit_member_id);
    LibError err = app_delete_member(gs->store, member_id);
    if (err == LIB_OK) {
        SetWindowTextW(gs->edit_member_id, L"");
        SetWindowTextW(gs->edit_member_name, L"");
        SetWindowTextW(gs->edit_member_phone, L"");
        show_msg(hwnd, L"成功", "读者已删除！", MB_OK | MB_ICONINFORMATION);
    } else {
        show_msg(hwnd, L"删除失败", lib_error_str(err), MB_OK | MB_ICONWARNING);
    }
}

static void on_list_members(HWND hwnd, GuiState *gs) {
    Member members[64];
    size_t n = app_list_members(gs->store, members, 64);
    if (n == 0) {
        MessageBoxW(hwnd, L"当前暂无注册读者。", L"读者列表", MB_OK | MB_ICONINFORMATION);
        return;
    }
    char buf[2048] = "";
    size_t pos = 0;
    for (size_t i = 0; i < n && pos + 96 < sizeof(buf); i++) {
        pos += (size_t)snprintf(buf + pos, sizeof(buf) - pos,
                                "[ID: %d] %s | 电话: %s\n",
                                members[i].id, members[i].name, members[i].phone);
    }
    show_msg(hwnd, L"注册读者列表", buf, MB_OK | MB_ICONINFORMATION);
}

static int resolve_target_member_id(GuiState *gs) {
    if (gs->session.role == ROLE_USER) {
        return gs->session.user_id;
    }
    return get_edit_int(gs->edit_loan_member_id);
}

static void on_borrow(HWND hwnd, GuiState *gs) {
    int book_id = get_edit_int(gs->edit_loan_book_id);
    int member_id = resolve_target_member_id(gs);
    int loan_id = 0;
    LibError err = app_borrow_book(gs->store, book_id, member_id, &loan_id);
    if (err == LIB_OK) {
        reload_all_books(gs);
        char msg[128];
        snprintf(msg, sizeof(msg), "借书成功！借阅记录编号 = %d", loan_id);
        show_msg(hwnd, L"借书成功", msg, MB_OK | MB_ICONINFORMATION);
    } else {
        show_msg(hwnd, L"借书失败", lib_error_str(err), MB_OK | MB_ICONWARNING);
    }
}

static void on_renew(HWND hwnd, GuiState *gs) {
    int book_id = get_edit_int(gs->edit_loan_book_id);
    int member_id = resolve_target_member_id(gs);
    LibError err = app_renew_book(gs->store, book_id, member_id);
    if (err == LIB_OK) {
        show_msg(hwnd, L"续借成功", "续借成功！借期已延长 15 天。", MB_OK | MB_ICONINFORMATION);
    } else {
        show_msg(hwnd, L"续借失败", lib_error_str(err), MB_OK | MB_ICONWARNING);
    }
}

static void on_return(HWND hwnd, GuiState *gs) {
    int book_id = get_edit_int(gs->edit_loan_book_id);
    int member_id = resolve_target_member_id(gs);
    LibError err = app_return_book(gs->store, book_id, member_id);
    if (err == LIB_OK) {
        reload_all_books(gs);
        show_msg(hwnd, L"还书成功", "还书成功！库存已恢复。", MB_OK | MB_ICONINFORMATION);
    } else {
        show_msg(hwnd, L"还书失败", lib_error_str(err), MB_OK | MB_ICONWARNING);
    }
}

static void on_list_loans(HWND hwnd, GuiState *gs) {
    Loan loans[40];
    size_t n = (gs->session.role == ROLE_ADMIN)
                   ? app_list_loans(gs->store, loans, 40)
                   : app_list_loans_by_member(gs->store, gs->session.user_id, loans, 40);
    if (n == 0) {
        MessageBoxW(hwnd, L"当前暂无借阅记录。", L"借阅记录", MB_OK | MB_ICONINFORMATION);
        return;
    }
    char buf[2048] = "";
    size_t pos = 0;
    for (size_t i = 0; i < n && pos + 96 < sizeof(buf); i++) {
        pos += (size_t)snprintf(buf + pos, sizeof(buf) - pos,
                                "[记录 %d] 图书ID:%d | 读者ID:%d | %d天 | 续借:%s | %s\n",
                                loans[i].loan_id, loans[i].book_id, loans[i].member_id,
                                loans[i].days_limit,
                                loans[i].renewed ? "是" : "否",
                                loans[i].active ? "在借中" : "已归还");
    }
    show_msg(hwnd, L"借阅记录", buf, MB_OK | MB_ICONINFORMATION);
}

static void init_listview_columns(HWND list) {
    SendMessageW(list, LVM_SETEXTENDEDLISTVIEWSTYLE, 0,
                 LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);

    const wchar_t *titles[] = {L"ID", L"书名", L"作者", L"ISBN", L"可借/总计", L"累计借阅"};
    const int widths[] = {42, 165, 115, 115, 80, 75};
    for (int i = 0; i < 6; i++) {
        wchar_t title_buf[32];
        wcscpy(title_buf, titles[i]);
        LVCOLUMNW col = {0};
        col.mask = LVCF_TEXT | LVCF_WIDTH;
        col.cx = widths[i];
        col.pszText = title_buf;
        SendMessageW(list, LVM_INSERTCOLUMNW, (WPARAM)i, (LPARAM)&col);
    }
}

static void apply_role_permissions(GuiState *gs) {
    bool is_admin = (gs->session.role == ROLE_ADMIN);
    HWND admin_ctrls[] = {
        gs->edit_book_id, gs->edit_isbn, gs->edit_title, gs->edit_author, gs->edit_copies,
        gs->btn_add_book, gs->btn_upd_book, gs->btn_del_book,
        gs->edit_member_id, gs->edit_member_name, gs->edit_member_phone,
        gs->btn_add_member, gs->btn_upd_member, gs->btn_del_member, gs->btn_list_members
    };
    for (size_t i = 0; i < sizeof(admin_ctrls) / sizeof(admin_ctrls[0]); i++) {
        EnableWindow(admin_ctrls[i], is_admin ? TRUE : FALSE);
    }

    if (!is_admin) {
        wchar_t uid_buf[16];
        swprintf(uid_buf, 16, L"%d", gs->session.user_id);
        SetWindowTextW(gs->edit_loan_member_id, uid_buf);
        SendMessageW(gs->edit_loan_member_id, EM_SETREADONLY, TRUE, 0);
    }
}

static void build_ui(HWND hwnd, GuiState *gs) {
    gs->font = create_ui_font();
    HFONT f = gs->font;

    /* 顶部搜索、排行与切换账号栏 */
    make_ctrl(hwnd, f, L"STATIC", L"关键字:", 0, 16, 18, 52, 22, 0);
    gs->edit_search = make_ctrl(hwnd, f, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 70, 14, 175, 26, ID_EDIT_SEARCH);
    make_ctrl(hwnd, f, L"BUTTON", L"搜索", BS_PUSHBUTTON, 253, 13, 66, 28, ID_BTN_SEARCH);
    make_ctrl(hwnd, f, L"BUTTON", L"热门排行(快排)", BS_PUSHBUTTON, 326, 13, 118, 28, ID_BTN_RANK);
    make_ctrl(hwnd, f, L"BUTTON", L"全部", BS_PUSHBUTTON, 451, 13, 64, 28, ID_BTN_SHOW_ALL);
    make_ctrl(hwnd, f, L"BUTTON", L"退出登录", BS_PUSHBUTTON, 522, 13, 94, 28, ID_BTN_LOGOUT);

    /* 左侧图书表格 */
    gs->hwnd_list = make_ctrl(hwnd, f, WC_LISTVIEWW, L"",
                              WS_BORDER | LVS_REPORT | LVS_SINGLESEL,
                              16, 52, 600, 485, ID_LIST_BOOKS);
    init_listview_columns(gs->hwnd_list);

    /* 右侧 1：图书增删改（仅管理员可用） */
    int rx = 632;
    make_ctrl(hwnd, f, L"BUTTON", L"图书管理（仅管理员）", BS_GROUPBOX, rx, 10, 255, 216, 0);
    make_ctrl(hwnd, f, L"STATIC", L"ID:", 0, rx + 12, 38, 48, 22, 0);
    gs->edit_book_id = make_ctrl(hwnd, f, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, rx + 62, 35, 180, 23, ID_EDIT_BOOK_ID);
    make_ctrl(hwnd, f, L"STATIC", L"ISBN:", 0, rx + 12, 66, 48, 22, 0);
    gs->edit_isbn = make_ctrl(hwnd, f, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, rx + 62, 63, 180, 23, ID_EDIT_ISBN);
    make_ctrl(hwnd, f, L"STATIC", L"书名:", 0, rx + 12, 94, 48, 22, 0);
    gs->edit_title = make_ctrl(hwnd, f, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, rx + 62, 91, 180, 23, ID_EDIT_TITLE);
    make_ctrl(hwnd, f, L"STATIC", L"作者:", 0, rx + 12, 122, 48, 22, 0);
    gs->edit_author = make_ctrl(hwnd, f, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, rx + 62, 119, 180, 23, ID_EDIT_AUTHOR);
    make_ctrl(hwnd, f, L"STATIC", L"册数:", 0, rx + 12, 150, 48, 22, 0);
    gs->edit_copies = make_ctrl(hwnd, f, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, rx + 62, 147, 180, 23, ID_EDIT_COPIES);
    gs->btn_add_book = make_ctrl(hwnd, f, L"BUTTON", L"入库", BS_PUSHBUTTON, rx + 12, 184, 72, 28, ID_BTN_ADD_BOOK);
    gs->btn_upd_book = make_ctrl(hwnd, f, L"BUTTON", L"修改", BS_PUSHBUTTON, rx + 91, 184, 72, 28, ID_BTN_UPD_BOOK);
    gs->btn_del_book = make_ctrl(hwnd, f, L"BUTTON", L"删除", BS_PUSHBUTTON, rx + 170, 184, 72, 28, ID_BTN_DEL_BOOK);

    /* 右侧 2：读者增删改查（仅管理员可用） */
    make_ctrl(hwnd, f, L"BUTTON", L"读者管理（仅管理员）", BS_GROUPBOX, rx, 234, 255, 156, 0);
    make_ctrl(hwnd, f, L"STATIC", L"ID:", 0, rx + 12, 260, 48, 22, 0);
    gs->edit_member_id = make_ctrl(hwnd, f, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, rx + 62, 257, 180, 23, ID_EDIT_MEMBER_ID);
    make_ctrl(hwnd, f, L"STATIC", L"姓名:", 0, rx + 12, 288, 48, 22, 0);
    gs->edit_member_name = make_ctrl(hwnd, f, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, rx + 62, 285, 180, 23, ID_EDIT_MEMBER_NAME);
    make_ctrl(hwnd, f, L"STATIC", L"电话:", 0, rx + 12, 316, 48, 22, 0);
    gs->edit_member_phone = make_ctrl(hwnd, f, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, rx + 62, 313, 180, 23, ID_EDIT_MEMBER_PHONE);
    gs->btn_add_member = make_ctrl(hwnd, f, L"BUTTON", L"注册", BS_PUSHBUTTON, rx + 12, 350, 52, 26, ID_BTN_ADD_MEMBER);
    gs->btn_upd_member = make_ctrl(hwnd, f, L"BUTTON", L"修改", BS_PUSHBUTTON, rx + 70, 350, 52, 26, ID_BTN_UPD_MEMBER);
    gs->btn_del_member = make_ctrl(hwnd, f, L"BUTTON", L"删除", BS_PUSHBUTTON, rx + 128, 350, 52, 26, ID_BTN_DEL_MEMBER);
    gs->btn_list_members = make_ctrl(hwnd, f, L"BUTTON", L"查看", BS_PUSHBUTTON, rx + 186, 350, 56, 26, ID_BTN_LIST_MEMBERS);

    /* 右侧 3：借阅 / 续借 / 还书 */
    make_ctrl(hwnd, f, L"BUTTON", L"借还与续借", BS_GROUPBOX, rx, 398, 255, 140, 0);
    make_ctrl(hwnd, f, L"STATIC", L"图书ID:", 0, rx + 12, 424, 55, 22, 0);
    gs->edit_loan_book_id = make_ctrl(hwnd, f, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, rx + 72, 421, 170, 23, ID_EDIT_LOAN_BOOK_ID);
    make_ctrl(hwnd, f, L"STATIC", L"读者ID:", 0, rx + 12, 452, 55, 22, 0);
    gs->edit_loan_member_id = make_ctrl(hwnd, f, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, rx + 72, 449, 170, 23, ID_EDIT_LOAN_MEMBER_ID);
    make_ctrl(hwnd, f, L"BUTTON", L"借书", BS_PUSHBUTTON, rx + 12, 480, 72, 25, ID_BTN_BORROW);
    make_ctrl(hwnd, f, L"BUTTON", L"续借+15", BS_PUSHBUTTON, rx + 90, 480, 78, 25, ID_BTN_RENEW);
    make_ctrl(hwnd, f, L"BUTTON", L"还书", BS_PUSHBUTTON, rx + 174, 480, 68, 25, ID_BTN_RETURN);
    make_ctrl(hwnd, f, L"BUTTON", L"查看借阅记录", BS_PUSHBUTTON, rx + 12, 509, 230, 24, ID_BTN_LIST_LOANS);

    /* 底部统计栏 */
    gs->hwnd_status = make_ctrl(hwnd, f, L"STATIC", L"", 0, 16, 548, 870, 22, ID_STATUS_LABEL);

    apply_role_permissions(gs);
    reload_all_books(gs);
}

static void fill_inputs_from_selection(GuiState *gs, int sel) {
    wchar_t w_id[32] = {0}, w_title[96] = {0}, w_author[64] = {0}, w_isbn[48] = {0}, w_copies[32] = {0};
    LVITEMW item = {0};
    item.cchTextMax = 32; item.pszText = w_id; item.iSubItem = 0;
    SendMessageW(gs->hwnd_list, LVM_GETITEMTEXTW, (WPARAM)sel, (LPARAM)&item);
    item.cchTextMax = 96; item.pszText = w_title; item.iSubItem = 1;
    SendMessageW(gs->hwnd_list, LVM_GETITEMTEXTW, (WPARAM)sel, (LPARAM)&item);
    item.cchTextMax = 64; item.pszText = w_author; item.iSubItem = 2;
    SendMessageW(gs->hwnd_list, LVM_GETITEMTEXTW, (WPARAM)sel, (LPARAM)&item);
    item.cchTextMax = 48; item.pszText = w_isbn; item.iSubItem = 3;
    SendMessageW(gs->hwnd_list, LVM_GETITEMTEXTW, (WPARAM)sel, (LPARAM)&item);
    item.cchTextMax = 32; item.pszText = w_copies; item.iSubItem = 4;
    SendMessageW(gs->hwnd_list, LVM_GETITEMTEXTW, (WPARAM)sel, (LPARAM)&item);

    wchar_t *slash = wcschr(w_copies, L'/');
    wchar_t *total_str = slash ? slash + 1 : w_copies;
    while (*total_str == L' ') {
        total_str++;
    }

    if (gs->session.role == ROLE_ADMIN) {
        SetWindowTextW(gs->edit_book_id, w_id);
        SetWindowTextW(gs->edit_isbn, w_isbn);
        SetWindowTextW(gs->edit_title, w_title);
        SetWindowTextW(gs->edit_author, w_author);
        SetWindowTextW(gs->edit_copies, total_str);
    }
    SetWindowTextW(gs->edit_loan_book_id, w_id);
}

static LRESULT CALLBACK main_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    GuiState *gs = (GuiState *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTW *cs = (CREATESTRUCTW *)lp;
            gs = (GuiState *)cs->lpCreateParams;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)gs);
            build_ui(hwnd, gs);
            return 0;
        }
        case WM_NOTIFY: {
            NMHDR *nm = (NMHDR *)lp;
            if (gs != NULL && nm->idFrom == ID_LIST_BOOKS && nm->code == NM_CLICK) {
                int sel = (int)SendMessageW(gs->hwnd_list, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
                if (sel >= 0) {
                    fill_inputs_from_selection(gs, sel);
                }
            }
            return 0;
        }
        case WM_COMMAND:
            if (gs == NULL) {
                break;
            }
            switch (LOWORD(wp)) {
                case ID_BTN_SEARCH:       on_search(hwnd, gs);        break;
                case ID_BTN_RANK:         on_rank(gs);                break;
                case ID_BTN_SHOW_ALL:     reload_all_books(gs);       break;
                case ID_BTN_LOGOUT:
                    gs->want_relogin = true;
                    DestroyWindow(hwnd);
                    break;
                case ID_BTN_ADD_BOOK:     on_add_book(hwnd, gs);      break;
                case ID_BTN_UPD_BOOK:     on_update_book(hwnd, gs);   break;
                case ID_BTN_DEL_BOOK:     on_delete_book(hwnd, gs);   break;
                case ID_BTN_ADD_MEMBER:   on_add_member(hwnd, gs);    break;
                case ID_BTN_UPD_MEMBER:   on_update_member(hwnd, gs); break;
                case ID_BTN_DEL_MEMBER:   on_delete_member(hwnd, gs); break;
                case ID_BTN_LIST_MEMBERS: on_list_members(hwnd, gs);  break;
                case ID_BTN_BORROW:       on_borrow(hwnd, gs);        break;
                case ID_BTN_RENEW:        on_renew(hwnd, gs);         break;
                case ID_BTN_RETURN:       on_return(hwnd, gs);        break;
                case ID_BTN_LIST_LOANS:   on_list_loans(hwnd, gs);    break;
                default: break;
            }
            return 0;
        case WM_DESTROY:
            if (gs != NULL && gs->font != NULL) {
                DeleteObject(gs->font);
            }
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static bool show_main_window(SqliteStore *store, const AuthSession *session) {
    const wchar_t *cls_name = L"LibForLibraryGuiWnd";
    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = main_wnd_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = cls_name;
    RegisterClassExW(&wc);

    GuiState gs = {0};
    gs.store = store;
    gs.session = *session;

    wchar_t wname[64], wtitle[160];
    utf8_to_wide(session->display_name, wname, 64);
    if (session->role == ROLE_ADMIN) {
        swprintf(wtitle, 160, L"图书借阅管理系统【管理员：%ls】", wname);
    } else {
        swprintf(wtitle, 160, L"图书借阅管理系统【用户：%ls (ID: %d)】", wname, session->user_id);
    }

    HWND hwnd = CreateWindowExW(
        0, cls_name, wtitle,
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 912, 618,
        NULL, NULL, wc.hInstance, &gs);

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return gs.want_relogin;
}

void gui_run(SqliteStore *store) {
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_LISTVIEW_CLASSES};
    InitCommonControlsEx(&icc);

    while (1) {
        AuthSession session = {0};
        if (!show_login_dialog(store, &session)) {
            break;
        }
        if (!show_main_window(store, &session)) {
            break;
        }
    }
}
