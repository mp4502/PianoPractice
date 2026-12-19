#include "panel.h"
#include "staff.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint16_t code;
    uint8_t width;
    uint32_t rows[22];
} glyph_t;
#include "glyphs.h"

enum { TOP = 36, FOOT = 152, ROW_HEIGHT = (FOOT - TOP) / ROWS };
_Static_assert(sizeof(font18) == sizeof(font14), "font coverage mismatch");

// Called only by the display task. The same packed bytes feed SPI and host previews.
static uint8_t *frame;
static void dot(int x, int y, bool black)
{
    if ((unsigned)x >= PANEL_WIDTH || (unsigned)y >= PANEL_HEIGHT) {
        return;
    }
    uint8_t *p = &frame[y * (PANEL_WIDTH / 8) + x / 8];
    uint8_t mask = 0x80 >> (x & 7);
    *p = black ? *p & ~mask : *p | mask;
}

static void box(int x, int y, int w, int h, bool black)
{
    for (int row = y; row < y + h; ++row) {
        for (int col = x; col < x + w; ++col) {
            dot(col, row, black);
        }
    }
}

static void rounded(int x, int y, int w, int h, int r, bool black)
{
    for (int j = 0; j < h; ++j) {
        int dy = j < r ? r - 1 - j : j >= h - r ? j - h + r : 0;
        int pad = 0;
        while ((r - pad) * (r - pad) + dy * dy > r * r) {
            ++pad;
        }
        box(x + pad, y + j, w - 2 * pad, 1, black);
    }
}

static void stroke(int x, int y, int u, int v, bool black)
{
    int dx = abs(u - x), dy = -abs(v - y), err = dx + dy;
    for (;;) {
        box(x, y, 2, 2, black);
        if (x == u && y == v) {
            break;
        }
        int e = 2 * err;
        if (e >= dy) { err += dy; x += x < u ? 1 : -1; }
        if (e <= dx) { err += dx; y += y < v ? 1 : -1; }
    }
}

static unsigned next_code(const char **text)
{
    const unsigned char *s = (const unsigned char *)*text;
    unsigned c = *s++;
    if (c >= 0x80) {
        unsigned n = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc2 ? 1 : 0;
        c = n ? c & (0x3f >> n) : '?';
        while (n--) {
            if ((*s & 0xc0) != 0x80) {
                c = '?';
                break;
            }
            c = (c << 6) | (*s++ & 63);
        }
    }
    *text = (const char *)s;
    return c;
}

static const glyph_t *glyph(unsigned code, bool small)
{
    const glyph_t *font = small ? font14 : font18;
    size_t lo = 0, hi = sizeof(font18) / sizeof(*font18);
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (font[mid].code == code) {
            return &font[mid];
        }
        if (font[mid].code < code) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return &font['?' - ' '];
}

// Center text within [x, x+w), or left align. Truncate only at a glyph boundary.
static void label(int x, int cy, int w, const char *s, bool small, bool center, bool black)
{
    const glyph_t *run[48];
    int count = 0, width = 0;
    while (*s && count < 47) {
        const glyph_t *g = glyph(next_code(&s), small);
        if (width + g->width > w) {
            g = glyph(0x2026, small);
            while (count && width + g->width > w) {
                width -= run[--count]->width;
            }
            run[count++] = g;
            width += g->width;
            break;
        }
        run[count++] = g;
        width += g->width;
    }
    if (center) {
        x += (w - width) / 2;
    }
    for (int k = 0; k < count; ++k) {
        const glyph_t *g = run[k];
        for (int j = 0; j < 22; ++j) {
            for (int i = 0; i < g->width; ++i) {
                if (g->rows[j] & (1U << i)) {
                    dot(x + i, cy - 11 + j, black);
                }
            }
        }
        x += g->width;
    }
}

static void title(int y, const char *s)
{
    label(5, y, 190, s, false, true, true);
}

static void note(int y, const char *s)
{
    label(4, y, 192, s, true, true, true);
}

static void header(const char *name, const char *status)
{
    // Bluetooth rune
    stroke(15, 6, 15, 28, true);
    stroke(15, 6, 22, 12, true);
    stroke(22, 12, 8, 22, true);
    stroke(8, 12, 22, 22, true);
    stroke(22, 22, 15, 28, true);
    label(32, 18, 102, name, false, false, true);
    if (status) {
        rounded(138, 6, 56, 24, 6, true);
        label(138, 18, 56, status, true, true, false);
    }
    box(0, TOP - 2, 200, 2, true);
}

