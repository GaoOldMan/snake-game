/* ============================================================================
 *  snake.c —— Windows 控制台贪吃蛇（C17，零第三方依赖）
 *
 *  编译（任选其一）：
 *      gcc -std=c17 -Wall -Wextra -O0 -g3 snake.c -o snake.exe
 *      cl  /nologo /std:c17 /W4 /utf-8 /Zi /Fe:snake.exe snake.c
 *
 *  运行：
 *      snake.exe               开始游戏
 *      snake.exe --ascii       纯英文界面（控制台字体显示不出中文时用）
 *      snake.exe --selftest    自动逻辑自检，打印 PASS/FAIL 以及 ASCII 棋盘
 *      snake.exe --dump        把 Win32 渲染缓冲区转成文本打印（无需真实控制台）
 *      snake.exe --seed 123    固定随机种子（便于复现）
 *      snake.exe --help        帮助
 *
 *  操作：
 *      方向键 / WASD 移动      P 暂停      R 重开      Q 或 ESC 退出
 *
 *  实现要点：
 *      1) 逻辑与渲染分离：game_step() 只改状态，render_frame() 只写缓冲区，
 *         二者互不依赖，因此 --selftest / --dump 可以脱离真实控制台跑。
 *      2) 渲染用「整屏重建 + 一次 WriteConsoleOutputW」写入，避免闪烁和光标跳动；
 *         画面没变化时跳过 blit（脏标记），空闲时几乎不产生控制台系统调用。
 *      3) 蛇身用环形缓冲存储，前进/生长都是 O(1)，不需要搬移数组。
 *      4) 占用位图 occ[][] 记录蛇身格子：放食物 O(1) 判定、渲染 O(蛇长)
 *         直接遍历蛇身画格，不再对整个棋盘逐格扫蛇（原 O(格数×蛇长)）。
 * ==========================================================================*/

#define _CRT_SECURE_NO_WARNINGS
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600          /* 需要 SetCurrentConsoleFontEx / GetCurrentConsoleFontEx（Vista+） */
#endif
#include <windows.h>
#include <conio.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

/* ============================== 可调参数 ================================= */

#define BOARD_W      32                 /* 棋盘宽（格） */
#define BOARD_H      20                 /* 棋盘高（格） */
#define CELL_COLS    2                  /* 每格占 2 个字符宽，视觉上接近正方形 */
#define MAX_CELLS    (BOARD_W * BOARD_H)
#define INIT_LEN     3                  /* 初始蛇长 */
#define FOOD_SCORE   10                 /* 吃一个食物得分 */
#define LEVEL_EVERY  5                  /* 每吃 5 个食物升 1 级 */
#define BASE_STEP_MS 140                /* 1 级时每步毫秒数 */
#define MIN_STEP_MS  55                 /* 速度上限（毫秒越小越快） */

#define VIEW_W       (BOARD_W * CELL_COLS + 2)
#define VIEW_H       (BOARD_H + 5)

/* 视图行布局 */
#define ROW_TITLE    0
#define ROW_STATUS   1
#define ROW_TOP      2
#define ROW_BOARD    3
#define ROW_BOTTOM   (ROW_BOARD + BOARD_H)
#define ROW_HELP     (ROW_BOTTOM + 1)

/* 颜色属性（Windows 控制台 16 色位掩码） */
#define ATTR_PLAIN   (FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE)
#define ATTR_DIM     (ATTR_PLAIN | FOREGROUND_INTENSITY)
#define ATTR_TITLE   (FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY)
#define ATTR_SNAKE   (FOREGROUND_GREEN)
#define ATTR_HEAD    (FOREGROUND_GREEN | FOREGROUND_INTENSITY)
#define ATTR_FOOD    (FOREGROUND_RED | FOREGROUND_INTENSITY)
#define ATTR_WALL    (FOREGROUND_BLUE | FOREGROUND_GREEN | FOREGROUND_INTENSITY)
#define ATTR_PANEL   (ATTR_PLAIN | FOREGROUND_INTENSITY | BACKGROUND_BLUE)
#define ATTR_PANEL_T (FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY | BACKGROUND_BLUE)

/* ================================ 类型 =================================== */

typedef enum { DIR_UP = 0, DIR_RIGHT = 1, DIR_DOWN = 2, DIR_LEFT = 3 } Dir;

typedef struct { int x, y; } Point;

typedef struct {
    Point    ring[MAX_CELLS];   /* 蛇身环形缓冲：ring[(head - i + N) % N] 是第 i 节 */
    int      head;              /* 蛇头在 ring 中的下标 */
    int      len;               /* 蛇身长度 */
    bool     occ[BOARD_H][BOARD_W];   /* 占用位图：蛇身格子集合（与 ring 保持同步） */
    Dir      dir;               /* 当前方向 */
    Dir      pending[2];        /* 输入缓冲：最多缓存 2 次转向，避免快速按键丢失 */
    int      pending_n;
    Point    food;
    int      score, level, best;
    uint32_t rng;               /* xorshift32 状态 */
    bool     alive, paused, won;
} Game;