static void button(int x, int width, const char *name, bool primary)
{
    rounded(x + 3, FOOT + 3, width - 6, 42, 8, true);
    if (!primary) {
        rounded(x + 5, FOOT + 5, width - 10, 38, 6, false);
    }
    label(x + 4, FOOT + 24, width - 8, name, false, true, !primary);
}

static void keyboard(int y)
{
    rounded(57, y, 86, 32, 4, true);
    rounded(59, y + 2, 82, 28, 2, false);
    for (int i = 1; i < 7; ++i) {
        int x = 57 + 12 * i;
        box(x, y + 1, 2, 30, true);
        if (i != 3) {
            box(x - 3, y + 2, 8, 17, true);
        }
    }
}

static void waves(int y)
{
    for (int r = 6; r <= 18; r += 6) {
        for (int x = -r; x <= r; ++x) {
            for (int z = abs(x); z <= r; ++z) {
                int d = z*z + x*x;
                if (d <= r*r && d > (r-3)*(r-3)) {
                    dot(100 + x, y - z, true);
                }
            }
        }
    }
}

static const char *name_of(const device_t *d)
{
    return *d->name ? d->name : "未命名设备";
}

static void device_row(const device_t *d, int y)
{
    char suffix[16];
    const uint8_t *a = d->id.bytes;
    snprintf(suffix, sizeof(suffix), "%02X:%02X:%02X", a[2], a[1], a[0]);
    label(9, y + 17, 163, name_of(d), false, false, true);
    label(9, y + 40, 45, d->midi_service ? "MIDI" : "待确认", true, false, true);
    box(59, y + 34, 1, 13, true);
    label(68, y + 40, 74, suffix, true, false, true);
    int bars = d->rssi >= -55 ? 4 : d->rssi >= -68 ? 3 : d->rssi >= -80 ? 2 : 1;
    for (int i = 0; i < 4; ++i) {
        int h = i < bars ? 4 + 3 * i : 1;
        box(148 + i * 5, y + 46 - h, 3, h, true);
    }
    stroke(182, y + 22, 189, y + 29, true);
    stroke(189, y + 29, 182, y + 36, true);
}

static unsigned page_count(const panel_view_t *v)
{
    return (v->visible + ROWS - 1) / ROWS;
}

static unsigned buttons(const panel_view_t *v)
{
    return 1 + (v->all || v->visible < v->total) + (page_count(v) > 1);
}

static void device_list(const panel_view_t *v)
{
    unsigned pages = page_count(v);
    char counter[32];
    snprintf(counter, sizeof(counter), "%s %u/%u", v->all ? "全部" : "选琴", v->page + 1, pages);
    header(pages > 1 ? counter : (v->all ? "全部设备" : "选择乐器"), "曲库");
    if (!v->visible) {
        keyboard(53);
        title(108, "未找到乐器");
        note(135, "请开启乐器蓝牙再试");
    }
    for (unsigned i = 0; i < ROWS && v->page * ROWS + i < v->visible; ++i) {
        if (i) {
            box(8, TOP + ROW_HEIGHT, 184, 1, true);
        }
        device_row(&v->row[i], TOP + i * ROW_HEIGHT);
    }
    if (v->visible == v->page * ROWS + 1) {
        box(8, TOP + ROW_HEIGHT, 184, 1, true);
        note(121, "轻触设备名称连接");
    }
    unsigned n = buttons(v);
    int step = PANEL_WIDTH / n;
    button(0, step, n == 1 ? "重新扫描" : "重扫", n == 1);
    if (v->all || v->visible < v->total) {
        button(step, step, v->all ? "乐器" : "全部", false);
    }
    if (pages > 1) {
        button(step * (n - 1), PANEL_WIDTH - step * (n - 1),
               v->page + 1 == pages ? "首页" : "下页", true);
    }
}

static void card_icon(int x, int y)
{
    // The clipped corner identifies a microSD card.
    rounded(x, y, 20, 24, 3, true);
    for (int j = 0; j < 7; ++j) box(x, y + j, 7 - j, 1, false);
    for (int i = 0; i < 3; ++i) box(x + 8 + 4*i, y + 3, 2, 6, false);
    box(x + 3, y + 14, 14, 6, false);
}

static void catalog_screen(const panel_view_t *v)
{
    card_icon(6, 6);
    label(32, 18, 75, "SD 曲库", false, false, true);
    box(0, TOP - 2, 200, 2, true);
    if (v->kind == VIEW_READING) {
        title(84, "正在读取曲谱");
        note(116, "请勿拔卡");
        button(0, 200, "返回", false);
        return;
    }
    if (v->catalog_status != CATALOG_OK) {
        const char *issue = "读卡失败", *hint = "请检查卡后重读";
        switch (v->catalog_status) {
        case CATALOG_NO_CARD: issue = "未能打开 SD 卡"; hint = "请检查插卡和 FAT32"; break;
        case CATALOG_NO_FOLDER: issue = "未找到曲库"; hint = "请在卡上创建 /scores"; break;
        case CATALOG_EMPTY: issue = "曲库为空"; hint = "请放入导出的 JSON 曲谱"; break;
        case CATALOG_INVALID: issue = "没有可读曲谱"; hint = "请从网页重新导出"; break;
        default: break;
        }
        title(76, issue);
        note(111, hint);
        button(0, 100, "返回", false);
        button(100, 100, "重读", true);
        return;
    }
    char info[64];
    if (v->truncated) snprintf(info, sizeof(info), "仅列 %u 首", v->visible);
    else if (v->skipped) snprintf(info, sizeof(info), "跳过 %u 份", v->skipped);
    else snprintf(info, sizeof(info), "共 %u 首", v->visible);
    label(108, 18, 88, info, true, true, true);
    for (unsigned i = 0; i < ROWS; ++i) {
        unsigned index = v->page * ROWS + i;
        int y = TOP + ROW_HEIGHT*i;
        if (i) box(8, y, 184, 1, true);
        if (index >= v->visible) {
            note(y+27, "已到曲库末尾");
            break;
        }
        const card_score_t *score = &v->scores[i];
        rounded(6, y+9, 26, 24, 5, true);
        snprintf(info, sizeof(info), "%02u", index+1);
        label(6, y+21, 26, info, true, true, false);
        label(39, y+17, 157, score->title, false, false, true);
        snprintf(info, sizeof(info), score->groups > 999 ? "%u小节 %u组 %uBPM" : "%u 小节  %u 组  %u BPM",
                 (unsigned)score->measures, (unsigned)score->groups, (unsigned)score->bpm);
        label(6, y+41, 188, info, true, true, true);
    }
    unsigned pages = page_count(v);
    int w = pages > 1 ? 66 : 100;
    button(0, w, "返回", false);
    button(w, w, "重读", pages == 1);
    if (pages > 1) button(2*w, 200-2*w, v->page+1 == pages ? "首页" : "下页", true);
}

static void live_screen(const panel_view_t *v)
{
    bool plain = v->kind == VIEW_PLAIN;
    const live_snapshot_t *live = &v->live;
    staff_draw(frame, live, plain);
    if (plain) return;

    stroke(14, 8, 7, 15, true);
    stroke(7, 15, 14, 22, true);
    label(20, 15, 40, "返回", true, false, true);
    char count[20];
    snprintf(count, sizeof(count), "共 %u 音", (unsigned)live->total);
    const char *status = live->total > live->count ? count :
                         live->sustain ? "延音踏板" : "自由练习";
    label(55, 15, 90, status, false, true, true);
    rounded(150, 3, 46, 24, 6, true);
    label(150, 15, 46, "纯谱", true, true, false);

    if (!live->count) {
        note(183, "弹一个音试试");
        return;
    }
    char names[8][6];
    int width = 0;
    bool small = live->count > 5;
    for (unsigned i = 0; i < live->count; ++i) {
        pitch_name(names[i], live->notes[i]);
        if (i) width += glyph(' ', small)->width * 2;
        for (const char *p = names[i]; *p; ++p) width += glyph(*p, small)->width;
    }
    // Balance long chords across two rows instead of orphaning a single pitch.
    char line[2][64] = {{0}};
    for (unsigned i = 0; i < live->count; ++i) {
        unsigned row = width > 188 && i >= (live->count + 1u) / 2;
        if (line[row][0]) strcat(line[row], "  ");
        strcat(line[row], names[i]);
    }
    if (line[1][0]) {
        note(171, line[0]);
        note(189, line[1]);
    } else {
        rounded(6, 168, 188, 30, 7, true);
        label(6, 183, 188, line[0], small, true, false);
    }
}