/* 界面文案：中文 / 纯英文两套 */
typedef struct {
    const wchar_t *title;
    const wchar_t *status_fmt;   /* 参数顺序：得分 等级 最高分 */
    const wchar_t *help;
    const wchar_t *over_title;
    const wchar_t *win_title;
    const wchar_t *over_fmt;     /* 参数顺序：得分 长度 */
    const wchar_t *over_hint;
    const wchar_t *pause_title;
    const wchar_t *pause_hint;
} Strings;

static const Strings STR_CJK = {
    L"贪 吃 蛇   ·   S N A K E",
    L"得分 %d      等级 %d      最高分 %d",
    L"方向键/WASD 移动      P 暂停      R 重开      Q 退出",
    L"游 戏 结 束",
    L"恭 喜 通 关",
    L"本局得分 %d      蛇身长度 %d",
    L"按 R 重新开始      Q / ESC 退出",
    L"已 暂 停",
    L"按 P 继续游戏"
};

static const Strings STR_ASCII = {
    L"S N A K E",
    L"Score %d      Level %d      Best %d",
    L"Arrows/WASD move      P pause      R restart      Q quit",
    L"G A M E   O V E R",
    L"Y O U   W I N",
    L"Score %d      Length %d",
    L"Press R to restart      Q / ESC to quit",
    L"P A U S E D",
    L"Press P to resume"
};

static const Strings *S = &STR_CJK;     /* 当前文案 */
static wchar_t GLYPH_FILL = L'\u2588';  /* 实心方块；--ascii 时换成 '#' */
static CHAR_INFO g_cells[VIEW_W * VIEW_H];   /* 渲染缓冲区（整屏） */

/* ============================ 游戏逻辑 =================================== */

static Point snake_at(const Game *g, int i)
{
    int idx = (g->head - i + MAX_CELLS) % MAX_CELLS;   /* i = 0 表示蛇头 */
    return g->ring[idx];
}

static bool cell_on_snake(const Game *g, int x, int y, int *index_from_head)
{
    for (int i = 0; i < g->len; ++i) {
        Point p = snake_at(g, i);
        if (p.x == x && p.y == y) {
            if (index_from_head) *index_from_head = i;
            return true;
        }
    }
    return false;
}

/* 占用位图维护：与 ring 的增删保持同步（只在 game_reset / game_step / set_snake 里改） */
static void occ_set(Game *g, int x, int y, bool v)
{
    if (x >= 0 && x < BOARD_W && y >= 0 && y < BOARD_H) g->occ[y][x] = v;
}

static uint32_t rng_next(Game *g)                 /* xorshift32，确定性随机 */
{
    uint32_t x = g->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g->rng = x ? x : 0x9E3779B9u;
    return g->rng;
}

static void place_food(Game *g)
{
    if (g->len >= MAX_CELLS) {                    /* 棋盘被填满 => 通关 */
        g->won = true;
        g->alive = false;
        return;
    }
    for (int tries = 0; tries < 1000; ++tries) {  /* 随机采样（O(1) 判定占用） */
        int x = (int)(rng_next(g) % BOARD_W);
        int y = (int)(rng_next(g) % BOARD_H);
        if (!g->occ[y][x]) { g->food.x = x; g->food.y = y; return; }
    }
    for (int y = 0; y < BOARD_H; ++y) {           /* 兜底：线性扫描第一个空格 */
        for (int x = 0; x < BOARD_W; ++x) {
            if (!g->occ[y][x]) { g->food.x = x; g->food.y = y; return; }
        }
    }
}

static void game_reset(Game *g, uint32_t seed)
{
    int best = g->best;                            /* 最高分跨局保留 */
    int cx = BOARD_W / 2, cy = BOARD_H / 2;

    g->head = 0;
    g->len = INIT_LEN;
    g->dir = DIR_RIGHT;
    g->pending_n = 0;
    g->score = 0;
    g->level = 1;
    g->alive = true;
    g->paused = false;
    g->won = false;
    g->best = best;
    g->rng = seed ? seed : 0x1234567u;

    memset(g->occ, 0, sizeof g->occ);
    for (int i = 0; i < INIT_LEN; ++i) {           /* 蛇身从中心向左铺开 */
        Point p = { cx - i, cy };
        g->ring[(g->head - i + MAX_CELLS) % MAX_CELLS] = p;
        occ_set(g, p.x, p.y, true);
    }
    place_food(g);
}

static void game_turn(Game *g, Dir d)
{
    if (g->pending_n >= 2) return;                             /* 缓冲已满 */
    Dir ref = (g->pending_n > 0) ? g->pending[g->pending_n - 1] : g->dir;
    if (d == ref) return;                                      /* 同方向忽略 */
    if (((int)d + 2) % 4 == (int)ref) return;                   /* 禁止 180° 掉头 */
    g->pending[g->pending_n++] = d;
}

static int step_interval_ms(const Game *g)
{
    int ms = BASE_STEP_MS - (g->level - 1) * 12;
    return ms < MIN_STEP_MS ? MIN_STEP_MS : ms;
}

/* 前进一格。返回 false 表示这一步之后游戏结束。 */
static bool game_step(Game *g)
{
    if (!g->alive) return false;

    while (g->pending_n > 0) {                     /* 每次只消费一个转向 */
        Dir d = g->pending[0];
        memmove(&g->pending[0], &g->pending[1], sizeof(Dir) * (size_t)(g->pending_n - 1));
        g->pending_n--;
        if (d == g->dir) continue;
        if (((int)d + 2) % 4 == (int)g->dir) continue;
        g->dir = d;
        break;
    }

    Point nh = snake_at(g, 0);
    switch (g->dir) {
        case DIR_UP:    nh.y--; break;
        case DIR_DOWN:  nh.y++; break;
        case DIR_LEFT:  nh.x--; break;
        case DIR_RIGHT: nh.x++; break;
    }

    if (nh.x < 0 || nh.x >= BOARD_W || nh.y < 0 || nh.y >= BOARD_H) {
        g->alive = false;                          /* 撞墙 */
        return false;
    }

    bool eat = (nh.x == g->food.x && nh.y == g->food.y);
    /* 不吃食物时，尾格会在本帧让开，所以撞到尾巴不算死 */
    Point tail = snake_at(g, g->len - 1);
    if (g->occ[nh.y][nh.x]) {
        bool is_tail = (nh.x == tail.x && nh.y == tail.y);
        if (eat || !is_tail) {
            g->alive = false;                      /* 撞自己 */
            return false;
        }
    }

    if (!eat) {                                    /* 旧尾格本帧让开，先从位图摘除 */
        occ_set(g, tail.x, tail.y, false);
    }
    g->head = (g->head + 1) % MAX_CELLS;           /* 写入新蛇头（旧尾格自动失效） */
    g->ring[g->head] = nh;
    occ_set(g, nh.x, nh.y, true);

    if (eat) {
        g->len++;
        g->score += FOOD_SCORE;
        int lvl = 1 + g->score / (FOOD_SCORE * LEVEL_EVERY);
        if (lvl > g->level) g->level = lvl;
        if (g->score > g->best) g->best = g->score;
        place_food(g);
    }
    return g->alive;
}

/* ============================== 渲染 ===================================== */

static void cell_put(int x, int y, wchar_t ch, WORD attr)
{
    if (x < 0 || y < 0 || x >= VIEW_W || y >= VIEW_H) return;
    CHAR_INFO *c = &g_cells[y * VIEW_W + x];
    c->Char.UnicodeChar = ch;
    c->Attributes = attr;
}

static void text_put(int x, int y, const wchar_t *s, WORD attr)
{
    for (; *s; ++s, ++x) cell_put(x, y, *s, attr);
}

static void text_put_center(int row, const wchar_t *s, WORD attr)
{
    int len = (int)wcslen(s);
    text_put((VIEW_W - len) / 2, row, s, attr);
}

static void overlay_box(const wchar_t *l1, const wchar_t *l2, const wchar_t *l3)
{
    size_t need = wcslen(l1);
    if (wcslen(l2) > need) need = wcslen(l2);
    if (wcslen(l3) > need) need = wcslen(l3);
    int w = (int)need + 8;
    if (w > VIEW_W - 4) w = VIEW_W - 4;
    const int h = 7;
    int x0 = (VIEW_W - w) / 2;
    int y0 = ROW_BOARD + (BOARD_H - h) / 2;
    if (y0 < ROW_BOARD) y0 = ROW_BOARD;

    for (int y = y0; y < y0 + h; ++y) {            /* 面板底色 */
        for (int x = x0; x < x0 + w; ++x) cell_put(x, y, L' ', ATTR_PANEL);
    }
    for (int x = x0; x < x0 + w; ++x) {            /* 上下边框 */
        cell_put(x, y0, GLYPH_FILL, ATTR_PANEL_T);
        cell_put(x, y0 + h - 1, GLYPH_FILL, ATTR_PANEL_T);
    }
    for (int y = y0; y < y0 + h; ++y) {            /* 左右边框 */
        cell_put(x0, y, GLYPH_FILL, ATTR_PANEL_T);
        cell_put(x0 + w - 1, y, GLYPH_FILL, ATTR_PANEL_T);
    }
    text_put(x0 + (w - (int)wcslen(l1)) / 2, y0 + 2, l1, ATTR_PANEL_T);
    text_put(x0 + (w - (int)wcslen(l2)) / 2, y0 + 3, l2, ATTR_PANEL);
    text_put(x0 + (w - (int)wcslen(l3)) / 2, y0 + 4, l3, ATTR_PANEL);
}