void panel_render(const panel_view_t *v, uint8_t pixels[PANEL_BYTES])
{
    frame = pixels;
    memset(frame, 0xff, PANEL_BYTES);
    const device_t *d = &v->row[0];
    switch (v->kind) {
    case VIEW_CATALOG:
    case VIEW_READING:
        catalog_screen(v);
        break;
    case VIEW_LIST:
        device_list(v);
        break;
    case VIEW_SCAN:
        header("蓝牙 MIDI", NULL);
        waves(81);
        keyboard(83);
        title(141, "正在扫描");
        note(170, "请开启乐器蓝牙");
        break;
    case VIEW_REJOIN:
    case VIEW_CONNECT:
        header("蓝牙 MIDI", v->kind == VIEW_REJOIN ? "重连中" : "连接中");
        waves(67);
        keyboard(69);
        title(128, name_of(d));
        button(0, 200, v->kind == VIEW_REJOIN ? "重新选择" : "取消连接", false);
        break;
    case VIEW_STAFF:
    case VIEW_PLAIN:
        live_screen(v);
        break;
    case VIEW_READY:
        header("蓝牙 MIDI", "已连接");
        keyboard(50);
        title(103, name_of(d));
        note(132, v->auto_open ? "弹琴自动显示音符" : "轻触下方继续练习");
        button(0, 56, "换琴", false);
        button(56, 56, "曲库", false);
        button(112, 88, "自由练习", true);
        break;
    case VIEW_ERROR:
        header("未能连接", NULL);
        title(79, name_of(d));
        note(116, v->reason ? v->reason : "请检查乐器蓝牙");
        button(0, 100, "重扫", false);
        button(100, 100, "返回列表", true);
        break;
    case VIEW_CLOSING:
        header("蓝牙 MIDI", NULL);
        title(102, "正在断开");
        break;
    case VIEW_TOUCH_ERROR:
        header("蓝牙 MIDI", NULL);
        title(90, "触控未就绪");
        note(125, "请检查触摸屏并重启");
        break;
    }
}

int panel_tap(const panel_view_t *v, unsigned x, unsigned y)
{
    if (x >= PANEL_WIDTH || y >= PANEL_HEIGHT) {
        return ACT_NONE;
    }
    if (v->kind == VIEW_PLAIN) return ACT_PLAIN;
    if (v->kind == VIEW_STAFF) {
        if (y >= 39) return ACT_NONE;
        if (x < 64) return ACT_BACK;
        return x >= 138 ? ACT_PLAIN : ACT_NONE;
    }
    if (v->kind == VIEW_READING) return y >= FOOT ? ACT_BACK : ACT_NONE;
    if (v->kind == VIEW_CATALOG) {
        if (y < FOOT) return ACT_NONE;
        unsigned w = page_count(v) > 1 ? 66 : 100;
        if (x < w) return ACT_BACK;
        return x < 2*w ? ACT_CATALOG : ACT_NEXT;
    }
    if (v->kind == VIEW_LIST && y < TOP && x >= 132) return ACT_CATALOG;
    if (y < TOP) {
        return ACT_NONE;
    }
    if (v->kind == VIEW_LIST) {
        if (y < FOOT) {
            unsigned index = v->page * ROWS + (y - TOP) / ROW_HEIGHT;
            return index < v->visible ? (int)index + 1 : ACT_NONE;
        }
        unsigned n = buttons(v);
        unsigned step = PANEL_WIDTH / n;
        if (x < step) {
            return ACT_SCAN;
        }
        return page_count(v) > 1 && x >= step * (n - 1) ? ACT_NEXT : ACT_FILTER;
    }
    if (y >= FOOT) {
        if (v->kind == VIEW_ERROR) {
            return x < 100 ? ACT_SCAN : ACT_BACK;
        }
        if (v->kind == VIEW_READY) {
            return x < 56 ? ACT_SCAN : x < 112 ? ACT_CATALOG : ACT_PRACTICE;
        }
        if (v->kind == VIEW_CONNECT || v->kind == VIEW_REJOIN) {
            return ACT_SCAN;
        }
    }
    return ACT_NONE;
}

// A new page, a press, and an ambiguous read all disarm the touch surface.
// Require two clean release samples before another press can select a row.
int panel_contact(touch_gate_t *gate, const panel_view_t *view,
                  int contact, unsigned x, unsigned y)
{
    if (gate->generation != view->generation) {
        *gate = (touch_gate_t){.generation = view->generation};
    }
    if (!contact) {
        if (gate->releases < 2) {
            ++gate->releases;
        }
        return ACT_NONE;
    }
    bool pressed = contact == 1 && gate->releases == 2;
    gate->releases = 0;
    return pressed ? panel_tap(view, x, y) : ACT_NONE;
}