/* 只写缓冲区，不碰任何控制台 API —— 所以自检/dump 也能调用 */
static void render_frame(const Game *g)
{
    wchar_t buf[128];

    for (int i = 0; i < VIEW_W * VIEW_H; ++i) {     /* 整屏清为空格 */
        g_cells[i].Char.UnicodeChar = L' ';
        g_cells[i].Attributes = ATTR_PLAIN;
    }

    text_put_center(ROW_TITLE, S->title, ATTR_TITLE);
    swprintf(buf, 128, S->status_fmt, g->score, g->level, g->best);
    text_put_center(ROW_STATUS, buf, ATTR_DIM);

    for (int x = 0; x < VIEW_W; ++x) {              /* 上下墙 */
        cell_put(x, ROW_TOP, GLYPH_FILL, ATTR_WALL);
        cell_put(x, ROW_BOTTOM, GLYPH_FILL, ATTR_WALL);
    }
    for (int y = ROW_BOARD; y < ROW_BOTTOM; ++y) {  /* 左右墙 */
        cell_put(0, y, GLYPH_FILL, ATTR_WALL);
        cell_put(VIEW_W - 1, y, GLYPH_FILL, ATTR_WALL);
    }

    for (int i = 0; i < g->len; ++i) {              /* 蛇身：直接遍历画格，O(蛇长) */
        Point p = snake_at(g, i);
        int sx = 1 + p.x * CELL_COLS;
        int sy = ROW_BOARD + p.y;
        WORD attr = (i == 0) ? ATTR_HEAD : ATTR_SNAKE;
        for (int k = 0; k < CELL_COLS; ++k) cell_put(sx + k, sy, GLYPH_FILL, attr);
    }
    {                                               /* 食物 */
        int sx = 1 + g->food.x * CELL_COLS;
        int sy = ROW_BOARD + g->food.y;
        for (int k = 0; k < CELL_COLS; ++k) cell_put(sx + k, sy, GLYPH_FILL, ATTR_FOOD);
    }

    text_put_center(ROW_HELP, S->help, ATTR_DIM);

    if (!g->alive) {
        swprintf(buf, 128, S->over_fmt, g->score, g->len);
        overlay_box(g->won ? S->win_title : S->over_title, buf, S->over_hint);
    } else if (g->paused) {
        overlay_box(S->pause_title, L"", S->pause_hint);
    }
}

static void screen_blit(HANDLE hOut)
{
    COORD size   = { (SHORT)VIEW_W, (SHORT)VIEW_H };
    COORD origin = { 0, 0 };
    SMALL_RECT region = { 0, 0, (SHORT)(VIEW_W - 1), (SHORT)(VIEW_H - 1) };
    WriteConsoleOutputW(hOut, g_cells, size, origin, &region);
}

/* 把渲染缓冲区转成可读文本（供 --dump / 自检使用，不需要真实控制台） */
static void dump_frame(FILE *out)
{
    for (int y = 0; y < VIEW_H; ++y) {
        for (int x = 0; x < VIEW_W; ++x) {
            wchar_t ch = g_cells[y * VIEW_W + x].Char.UnicodeChar;
            char c = ' ';
            if (ch == L' ') c = ' ';
            else if (ch < 128) c = (char)ch;
            else c = '#';
            fputc(c, out);
        }
        fputc('\n', out);
    }
}

/* ============================== 控制台 =================================== */

/* --------------------------- 字体与窗口尺寸 -------------------------------
 * 默认的小号控制台字体（Consolas / 点阵字体）有两个毛病：
 *   1) 字号太小，66x25 的棋盘挤成一小团；
 *   2) 不含中文字形，中文只能靠字体回退硬塞进双宽格子里，看着又窄又挤。
 * 所以启动时用 SetCurrentConsoleFontEx 换成一个带中文的等宽字体，并挑一个
 * 「能完整放下棋盘」的最大字号。任何一步失败都不影响游戏（例如 Windows
 * Terminal 的伪控制台可能忽略这个 API），此时保持原样。
 * ------------------------------------------------------------------------*/

/* 字体名与字符高度（像素）；宽度按控制台惯例取 height/2（半角一格、全角两格） */
static bool set_console_font(HANDLE hOut, const wchar_t *face, short cell_h)
{
    CONSOLE_FONT_INFOEX fi;
    memset(&fi, 0, sizeof fi);
    fi.cbSize = sizeof fi;
    fi.nFont = 0;
    fi.dwFontSize.X = (SHORT)(cell_h / 2);
    fi.dwFontSize.Y = cell_h;
    fi.FontFamily = FF_DONTCARE;
    fi.FontWeight = 400;                 /* 常规字重；想要粗体改成 700 */
    wcsncpy(fi.FaceName, face, LF_FACESIZE - 1);
    fi.FaceName[LF_FACESIZE - 1] = L'\0';
    return SetCurrentConsoleFontEx(hOut, FALSE, &fi) != 0;
}

static void console_resize_to_board(HANDLE hOut)
{
    SMALL_RECT tiny = { 0, 0, 1, 1 };
    COORD  size = { (SHORT)VIEW_W, (SHORT)VIEW_H };
    SMALL_RECT win = { 0, 0, (SHORT)(VIEW_W - 1), (SHORT)(VIEW_H - 1) };
    SetConsoleWindowInfo(hOut, TRUE, &tiny);          /* 先缩小，避免窗口大于缓冲区时设置失败 */
    SetConsoleScreenBufferSize(hOut, size);
    SetConsoleWindowInfo(hOut, TRUE, &win);
}

static bool board_fully_visible(HANDLE hOut)
{
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    if (!GetConsoleScreenBufferInfo(hOut, &csbi)) return true;   /* 查不到就别纠结 */
    return (csbi.srWindow.Right - csbi.srWindow.Left + 1) >= VIEW_W &&
           (csbi.srWindow.Bottom - csbi.srWindow.Top + 1) >= VIEW_H;
}

/* 从这个字号开始逐级缩小，直到棋盘能完整显示（屏幕太小就别硬撑） */
static bool font_try_apply(HANDLE hOut, const wchar_t *face, short want_h)
{
    for (short h = want_h; h >= 12; h = (short)(h - 2)) {
        if (!set_console_font(hOut, face, h)) return false;   /* 字体装不上，换下一个候选 */
        console_resize_to_board(hOut);
        if (board_fully_visible(hOut)) return true;
    }
    return true;
}

/* 把「实际生效的字体和字号」写进窗口标题 —— 顺手也能当排错信息看。
   font_ok == false 表示字体没能换（控制台拒绝了，例如 Windows Terminal 的伪控制台会忽略它）。 */
static void console_set_title(HANDLE hOut, bool use_ascii, bool font_ok)
{
    CONSOLE_FONT_INFOEX fi;
    wchar_t buf[192];
    memset(&fi, 0, sizeof fi);
    fi.cbSize = sizeof fi;
    if (GetCurrentConsoleFontEx(hOut, FALSE, &fi) && fi.FaceName[0]) {
        if (use_ascii)
            swprintf(buf, 192, L"SNAKE (C)  -  %ls  %dx%d px",
                     fi.FaceName, (int)fi.dwFontSize.X, (int)fi.dwFontSize.Y);
        else
            swprintf(buf, 192, L"贪吃蛇 SNAKE (C)  ·  %ls  %dx%d px",
                     fi.FaceName, (int)fi.dwFontSize.X, (int)fi.dwFontSize.Y);
    } else {
        wcscpy(buf, use_ascii ? L"SNAKE (C)" : L"贪吃蛇 SNAKE (C)");
    }
    if (!font_ok) {
        wcscat(buf, use_ascii ? L"   (font not applied - Ctrl+wheel to zoom)"
                              : L"   (字体未生效 -> 用 Ctrl+滚轮 调字号)");
    }
    SetConsoleTitleW(buf);
}

/* want_h == 0 表示 --no-font：不动字体，只调整窗口 */
static void console_setup(HANDLE hOut, const wchar_t *face, short want_h, bool use_ascii)
{
    CONSOLE_CURSOR_INFO ci;
    if (GetConsoleCursorInfo(hOut, &ci)) {
        ci.bVisible = FALSE;
        SetConsoleCursorInfo(hOut, &ci);
    }
    SetConsoleOutputCP(CP_UTF8);                  /* 让 printf 的中文也正常 */

    bool font_ok = false;
    if (want_h > 0) {
        /* 候选字体：前几个是等宽且带中文字形的，最后用 Consolas 兜底 */
        static const wchar_t *const cjk_faces[]   = { L"NSimSun", L"SimSun", L"MS Gothic", L"Consolas" };
        static const wchar_t *const ascii_faces[] = { L"Consolas", L"Lucida Console", L"NSimSun" };
        const wchar_t *const *list = use_ascii ? ascii_faces : cjk_faces;
        size_t n = use_ascii ? (sizeof ascii_faces / sizeof ascii_faces[0])
                             : (sizeof cjk_faces / sizeof cjk_faces[0]);
        if (face && *face) {
            font_ok = font_try_apply(hOut, face, want_h);     /* 用户指定了就只用它 */
        } else {
            for (size_t i = 0; i < n; ++i) {
                if (font_try_apply(hOut, list[i], want_h)) { font_ok = true; break; }
            }
        }
    }
    console_resize_to_board(hOut);
    console_set_title(hOut, use_ascii, font_ok || want_h == 0);
}

static void console_restore(HANDLE hOut, const Game *g)
{
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    DWORD written = 0;
    COORD home = { 0, 0 };

    if (GetConsoleScreenBufferInfo(hOut, &csbi)) {
        DWORD cells = (DWORD)csbi.dwSize.X * (DWORD)csbi.dwSize.Y;
        FillConsoleOutputCharacterW(hOut, L' ', cells, home, &written);
        FillConsoleOutputAttribute(hOut, ATTR_PLAIN, cells, home, &written);
    }
    CONSOLE_CURSOR_INFO ci;
    if (GetConsoleCursorInfo(hOut, &ci)) {
        ci.bVisible = TRUE;
        SetConsoleCursorInfo(hOut, &ci);
    }
    SetConsoleCursorPosition(hOut, home);
    printf("游戏结束：本局得分 %d，等级 %d，最高分 %d\n", g->score, g->level, g->best);
    fflush(stdout);
}

/* ============================== 输入 ===================================== */

/* 处理本次轮询里积累的按键。返回是否有按键被消费（= 画面可能变化，需要重画）。 */
static bool handle_input(Game *g, bool *quit)
{
    bool acted = false;
    while (_kbhit()) {
        acted = true;
        int c = _getch();
        if (c == 0 || c == 0xE0) {                 /* 方向键：前缀 + 扫描码 */
            int c2 = _getch();
            switch (c2) {
                case 72: game_turn(g, DIR_UP);    break;
                case 80: game_turn(g, DIR_DOWN);  break;
                case 75: game_turn(g, DIR_LEFT);  break;
                case 77: game_turn(g, DIR_RIGHT); break;
                default: break;
            }
            continue;
        }
        switch (c) {
            case 'w': case 'W': game_turn(g, DIR_UP);    break;
            case 's': case 'S': game_turn(g, DIR_DOWN);  break;
            case 'a': case 'A': game_turn(g, DIR_LEFT);  break;
            case 'd': case 'D': game_turn(g, DIR_RIGHT); break;
            case 'p': case 'P': if (g->alive) g->paused = !g->paused; break;
            case 'r': case 'R': game_reset(g, (uint32_t)GetTickCount64()); break;
            case 'q': case 'Q': case 27: *quit = true; break;
            default: break;
        }
    }
    return acted;
}

/* ============================== 自检 ===================================== */

static int g_fail;

static void check(bool ok, const char *name)
{
    printf("[%s] %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) ++g_fail;
}

static void set_snake(Game *g, const Point *pts, int n, Dir d)
{
    g->len = n;
    g->head = 0;
    memset(g->occ, 0, sizeof g->occ);
    g->ring[0] = pts[0];                           /* pts[0] 是蛇头 */
    occ_set(g, pts[0].x, pts[0].y, true);
    for (int i = 1; i < n; ++i) {
        g->ring[(MAX_CELLS - i) % MAX_CELLS] = pts[i];
        occ_set(g, pts[i].x, pts[i].y, true);
    }
    g->dir = d;
    g->pending_n = 0;
    g->alive = true;
    g->won = false;
}

static void print_ascii_board(const Game *g)
{
    printf("     ");
    for (int x = 0; x < BOARD_W; ++x) putchar(x % 10 == 0 ? '|' : '-');
    putchar('\n');
    for (int y = 0; y < BOARD_H; ++y) {
        printf("%3d  ", y);
        for (int x = 0; x < BOARD_W; ++x) {
            char ch = '.';
            int idx = -1;
            if (cell_on_snake(g, x, y, &idx)) ch = (idx == 0) ? '@' : 'o';
            else if (g->food.x == x && g->food.y == y) ch = '*';
            putchar(ch);
        }
        putchar('\n');
    }
    printf("蛇长=%d  得分=%d  等级=%d  存活=%s  蛇头(%d,%d)  食物(%d,%d)\n",
           g->len, g->score, g->level, g->alive ? "是" : "否",
           snake_at(g, 0).x, snake_at(g, 0).y, g->food.x, g->food.y);
}

static int run_selftest(void)
{
    S = &STR_ASCII;                                /* 自检输出保持纯 ASCII */
    GLYPH_FILL = L'#';

    /* T1 初始化 ---------------------------------------------------------- */
    Game a;
    memset(&a, 0, sizeof a);
    game_reset(&a, 1);
    Point h0 = snake_at(&a, 0);
    check(a.len == INIT_LEN && a.dir == DIR_RIGHT && a.alive, "T1 初始化: 长度=3, 方向=右, 存活");
    check(h0.x == BOARD_W / 2 && h0.y == BOARD_H / 2, "T1 初始化: 蛇头位于棋盘中心");
    check(!(a.food.x == h0.x && a.food.y == h0.y) &&
          a.food.x >= 0 && a.food.x < BOARD_W && a.food.y >= 0 && a.food.y < BOARD_H,
          "T1 初始化: 食物位置合法且未落在蛇身上");

    /* T2 直行 ------------------------------------------------------------ */
    Game b;
    memset(&b, 0, sizeof b);
    game_reset(&b, 7);
    b.food.x = 0; b.food.y = 0;                    /* 食物挪到角落，避免干扰 */
    Point hb = snake_at(&b, 0);
    bool ok2 = game_step(&b);
    Point hb2 = snake_at(&b, 0);
    check(ok2 && b.alive && hb2.x == hb.x + 1 && hb2.y == hb.y && b.len == INIT_LEN,
          "T2 前进: 蛇头右移一格, 长度不变");

    /* T3 禁止 180° 掉头 -------------------------------------------------- */
    Game c;
    memset(&c, 0, sizeof c);
    game_reset(&c, 3);
    c.food.x = 0; c.food.y = 0;
    game_turn(&c, DIR_LEFT);
    game_step(&c);
    check(c.dir == DIR_RIGHT && snake_at(&c, 0).x == BOARD_W / 2 + 1,
          "T3 反向键被忽略: 180° 掉头无效");

    /* T4 输入缓冲 -------------------------------------------------------- */
    Game d;
    memset(&d, 0, sizeof d);
    game_reset(&d, 5);
    d.food.x = 0; d.food.y = 0;
    game_turn(&d, DIR_UP);
    game_turn(&d, DIR_LEFT);
    game_step(&d);
    check(d.dir == DIR_UP, "T4 输入缓冲: 连续两次转向, 第一步朝上");
    game_step(&d);
    check(d.dir == DIR_LEFT, "T4 输入缓冲: 第二步朝左（转向未丢失）");

    /* T5 撞墙 ------------------------------------------------------------ */
    Game e;
    memset(&e, 0, sizeof e);
    game_reset(&e, 9);
    const Point p5[3] = { { BOARD_W - 1, 5 }, { BOARD_W - 2, 5 }, { BOARD_W - 3, 5 } };
    set_snake(&e, p5, 3, DIR_RIGHT);
    e.food.x = 0; e.food.y = 0;
    bool alive5 = game_step(&e);
    check(!alive5 && !e.alive, "T5 撞墙: 游戏结束");

    /* T6 吃食物 ---------------------------------------------------------- */
    Game f;
    memset(&f, 0, sizeof f);
    game_reset(&f, 11);
    Point hf = snake_at(&f, 0);
    f.food.x = hf.x + 1; f.food.y = hf.y;
    int len0 = f.len, sc0 = f.score;
    game_step(&f);
    check(f.alive && f.len == len0 + 1 && f.score == sc0 + FOOD_SCORE,
          "T6 吃食物: 蛇长 +1 且得分 +10");
    int idx = -1;
    check(!cell_on_snake(&f, f.food.x, f.food.y, &idx), "T6 吃食物: 重新生成的食物不在蛇身上");

    /* T7 撞自己 ---------------------------------------------------------- */
    Game g7;
    memset(&g7, 0, sizeof g7);
    game_reset(&g7, 13);
    const Point p7[6] = { { 5, 5 }, { 5, 6 }, { 5, 7 }, { 6, 7 }, { 6, 6 }, { 6, 5 } };
    set_snake(&g7, p7, 6, DIR_DOWN);
    g7.food.x = 0; g7.food.y = 0;
    bool alive7 = game_step(&g7);
    check(!alive7 && !g7.alive, "T7 撞自己: 游戏结束");

    /* T8 追尾不算死 ------------------------------------------------------ */
    Game h;
    memset(&h, 0, sizeof h);
    game_reset(&h, 17);
    const Point p8[4] = { { 5, 5 }, { 5, 4 }, { 4, 4 }, { 4, 5 } };
    set_snake(&h, p8, 4, DIR_LEFT);
    h.food.x = 0; h.food.y = 0;
    game_step(&h);
    check(h.alive && h.len == 4, "T8 追尾: 移入本帧会让开的尾格不算碰撞");

    /* T9 环形缓冲一致性 -------------------------------------------------- */
    Game k;
    memset(&k, 0, sizeof k);
    game_reset(&k, 19);
    const Point p9[3] = { { 5, 10 }, { 4, 10 }, { 3, 10 } };
    set_snake(&k, p9, 3, DIR_RIGHT);
    k.food.x = 0; k.food.y = 0;
    for (int i = 0; i < 20 && k.alive; ++i) game_step(&k);
    bool contiguous = true, distinct = true;
    for (int i = 0; i + 1 < k.len; ++i) {
        Point u = snake_at(&k, i), v = snake_at(&k, i + 1);
        if (abs(u.x - v.x) + abs(u.y - v.y) != 1) contiguous = false;
    }
    for (int i = 0; i < k.len; ++i) {
        for (int j = i + 1; j < k.len; ++j) {
            Point u = snake_at(&k, i), v = snake_at(&k, j);
            if (u.x == v.x && u.y == v.y) distinct = false;
        }
    }
    check(k.alive && k.len == INIT_LEN && snake_at(&k, 0).x == 25 && contiguous,
          "T9 环形缓冲: 连续行进 20 步后蛇身仍逐格相连");
    check(distinct, "T9 环形缓冲: 蛇身各节无重叠");

    /* T10 随机数确定性 --------------------------------------------------- */
    Game x1, x2;
    memset(&x1, 0, sizeof x1);
    memset(&x2, 0, sizeof x2);
    game_reset(&x1, 2024);
    game_reset(&x2, 2024);
    check(x1.food.x == x2.food.x && x1.food.y == x2.food.y,
          "T10 随机数: 相同种子得到相同食物位置");

    /* T11 升级与速度 ----------------------------------------------------- */
    Game m;
    memset(&m, 0, sizeof m);
    game_reset(&m, 23);
    m.score = FOOD_SCORE * (LEVEL_EVERY - 1);      /* 再吃一个就升级 */
    Point hm = snake_at(&m, 0);
    m.food.x = hm.x + 1; m.food.y = hm.y;
    game_step(&m);
    check(m.score == FOOD_SCORE * LEVEL_EVERY && m.level == 2, "T11 升级: 得分到阈值后等级 +1");
    check(step_interval_ms(&m) < BASE_STEP_MS, "T11 升级: 等级越高每步间隔越短");
    Game n;
    memset(&n, 0, sizeof n);
    n.level = 999;
    check(step_interval_ms(&n) == MIN_STEP_MS, "T11 升级: 速度存在下限");

    /* T12 渲染缓冲区 ----------------------------------------------------- */
    a.food.x = 0; a.food.y = 0;                    /* 固定食物，便于断言空白格 */
    render_frame(&a);
    check(g_cells[ROW_TOP * VIEW_W + 0].Char.UnicodeChar == GLYPH_FILL,
          "T12 渲染: 上边框已绘制");
    check(g_cells[(ROW_BOARD + 0) * VIEW_W + (1 + (BOARD_W - 1) * CELL_COLS)].Char.UnicodeChar == L' ',
          "T12 渲染: 棋盘空白格为空格");
    check(g_cells[(ROW_BOARD + BOARD_H / 2) * VIEW_W + (1 + (BOARD_W / 2) * CELL_COLS)].Attributes == ATTR_HEAD,
          "T12 渲染: 蛇头颜色属性正确");
    check(g_cells[(ROW_BOARD + 0) * VIEW_W + (1 + 0 * CELL_COLS)].Attributes == ATTR_FOOD,
          "T12 渲染: 食物颜色属性正确");

    printf("\n-- 渲染缓冲区 (VIEW %dx%d, '#'=非 ASCII 字符) --\n", VIEW_W, VIEW_H);
    dump_frame(stdout);
    printf("\n-- 逻辑棋盘 (%d x %d) --\n", BOARD_W, BOARD_H);
    print_ascii_board(&a);

    printf("\n自检结束: %s（失败 %d 项）\n", g_fail == 0 ? "ALL PASS" : "HAS FAILURE", g_fail);
    return g_fail == 0 ? 0 : 1;
}

/* ============================== 入口 ===================================== */

/* 命令行参数是窄字符串，字体名要转成宽字符（先按 UTF-8，失败再退回系统 ANSI 代码页） */
static void widen(const char *src, wchar_t *dst, size_t cap)
{
    if (cap == 0) return;
    if (MultiByteToWideChar(CP_UTF8, 0, src, -1, dst, (int)cap) <= 0)
        MultiByteToWideChar(CP_ACP, 0, src, -1, dst, (int)cap);
    dst[cap - 1] = L'\0';
}

static void print_help(void)
{
    printf(
        "snake.exe —— Windows 控制台贪吃蛇 (C17)\n"
        "\n"
        "  snake.exe               开始游戏\n"
        "  snake.exe --ascii       纯英文界面（控制台字体显示不出中文时用）\n"
        "  snake.exe --font 新宋体  指定控制台字体（默认自动挑等宽中文字体）\n"
        "  snake.exe --font-size 28 字体像素高度，12..40，默认 24（越大画面越大）\n"
        "  snake.exe --no-font     不修改控制台字体，只调整窗口大小\n"
        "  snake.exe --selftest    自动逻辑自检（打印 PASS/FAIL + ASCII 棋盘）\n"
        "  snake.exe --dump        把渲染缓冲区转成文本打印（无需真实控制台）\n"
        "  snake.exe --seed 123    固定随机种子\n"
        "  snake.exe --help        显示本帮助\n"
        "\n"
        "  操作: 方向键/WASD 移动   P 暂停   R 重开   Q 或 ESC 退出\n");
}

int main(int argc, char **argv)
{
    bool ascii = false, selftest = false, dump = false, no_font = false;
    uint32_t seed = (uint32_t)time(NULL);
    wchar_t fontFace[LF_FACESIZE];
    int font_h = 24;
    fontFace[0] = L'\0';

    for (int i = 1; i < argc; ++i) {
        const char *a = argv[i];
        if (!strcmp(a, "--help") || !strcmp(a, "-h")) { print_help(); return 0; }
        else if (!strcmp(a, "--ascii"))    ascii = true;
        else if (!strcmp(a, "--selftest")) selftest = true;
        else if (!strcmp(a, "--dump"))     dump = true;
        else if (!strcmp(a, "--no-font"))  no_font = true;
        else if (!strcmp(a, "--font") && i + 1 < argc) widen(argv[++i], fontFace, LF_FACESIZE);
        else if (!strcmp(a, "--font-size") && i + 1 < argc) {
            int v = atoi(argv[++i]);
            if (v < 12 || v > 40) { fprintf(stderr, "--font-size must be 12..40\n"); return 2; }
            font_h = v;
        }
        else if (!strcmp(a, "--seed") && i + 1 < argc) seed = (uint32_t)strtoul(argv[++i], NULL, 10);
        else {
            fprintf(stderr, "unknown option: %s (try --help)\n", a);
            return 2;
        }
    }

    if (selftest) return run_selftest();

    S = ascii ? &STR_ASCII : &STR_CJK;
    GLYPH_FILL = ascii ? L'#' : L'\u2588';

    if (dump) {                                    /* 无需控制台的渲染预览 */
        Game g;
        memset(&g, 0, sizeof g);
        game_reset(&g, seed);
        game_turn(&g, DIR_UP);   game_step(&g);
        game_turn(&g, DIR_LEFT); game_step(&g);
        for (int i = 0; i < 4; ++i) game_step(&g);
        render_frame(&g);
        printf("-- render buffer (VIEW %dx%d) --\n", VIEW_W, VIEW_H);
        dump_frame(stdout);
        printf("alive=%d score=%d len=%d level=%d head=(%d,%d) food=(%d,%d)\n",
               (int)g.alive, g.score, g.len, g.level,
               snake_at(&g, 0).x, snake_at(&g, 0).y, g.food.x, g.food.y);
        return 0;
    }

    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (hOut == INVALID_HANDLE_VALUE || !GetConsoleMode(hOut, &mode)) {
        fprintf(stderr,
                "snake: this program needs a real console window.\n"
                "       In VS Code press F5 (external console), or use --selftest / --dump.\n");
        return 1;
    }

    console_setup(hOut, fontFace, no_font ? 0 : (short)font_h, ascii);

    Game g;
    memset(&g, 0, sizeof g);
    game_reset(&g, seed);

    ULONGLONG last = GetTickCount64();
    bool quit = false;
    bool redraw = true;                            /* 首帧必须画 */
    while (!quit) {
        bool acted = handle_input(&g, &quit);
        ULONGLONG now = GetTickCount64();
        if (!g.alive || g.paused) {
            last = now;                            /* 暂停/死亡时不累积时间 */
        } else if (now - last >= (ULONGLONG)step_interval_ms(&g)) {
            game_step(&g);
            last = now;
            acted = true;
        }
        render_frame(&g);
        if (acted || redraw) {                     /* 画面没变就不做 blit 系统调用 */
            screen_blit(hOut);
            redraw = false;
        }
        Sleep(8);                                  /* 约 125 次/秒的轮询，按键响应跟手 */
    }

    console_restore(hOut, &g);
    return 0;
}
