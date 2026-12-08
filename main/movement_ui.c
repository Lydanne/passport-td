#include "movement_ui.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "lvgl.h"

LV_FONT_DECLARE(movement_font_16);
LV_FONT_DECLARE(movement_font_24);

#define INK (s_palette->ink)
#define MUTED (s_palette->muted)
#define ACCENT (s_palette->accent)
#define BAR_MUTED (s_palette->bar_muted)
#define ROSE (s_palette->rose)
#define PAPER (s_palette->paper)
#define SHEET (s_palette->sheet)
#define GRID (s_palette->grid)
#define REFERENCE_LINE (s_palette->reference_line)

typedef struct {
    uint32_t ink, muted, accent, bar_muted, rose, paper, sheet, grid, reference_line;
} movement_palette_t;

static const movement_palette_t pink_palette = {
    .ink = 0x382334, .muted = 0x715664, .accent = 0xA23858, .bar_muted = 0xC9778C,
    .rose = 0xF8E1E4, .paper = 0xFFF6F1, .sheet = 0xFFFDFC, .grid = 0xEBD5D9,
    .reference_line = 0x2E7458,
};

static const movement_palette_t dark_palette = {
    .ink = 0xFFF2F7, .muted = 0xC6ABB9, .accent = 0xFF9FBE, .bar_muted = 0xC46F93,
    .rose = 0x422735, .paper = 0x18121A, .sheet = 0x29202B, .grid = 0x513949,
    .reference_line = 0x8BD7AD,
};

static const movement_palette_t *s_palette = &pink_palette;

static lv_obj_t *s_background;
static lv_obj_t *s_foreground;
// A full day can show 24 bars, plus the header, chart guides and cards.
static lv_obj_t *s_boxes[MOVEMENT_HOURS_PER_DAY + 14];
// The six-row automatic history uses three labels per row, plus its headings and footer.
static lv_obj_t *s_labels[26];
static unsigned s_box_count, s_label_count;
static movement_page_t s_last_page = (movement_page_t)-1;
static const char back_hint[] = "长按返回";

static void plain(lv_obj_t *obj)
{
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
}

void movement_ui_init(void)
{
    lv_obj_t *screen = lv_screen_active();
    plain(screen);
    lv_obj_set_style_bg_color(screen, lv_color_hex(PAPER), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);

    s_background = lv_obj_create(screen);
    s_foreground = lv_obj_create(screen);
    plain(s_background);
    plain(s_foreground);
    lv_obj_set_size(s_background, LV_PCT(100), LV_PCT(100));
    lv_obj_set_size(s_foreground, LV_PCT(100), LV_PCT(100));
}

static void box(int x, int y, int w, int h, int radius, uint32_t color)
{
    LV_ASSERT(s_box_count < sizeof(s_boxes) / sizeof(*s_boxes));
    lv_obj_t **slot = &s_boxes[s_box_count++];
    if (!*slot) {
        *slot = lv_obj_create(s_background);
        plain(*slot);
        lv_obj_set_style_bg_opa(*slot, LV_OPA_COVER, 0);
    }
    lv_obj_set_pos(*slot, x, y);
    lv_obj_set_size(*slot, w, h);
    lv_obj_set_style_radius(*slot, radius, 0);
    lv_obj_set_style_bg_color(*slot, lv_color_hex(color), 0);
    lv_obj_remove_flag(*slot, LV_OBJ_FLAG_HIDDEN);
}

static void label(int x, int y, int width, lv_text_align_t alignment, const lv_font_t *font,
                  uint32_t color, const char *format, ...) __attribute__((format(printf, 7, 8)));

static void label(int x, int y, int width, lv_text_align_t alignment, const lv_font_t *font,
                  uint32_t color, const char *format, ...)
{
    char text[96];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);

    LV_ASSERT(s_label_count < sizeof(s_labels) / sizeof(*s_labels));
    lv_obj_t **slot = &s_labels[s_label_count++];
    if (!*slot) {
        *slot = lv_label_create(s_foreground);
        plain(*slot);
        lv_label_set_long_mode(*slot, LV_LABEL_LONG_CLIP);
    }
    lv_obj_set_pos(*slot, x, y);
    lv_obj_set_width(*slot, width);
    lv_obj_set_style_text_font(*slot, font, 0);
    lv_obj_set_style_text_letter_space(*slot, font == &lv_font_montserrat_12 ? -1 : 0, 0);
    lv_obj_set_style_text_color(*slot, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(*slot, alignment, 0);
    if (strcmp(lv_label_get_text(*slot), text) != 0) {
        lv_label_set_text(*slot, text);
    }
    lv_obj_remove_flag(*slot, LV_OBJ_FLAG_HIDDEN);
}

#define LEFT(x, y, w, color, ...) label(x, y, w, LV_TEXT_ALIGN_LEFT, &movement_font_16, color, __VA_ARGS__)
#define CENTER(x, y, w, color, ...) label(x, y, w, LV_TEXT_ALIGN_CENTER, &movement_font_16, color, __VA_ARGS__)
#define RIGHT(x, y, w, color, ...) label(x, y, w, LV_TEXT_ALIGN_RIGHT, &movement_font_16, color, __VA_ARGS__)

static void bottom_hint(int y, const char *hint, uint32_t color)
{
    enum { width = 204 };
    if (!hint) {
        CENTER(18, y, width, color, "%s", back_hint);
        return;
    }

    char combined[96];
    int length = snprintf(combined, sizeof(combined), "%s %s", hint, back_hint);
    if (length >= 0 && (size_t)length < sizeof(combined)) {
        lv_point_t size;
        lv_text_get_size(&size, combined, &movement_font_16, 0, 0, INT32_MAX, LV_TEXT_FLAG_NONE);
        if (size.x <= width) {
            hint = combined;
        }
    }
    CENTER(18, y, width, color, "%s", hint);
}

static void footer(const char *hint)
{
    box(18, 268, 204, 1, 0, GRID);
    bottom_hint(275, hint, hint ? INK : MUTED);
}

static void action(const char *title, bool enabled, bool can_return)
{
    box(16, 250, 208, 36, 9, enabled ? INK : GRID);
    uint32_t color = enabled ? SHEET : MUTED;
    if (can_return) {
        bottom_hint(257, title, color);
    } else {
        CENTER(18, 257, 204, color, "%s", title);
    }
}

static void date_line(int day)
{
    movement_date_t date = movement_date_decode((uint32_t)day * MOVEMENT_DAY);
    LEFT(18, 59, 204, MUTED, "%04d-%02d-%02d", date.year, date.month, date.day);
}

static const char *status(const movement_view_t *view)
{
    if (!view->buttons_ready) {
        return "按键不可用";
    }
    if (!view->store_ready) {
        return "存储异常，请重启";
    }
    switch (view->notice) {
    case MOVEMENT_NOTICE_SAVED: return "已记录";
    case MOVEMENT_NOTICE_UNDONE: return "已撤销";
    case MOVEMENT_NOTICE_CLOCK_SET: return "时间已确认";
    case MOVEMENT_NOTICE_NO_RECORD: return "暂无记录";
    case MOVEMENT_NOTICE_INPUT_LOST: return "操作过快，请重试";
    case MOVEMENT_NOTICE_SETTINGS_SAVED: return "设置已保存";
    case MOVEMENT_NOTICE_SETTINGS_SAVE_FAILED: return "设置保存失败";
    case MOVEMENT_NOTICE_CLEARED: return "记录已清空";
    case MOVEMENT_NOTICE_RECORD_TOO_SOON: return "一分钟内已记录";
    case MOVEMENT_NOTICE_NONE: return NULL;
    }
    return NULL;
}

static void draw_battery(int battery)
{
    enum {
        badge_x = 145, badge_y = 15, badge_width = 79, badge_height = 28,
        body_width = 16, body_height = 10, tip_width = 2, tip_height = 4, gap = 6,
    };
    const bool available = battery >= 0 && battery <= 100;
    char readout[sizeof("100%")] = "--";
    if (available) {
        snprintf(readout, sizeof(readout), "%d%%", battery);
    }

    const lv_font_t *font = &movement_font_16;
    lv_point_t text_size;
    lv_text_get_size(&text_size, readout, font, 0, 0, INT32_MAX, LV_TEXT_FLAG_NONE);
    const int icon_width = body_width + tip_width;
    const int icon_x = badge_x + (badge_width - icon_width - gap - text_size.x + 1) / 2;
    const int icon_y = badge_y + (badge_height - body_height) / 2;

    // Center the visible glyphs. The digits and percent sign share vertical metrics.
    lv_font_glyph_dsc_t glyph = {0};
    lv_font_get_glyph_dsc(font, &glyph, available ? '0' : '-', 0);
    const int ink_top = font->line_height - font->base_line - glyph.box_h - glyph.ofs_y;
    const int text_y = badge_y + (badge_height - glyph.box_h) / 2 - ink_top;

    box(badge_x, badge_y, badge_width, badge_height, badge_height / 2, SHEET);
    box(icon_x, icon_y, body_width, body_height, 2, MUTED);
    box(icon_x + body_width, icon_y + (body_height - tip_height) / 2,
        tip_width, tip_height, 1, MUTED);
    box(icon_x + 1, icon_y + 1, body_width - 2, body_height - 2, 1, SHEET);
    if (available && battery > 0) {
        const int fill_width = (battery * (body_width - 4) + 99) / 100;
        box(icon_x + 2, icon_y + 2, fill_width, body_height - 4, 1, ACCENT);
    }
    label(icon_x + icon_width + gap, text_y, text_size.x, LV_TEXT_ALIGN_LEFT, font,
          available ? INK : MUTED, "%s", readout);
}

static void heading(const char *title, int battery)
{
    box(18, 22, 20, 3, 1, ACCENT);
    label(18, 30, 119, LV_TEXT_ALIGN_LEFT, &movement_font_24, INK, "%s", title);
    draw_battery(battery);
}

static void home_heading(const movement_view_t *view)
{
    if (view->clock_ready) {
        movement_date_t date = movement_date_decode(view->now);
        label(16, 12, 124, LV_TEXT_ALIGN_LEFT, &movement_font_24, INK,
              "%02d:%02d", date.hour, date.minute);
        LEFT(16, 46, 120, MUTED, "%04d-%02d-%02d", date.year, date.month, date.day);
    } else {
        LEFT(16, 19, 124, ACCENT, "设备时间待确认");
    }

    draw_battery(view->battery);
}

static void home_button_frame(int x, int y, int width)
{
    box(x, y, width, 38, 10, GRID);
    box(x + 1, y + 1, width - 2, 36, 9, SHEET);
}

static void home_clock_setup(void)
{
    box(16, 76, 208, 123, 14, ROSE);
    label(30, 102, 180, LV_TEXT_ALIGN_LEFT, &movement_font_24, INK, "校准时间");
    LEFT(30, 145, 180, MUTED, "校时后可记录");
    home_button_frame(16, 221, 208);
    LEFT(67, 230, 68, INK, "手动校时");
    RIGHT(139, 230, 34, MUTED, "中键");
    box(16, 270, 208, 35, 10, SHEET);
    CENTER(16, 276, 208, INK, "长按上键 手机校时");
}

static void home_latest(const movement_view_t *view, bool counts_ready)
{
    const char *notice = status(view);
    if (counts_ready && view->buttons_ready && view->has_latest &&
        (!notice || view->notice == MOVEMENT_NOTICE_SAVED)) {
        const char *kind = view->latest.automatic_bpm ? "最近自动" : "最近一笔";
        LEFT(28, 158, 66, notice ? ACCENT : MUTED, "%s", notice ? notice : kind);
        movement_date_t latest = movement_date_decode(view->latest.stamp);
        if (view->latest.stamp / MOVEMENT_DAY == view->now / MOVEMENT_DAY) {
            RIGHT(98, 158, 114, INK, "%02d:%02d:%02d", latest.hour, latest.minute, latest.second);
        } else {
            RIGHT(98, 158, 114, INK, "%02d-%02d %02d:%02d:%02d",
                  latest.month, latest.day, latest.hour, latest.minute, latest.second);
        }
    } else {
        LEFT(28, 158, 184, notice ? ACCENT : MUTED, "%s", notice ? notice : "暂无记录");
    }
}

static void draw_home(const movement_view_t *view)
{
    home_heading(view);
    if (!view->clock_ready && view->store_ready && view->buttons_ready) {
        home_clock_setup();
        return;
    }

    const bool counts_ready = view->clock_ready && view->store_ready;
    box(16, 76, 208, 109, 14, ROSE);
    LEFT(28, 82, 184, ACCENT, "今日胎动");
    char count[12];
    snprintf(count, sizeof(count), counts_ready ? "%u" : "--", view->home.today);
    label(28, 102, 157, LV_TEXT_ALIGN_LEFT, &lv_font_montserrat_48, INK, "%s", count);
    if (counts_ready) {
        lv_point_t size;
        lv_text_get_size(&size, count, &lv_font_montserrat_48, 0, 0, INT32_MAX, LV_TEXT_FLAG_NONE);
        LEFT(36 + size.x, 125, 18, MUTED, "次");
    }
    box(28, 154, 184, 1, 0, GRID);
    home_latest(view, counts_ready);

    box(16, 193, 208, 43, 10, SHEET);
    box(119, 202, 1, 25, 0, GRID);
    LEFT(28, 193, 88, MUTED, "近60分钟");
    LEFT(132, 193, 80, MUTED, "昨日");
    if (counts_ready) {
        LEFT(28, 213, 88, INK, "%u 次", view->home.recent_hour);
        LEFT(132, 213, 80, INK, "%u 次", view->home.yesterday);
    } else {
        LEFT(28, 213, 88, MUTED, "--");
        LEFT(132, 213, 80, MUTED, "--");
    }

    const bool can_record = counts_ready && view->buttons_ready;
    enum { record_width = 132, record_x = (240 - record_width) / 2, record_y = 245 };
    if (can_record && !view->record_wait_seconds) {
        box(record_x, record_y, record_width, 38, 10, pink_palette.accent);
        LEFT(record_x + 20, record_y + 9, 53, pink_palette.paper, "记一笔");
        RIGHT(record_x + 76, record_y + 9, 36, pink_palette.rose, "中键");
    } else {
        home_button_frame(record_x, record_y, record_width);
        if (can_record) {
            CENTER(record_x, record_y + 9, record_width, ACCENT, "%u 秒后可记", view->record_wait_seconds);
        } else {
            CENTER(record_x, record_y + 9, record_width, MUTED, "记录不可用");
        }
    }
    if (view->buttons_ready) {
        CENTER(12, 290, 216, MUTED, "上键趋势  长按菜单  下键今日");
    }
}

static int count_height(unsigned count, unsigned scale, int plot_height)
{
    return count ? 1 + (int)(count * (plot_height - 1) / scale) : 0;
}

static void reference_legend(const char *unit, unsigned count)
{
    char text[32];
    snprintf(text, sizeof(text), "%s %u 次", unit, count);
    lv_point_t size;
    lv_text_get_size(&size, text, &movement_font_16, 0, 0, INT32_MAX, LV_TEXT_FLAG_NONE);
    int x = 222 - size.x;
    box(x - 13, 69, 8, 1, 0, REFERENCE_LINE);
    LEFT(x, 59, size.x, MUTED, "%s", text);
}

static void draw_week(const movement_view_t *view)
{
    enum { chart_bottom = 230, chart_height = 65 };
    heading("七日趋势", view->battery);
    if (view->selected_day < 0) {
        LEFT(18, 59, 204, MUTED, "暂无记录");
        footer(NULL);
        return;
    }
    int start = view->week_end - MOVEMENT_WEEK_DAYS + 1;
    date_line(view->selected_day);
    box(16, 86, 208, 55, 9, ROSE);
    LEFT(26, 90, 190, ACCENT, "合计 %u 次", view->week.total);
    unsigned mean_tenths = (view->week.total * 10 + MOVEMENT_WEEK_DAYS / 2) / MOVEMENT_WEEK_DAYS;
    LEFT(26, 113, 190, INK, "日均 %u.%u / 有记录 %u 天",
         mean_tenths / 10, mean_tenths % 10, view->week.recorded_days);

    unsigned reference = view->store_ready ? view->settings.daily_reference : 0;
    unsigned scale = reference;
    for (int i = 0; i < MOVEMENT_WEEK_DAYS; ++i) {
        if (view->week.counts[i] > scale) {
            scale = view->week.counts[i];
        }
    }
    int reference_y = chart_bottom - count_height(reference, scale, chart_height);
    box(18, chart_bottom, 204, 1, 0, GRID);
    if (reference) {
        reference_legend("每日", reference);
        box(18, reference_y, 204, 1, 0, REFERENCE_LINE);
    }
    for (int i = 0; i < MOVEMENT_WEEK_DAYS; ++i) {
        int x = 18 + 29 * i;
        int day = start + i;
        bool selected = day == view->selected_day;
        unsigned count = view->week.counts[i];
        int height = count_height(count, scale, chart_height);
        if (height) {
            box(x + 5, chart_bottom - height, 19, height, 3, selected ? ACCENT : BAR_MUTED);
        }
        int count_y = 215 - height;
        int line_height = lv_font_montserrat_12.line_height;
        if (reference && reference_y >= count_y && reference_y < count_y + line_height) {
            count_y = reference_y - line_height - 1;
        }
        label(x, count_y, 29, LV_TEXT_ALIGN_CENTER, &lv_font_montserrat_12,
              selected ? ACCENT : INK, day < 0 ? "-" : "%u", count);
        if (day >= 0) {
            if (selected) {
                box(x + 3, 233, 23, 18, 5, ROSE);
            }
            movement_date_t date = movement_date_decode((uint32_t)day * MOVEMENT_DAY);
            label(x, 236, 29, LV_TEXT_ALIGN_CENTER, &lv_font_montserrat_12,
                  selected ? ACCENT : MUTED, "%02d", date.day);
        }
    }
    footer("上下选日 长按换周 中键分布");
}

static void first_and_last(const movement_day_stats_t *day, int y)
{
    movement_date_t first = movement_date_decode(day->first);
    movement_date_t last = movement_date_decode(day->last);
    LEFT(26, y, 87, MUTED, "首次");
    LEFT(26, y + 19, 87, INK, "%02d:%02d:%02d", first.hour, first.minute, first.second);
    RIGHT(126, y, 88, MUTED, "末次");
    RIGHT(126, y + 19, 88, INK, "%02d:%02d:%02d", last.hour, last.minute, last.second);
}

static void daily_meter(unsigned total, unsigned reference)
{
    enum { x = 148, y = 138, width = 65 };
    unsigned scale = total > reference ? total : reference;
    int marker = (width - 1) * reference / scale;
    LEFT(26, 129, 117, MUTED, "每日参考 %u 次", reference);
    box(x, y, width, 3, 1, GRID);
    if (total) {
        int fill_width = 1 + (width - 1) * total / scale;
        box(x, y, fill_width, 3, 1, BAR_MUTED);
    }
    box(x + marker, y - 2, 1, 7, 0, REFERENCE_LINE);
}

static void draw_day_chart(const movement_day_stats_t *day, bool compact,
                           unsigned hourly_reference, unsigned daily_reference)
{
    enum { chart_x = 23, hour_spacing = 8, bar_width = 6, card_top = 83 };
    int extra = daily_reference ? 20 : 0;
    int chart_top = 134 + extra;
    int chart_bottom = (compact ? 174 : 202) + extra;
    unsigned peak = 0;
    int peak_hour = 0;
    for (int hour = 0; hour < MOVEMENT_HOURS_PER_DAY; ++hour) {
        if (day->hours[hour] > peak) {
            peak = day->hours[hour];
            peak_hour = hour;
        }
    }
    box(16, card_top, 208, chart_bottom + 21 - card_top, 10, SHEET);
    LEFT(26, 86, 93, MUTED, "当日记录");
    label(26, 102, 99, LV_TEXT_ALIGN_LEFT, &movement_font_24, INK, "%u 次", day->total);
    if (peak) {
        RIGHT(111, 86, 103, MUTED, "峰值 %u 次", peak);
        label(111, 102, 103, LV_TEXT_ALIGN_RIGHT, &movement_font_24, ACCENT, "%02d:00", peak_hour);
    }
    if (daily_reference) {
        daily_meter(day->total, daily_reference);
    }

    int chart_width = MOVEMENT_HOURS_PER_DAY * hour_spacing;
    unsigned scale = peak > hourly_reference ? peak : hourly_reference;
    box(chart_x, chart_bottom, chart_width, 1, 0, GRID);
    if (hourly_reference) {
        reference_legend("每小时", hourly_reference);
        int height = count_height(hourly_reference, scale, chart_bottom - chart_top);
        box(chart_x, chart_bottom - height, chart_width, 1, 0, REFERENCE_LINE);
    }
    for (int hour = 0; hour < MOVEMENT_HOURS_PER_DAY; ++hour) {
        int x = chart_x + hour * hour_spacing;
        unsigned count = day->hours[hour];
        if (count) {
            int height = count_height(count, scale, chart_bottom - chart_top);
            box(x, chart_bottom - height, bar_width, height, 1,
                hour == peak_hour ? ACCENT : BAR_MUTED);
        }
        if (hour % 6 == 0 || hour == MOVEMENT_HOURS_PER_DAY - 1) {
            label(x - 9, chart_bottom + 4, 24, LV_TEXT_ALIGN_CENTER, &lv_font_montserrat_12,
                  MUTED, "%02d", hour);
        }
    }
    if (day->total) {
        first_and_last(day, chart_bottom + (daily_reference ? 20 : 24));
    }
}

static void draw_hour_reference(const movement_hour_reference_t *reference, int y)
{
    box(16, y, 208, 39, 8, ROSE);
    LEFT(26, y, 94, ACCENT, "下小时参考");
    RIGHT(120, y, 94, MUTED, "%02u:00-%02u:00", reference->hour, reference->hour + 1);
    if (reference->recorded_days < MOVEMENT_REFERENCE_MIN_DAYS) {
        LEFT(26, y + 19, 188, MUTED, "同段记录不足 %u/%u 天",
             reference->recorded_days, (unsigned)MOVEMENT_REFERENCE_MIN_DAYS);
    } else {
        LEFT(26, y + 19, 117, INK, "日均 %u.%u 次",
             reference->mean_tenths / 10, reference->mean_tenths % 10);
        RIGHT(140, y + 19, 74, MUTED, "样本 %u 天", reference->recorded_days);
    }
}

static void draw_distribution(const movement_view_t *view)
{
    bool today = view->page == MOVEMENT_TODAY;
    heading(today ? "今日分析" : "时段分布", view->battery);
    if (view->selected_day < 0) {
        const char *message = today ? "请先校时" : "暂无记录";
        LEFT(18, 59, 204, MUTED, "%s", view->store_ready ? message : "存储异常，请重启");
        footer(NULL);
        return;
    }
    date_line(view->selected_day);
    bool show_reference = today && view->store_ready && view->hour_reference.hour < MOVEMENT_HOURS_PER_DAY;
    unsigned hourly_reference = view->store_ready ? view->settings.hourly_reference : 0;
    unsigned daily_reference = view->store_ready ? view->settings.daily_reference : 0;
    if (view->day.total || hourly_reference || daily_reference) {
        draw_day_chart(&view->day, show_reference, hourly_reference, daily_reference);
    } else {
        box(16, 83, 208, 112, 10, SHEET);
        const char *empty = view->day.record_count ? "当天暂无胎动" : "当天暂无记录";
        CENTER(24, 127, 192, MUTED, "%s", view->store_ready ? empty : "存储异常，请重启");
    }
    bool extended = show_reference && daily_reference;
    if (show_reference) {
        draw_hour_reference(&view->hour_reference, extended ? 254 : 239);
    }
    const char *hint = NULL;
    if (!today) {
        hint = view->day.record_count ? "上旧下新 中键明细" : "上旧下新";
    } else if (view->day.record_count) {
        hint = "中键明细";
    }
    bottom_hint(extended ? 296 : 280, hint, hint ? INK : MUTED);
}

static void draw_backup(const movement_view_t *view)
{
    heading(view->phone_clock ? "手机校时" : "记录备份", view->battery);
    switch (view->backup) {
    case MOVEMENT_BACKUP_ONLINE: {
        box(16, 79, 208, 99, 10, ROSE);
        LEFT(27, 87, 186, MUTED, "热点名称");
        LEFT(27, 110, 186, INK, "%s", view->backup_ssid);
        LEFT(27, 141, 186, MUTED, "连接无需密码");
        LEFT(18, 189, 204, MUTED, "网页未弹出时打开");
        LEFT(18, 212, 204, INK, "http://" MOVEMENT_TRANSFER_HOST);
        if (view->backup_seconds) {
            LEFT(18, 239, 204, MUTED, "热点剩余 %u 秒", view->backup_seconds);
        } else {
            LEFT(18, 239, 204, MUTED, "正在结束传输");
        }
        footer(view->phone_clock ? "中键手动校时" : NULL);
        return;
    }
    case MOVEMENT_BACKUP_CONFIRM:
        box(16, 89, 208, 93, 10, ROSE);
        CENTER(18, 106, 204, INK, "可导入 %u 笔", view->backup_count);
        CENTER(18, 139, 204, MUTED, "保留已有记录");
        action("中键确认导入", true, true);
        return;
    case MOVEMENT_BACKUP_SAVED:
        CENTER(18, 108, 204, ACCENT, "已导入 %u 笔", view->backup_count);
        break;
    case MOVEMENT_BACKUP_CLOSING:
        CENTER(18, 108, 204, MUTED, "正在关闭热点");
        return;
    case MOVEMENT_BACKUP_SAVING:
        CENTER(18, 108, 204, MUTED, "正在保存记录");
        return;
    case MOVEMENT_BACKUP_SENT:
        CENTER(18, 108, 204, ACCENT, "备份已发送");
        break;
    case MOVEMENT_BACKUP_NO_CHANGES:
        CENTER(18, 108, 204, MUTED, "没有新的记录");
        break;
    case MOVEMENT_BACKUP_FULL:
        CENTER(18, 108, 204, ACCENT, "空间不足，未导入");
        break;
    case MOVEMENT_BACKUP_TIMEOUT:
        CENTER(18, 108, 204, MUTED, "热点已超时关闭");
        break;
    case MOVEMENT_BACKUP_FAILED:
        CENTER(18, 108, 204, ACCENT, view->phone_clock ? "校时失败" : "备份操作失败");
        break;
    case MOVEMENT_BACKUP_CANCELLED:
        break;
    }
    footer(NULL);
}

static void draw_times(const movement_view_t *view)
{
    heading("记录明细", view->battery);
    if (view->selected_day >= 0) {
        date_line(view->selected_day);
    }
    if (!view->history_count) {
        const char *message = view->selected_day < 0 ? "请先校时" : "当天暂无记录";
        LEFT(18, 106, 204, MUTED, "%s", view->store_ready ? message : "存储异常，请重启");
        footer(NULL);
        return;
    }
    for (unsigned i = 0; i < view->history_count; ++i) {
        int y = 83 + 27 * i;
        unsigned ordinal = view->day.record_count - view->history_offset - i;
        movement_record_t record = view->history[i];
        movement_date_t date = movement_date_decode(record.stamp);
        box(16, y, 208, 25, 5, i % 2 == 0 ? SHEET : ROSE);
        LEFT(22, y + 2, 46, INK, "#%u", ordinal);
        if (record.automatic_bpm) {
            CENTER(84, y + 2, 72, ACCENT, "%u BPM", (unsigned)record.automatic_bpm);
        }
        RIGHT(157, y + 2, 63, INK, "%02d:%02d:%02d", date.hour, date.minute, date.second);
    }
    CENTER(18, 246, 204, MUTED, "第 %u / %u 页",
           view->history_offset / MOVEMENT_HISTORY_ROWS + 1,
           (view->day.record_count + MOVEMENT_HISTORY_ROWS - 1) / MOVEMENT_HISTORY_ROWS);
    footer("上下键翻页");
}

static void draw_menu(const movement_view_t *view)
{
    static const char *const options[MOVEMENT_MENU_ITEM_COUNT] = {
        [MOVEMENT_MENU_UNDO] = "撤销最近一笔",
        [MOVEMENT_MENU_CLOCK] = "校准设备时间",
        [MOVEMENT_MENU_BACKUP] = "导出与导入",
        [MOVEMENT_MENU_HEART_CHECK] = "自动胎心监测（实验）",
        [MOVEMENT_MENU_SETTINGS] = "设置",
    };
    heading("记录选项", view->battery);
    for (int item = 0; item < MOVEMENT_MENU_ITEM_COUNT; ++item) {
        int y = 71 + 34 * item;
        bool selected = view->menu_item == (movement_menu_item_t)item;
        box(16, y, 208, 30, 8, selected ? ROSE : SHEET);
        LEFT(30, y + 4, 180, selected ? ACCENT : INK, "%s", options[item]);
    }
    const char *message = status(view);
    if (message) {
        CENTER(18, 244, 204, ACCENT, "%s", message);
    }
    footer("上下选择 中键进入");
}

static const char *heart_status(const movement_view_t *view)
{
    if (view->heart == MOVEMENT_HEART_DELETE_FAILED) {
        return "删除失败";
    }
    if (view->heart == MOVEMENT_HEART_DELETED) {
        return "已删除自动记录";
    }
    if (!view->store_ready) {
        return "存储异常";
    }
    if (!view->clock_ready) {
        return "待校时";
    }
    switch (view->heart) {
    case MOVEMENT_HEART_LISTENING: return "采样中";
    case MOVEMENT_HEART_SAVED: return "已保存估计";
    case MOVEMENT_HEART_UNSTABLE: return "无稳定信号";
    case MOVEMENT_HEART_MIC_ERROR: return "麦克风异常";
    case MOVEMENT_HEART_STOPPED: return "已停止";
    case MOVEMENT_HEART_READY: return "待采样";
    case MOVEMENT_HEART_DELETED:
    case MOVEMENT_HEART_DELETE_FAILED: break;
    }
    return "";
}

static void draw_heart_check(const movement_view_t *view)
{
    const movement_heart_diagnostics_t *meter = &view->heart_diagnostics;
    bool sampling = view->heart == MOVEMENT_HEART_LISTENING;
    heading("胎心监测", view->battery);
    LEFT(18, 62, 204, ACCENT, "实验功能  仅供研究");

    box(16, 88, 208, 34, 9, ROSE);
    if (view->heart == MOVEMENT_HEART_SAVED && view->heart_total) {
        LEFT(26, 95, 120, ACCENT, "已记录第%u次", view->heart_total);
        RIGHT(139, 95, 74, INK, "%u BPM", view->heart_saved_bpm);
    } else {
        LEFT(26, 95, 116, ACCENT, "%s", heart_status(view));
        if (sampling || meter->seconds) {
            RIGHT(139, 95, 74, INK, "%u/%u 秒", (unsigned)meter->seconds,
                  (unsigned)MOVEMENT_HEART_CAPTURE_SECONDS);
        }
    }

    box(16, 130, 208, 84, 9, SHEET);
    LEFT(26, 132, 98, MUTED, "PCM 峰值");
    LEFT(140, 132, 74, MUTED, "频带均值");
    if (meter->seconds) {
        LEFT(26, 152, 98, meter->clipped_samples ? ACCENT : INK, "%u", (unsigned)meter->input_peak);
        LEFT(140, 152, 74, INK, "%u", (unsigned)meter->band_mean);
    } else {
        LEFT(26, 152, 98, MUTED, "--");
        LEFT(140, 152, 74, MUTED, "--");
    }
    if (meter->candidate_bpm) {
        LEFT(26, 172, 102, INK, "候选 %u BPM", (unsigned)meter->candidate_bpm);
    } else {
        LEFT(26, 172, 101, MUTED, "候选 --");
    }
    LEFT(140, 172, 74, INK, "稳定 %u/%u", (unsigned)meter->agreeing_windows,
         (unsigned)MOVEMENT_HEART_REQUIRED_WINDOWS);
    LEFT(26, 192, 98, meter->clipped_samples ? ACCENT : MUTED, "削波 %u", (unsigned)meter->clipped_samples);
    LEFT(140, 192, 74, INK, "双音 %u/%u", (unsigned)meter->paired_windows,
         (unsigned)MOVEMENT_HEART_REQUIRED_PAIRS);

    const char *start = sampling ? "停止采样" : (view->clock_ready ? "开始采样" : "校准设备时间");
    const char *const names[] = {[MOVEMENT_HEART_START] = start, [MOVEMENT_HEART_SHOW_HISTORY] = "自动记录",
                                 [MOVEMENT_HEART_REMOVE_ALL] = "删除全部自动记录"};
    for (int i = 0; i < MOVEMENT_HEART_ACTION_COUNT; ++i) {
        int y = 218 + 26 * i;
        bool enabled = (i == MOVEMENT_HEART_START && sampling) ||
                       (!sampling && (view->store_ready || i == MOVEMENT_HEART_SHOW_HISTORY));
        bool selected = i == (int)view->heart_selected;
        box(16, y, 208, 24, 7, selected && enabled ? INK : SHEET);
        uint32_t color = enabled ? (selected ? SHEET : INK) : MUTED;
        LEFT(26, y + 2, 187, color, "%s", names[i]);
        if (i == MOVEMENT_HEART_SHOW_HISTORY) {
            RIGHT(150, y + 2, 64, color, "%u 笔", view->heart_total);
        }
    }
    bottom_hint(298, sampling ? "中键停止" : "上下选择 中键执行", INK);
}

static void draw_heart_history(const movement_view_t *view)
{
    heading("自动记录", view->battery);
    LEFT(18, 63, 154, MUTED, "共 %u 笔", view->heart_total);
    if (view->heart_count) {
        LEFT(22, 83, 44, MUTED, "次数");
        LEFT(68, 83, 109, MUTED, "记录时间");
        RIGHT(177, 83, 38, MUTED, "BPM");
    }
    for (unsigned i = 0; i < view->heart_count; ++i) {
        movement_record_t record = view->heart_history[i];
        movement_date_t time = movement_date_decode(record.stamp);
        unsigned ordinal = view->heart_total - view->heart_offset - i;
        int y = 105 + 23 * (int)i;
        box(16, y, 208, 22, 5, i % 2 ? ROSE : SHEET);
        LEFT(22, y + 1, 44, INK, "%u", ordinal);
        label(68, y + 4, 109, LV_TEXT_ALIGN_LEFT, &lv_font_montserrat_12, INK,
              "%04d-%02d-%02d  %02d:%02d:%02d", time.year, time.month, time.day,
              time.hour, time.minute, time.second);
        RIGHT(177, y + 1, 38, ACCENT, "%u", (unsigned)record.automatic_bpm);
    }
    if (!view->heart_count) {
        CENTER(18, 148, 204, MUTED, "暂无自动记录");
    }
    bool pages = view->heart_total > MOVEMENT_HEART_HISTORY_ROWS;
    if (pages) {
        CENTER(18, 246, 204, MUTED, "第 %u / %u 页",
               view->heart_offset / MOVEMENT_HEART_HISTORY_ROWS + 1,
               (view->heart_total + MOVEMENT_HEART_HISTORY_ROWS - 1) / MOVEMENT_HEART_HISTORY_ROWS);
    }
    footer(pages ? "上下键翻页" : NULL);
}

static void editable_value_row(int y, int height, const char *name, const char *value, bool selected, bool editing)
{
    int text_y = y + (height - movement_font_16.line_height) / 2;
    box(16, y, 208, height, 8, selected ? ROSE : SHEET);
    if (editing) {
        box(139, text_y, 76, 21, 5, INK);
    }
    LEFT(28, text_y, 106, selected ? ACCENT : INK, "%s", name);
    RIGHT(144, text_y, 65, editing ? SHEET : (selected ? ACCENT : MUTED), "%s", value);
}

static void draw_settings(const movement_view_t *view)
{
    static const char *const names[] = {
        [MOVEMENT_SETTING_THEME] = "主题",
        [MOVEMENT_SETTING_VOLUME] = "记录提示音",
        [MOVEMENT_SETTING_BRIGHTNESS] = "屏幕亮度",
        [MOVEMENT_SETTING_RECORD_GUARD] = "防误记录",
        [MOVEMENT_SETTING_HOURLY_REFERENCE] = "每小时参考",
        [MOVEMENT_SETTING_DAILY_REFERENCE] = "每日参考",
    };
    enum { row_top = 68, row_step = 25, row_height = 23 };
    const movement_settings_editor_t *editor = &view->setting_editor;
    char volume[5], brightness[5];
    char hourly[sizeof("65535 次")], daily[sizeof("65535 次")];
    snprintf(volume, sizeof(volume), "%u%%", (unsigned)view->settings.volume);
    snprintf(brightness, sizeof(brightness), "%u%%", (unsigned)view->settings.brightness);
    snprintf(hourly, sizeof(hourly), "%u 次", (unsigned)view->settings.hourly_reference);
    snprintf(daily, sizeof(daily), "%u 次", (unsigned)view->settings.daily_reference);
    const char *values[] = {
        [MOVEMENT_SETTING_THEME] = view->settings.theme == MOVEMENT_THEME_DARK ? "暗黑" : "粉亮",
        [MOVEMENT_SETTING_VOLUME] = view->settings.volume ? volume : "静音",
        [MOVEMENT_SETTING_BRIGHTNESS] = brightness,
        [MOVEMENT_SETTING_RECORD_GUARD] = view->settings.record_guard_disabled ? "关闭" : "1 分钟",
        [MOVEMENT_SETTING_HOURLY_REFERENCE] = view->settings.hourly_reference ? hourly : "关闭",
        [MOVEMENT_SETTING_DAILY_REFERENCE] = view->settings.daily_reference ? daily : "关闭",
    };
    heading("设置", view->battery);
    for (unsigned field = 0; field < sizeof(names) / sizeof(names[0]); ++field) {
        int y = row_top + row_step * (int)field;
        bool selected = editor->field == (movement_setting_field_t)field;
        editable_value_row(y, row_height, names[field], values[field], selected, selected && editor->editing);
    }

    int save_y = row_top + row_step * MOVEMENT_SETTING_SAVE;
    bool ready_to_save = editor->field == MOVEMENT_SETTING_SAVE;
    box(16, save_y, 208, row_height, 8, ready_to_save ? INK : SHEET);
    CENTER(18, save_y + 1, 204, ready_to_save ? SHEET : MUTED, "保存设置");
    int clear_y = row_top + row_step * MOVEMENT_SETTING_CLEAR;
    bool ready_to_clear = editor->field == MOVEMENT_SETTING_CLEAR;
    box(16, clear_y, 208, row_height, 8, ready_to_clear ? ROSE : SHEET);
    CENTER(18, clear_y + 1, 204, ready_to_clear ? ACCENT : MUTED, "清空记录");

    const char *hint = editor->editing ? "上下调整 中键确认" : "上下选择 中键进入";
    if (!view->store_ready) {
        hint = "清空未完成，请重启";
    } else if (editor->editing &&
               (editor->field == MOVEMENT_SETTING_HOURLY_REFERENCE || editor->field == MOVEMENT_SETTING_DAILY_REFERENCE)) {
        hint = "上下±1 长按±10 中键确认";
    } else if (ready_to_clear) {
        hint = view->notice == MOVEMENT_NOTICE_CLEARED || view->notice == MOVEMENT_NOTICE_NO_RECORD
               ? status(view) : "上下选择 中键进入";
    } else if (ready_to_save) {
        hint = view->notice == MOVEMENT_NOTICE_SETTINGS_SAVE_FAILED ? "保存失败，按中键重试" : "上下选择 中键保存";
    }
    footer(hint);
}

static void draw_clear_records(const movement_view_t *view)
{
    bool automatic = view->page == MOVEMENT_HEART_DELETE;
    heading(automatic ? "删除自动" : "清空记录", view->battery);
    box(16, 88, 208, 84, 10, ROSE);
    if (view->clear == MOVEMENT_CLEAR_RUNNING) {
        if (automatic) {
            CENTER(18, 111, 204, ACCENT, "正在删除自动记录");
        } else {
            CENTER(18, 111, 204, ACCENT, "正在清空 %u 笔记录", view->clear_count);
        }
        return;
    }

    if (automatic) {
        CENTER(18, 101, 204, INK, "删除全部自动记录？");
        CENTER(18, 135, 204, ACCENT, "保留 %u 笔手动记录", view->heart_manual_count);
    } else {
        CENTER(18, 101, 204, INK, "清空全部 %u 笔记录？", view->clear_count);
        CENTER(18, 135, 204, ACCENT, "删除后无法撤销");
    }
    bool cancel_selected = view->clear == MOVEMENT_CLEAR_CANCEL;
    box(16, 185, 208, 34, 8, cancel_selected ? INK : SHEET);
    CENTER(18, 192, 204, cancel_selected ? SHEET : INK, "取消");
    box(16, 226, 208, 34, 8, cancel_selected ? SHEET : ROSE);
    CENTER(18, 233, 204, cancel_selected ? MUTED : ACCENT, "%s", automatic ? "确认删除" : "确认清空");
    footer("上下选择 中键确认");
}

static void draw_clock(const movement_view_t *view)
{
    enum { row_top = 86, row_step = 30, row_height = 26 };
    static const char *const fields[] = {"年", "月", "日", "小时", "分钟"};
    const movement_clock_editor_t *editor = &view->clock_editor;
    const movement_date_t *date = &editor->date;
    int values[] = {date->year, date->month, date->day, date->hour, date->minute};
    heading("校准时间", view->battery);
    LEFT(18, 58, 204, MUTED, "请对照当前本地时间");
    for (unsigned i = 0; i < sizeof(values) / sizeof(*values); ++i) {
        char value[12];
        snprintf(value, sizeof(value), "%02d", values[i]);
        bool selected = (unsigned)editor->field == i;
        editable_value_row(row_top + row_step * (int)i, row_height, fields[i], value,
                           selected, selected && editor->editing);
    }
    int save_y = row_top + row_step * MOVEMENT_CONFIRM_TIME;
    bool ready_to_save = editor->field == MOVEMENT_CONFIRM_TIME;
    box(16, save_y, 208, row_height, 8, ready_to_save ? INK : SHEET);
    CENTER(18, save_y + 3, 204, ready_to_save ? SHEET : MUTED, "保存时间");

    const char *hint = "上下选择 中键进入";
    if (editor->editing) {
        hint = "上下调整 中键确认";
    } else if (ready_to_save) {
        hint = "上下选择 中键保存";
    }
    footer(hint);
}

static void draw_undo(const movement_view_t *view)
{
    heading("撤销记录", view->battery);
    movement_date_t date = movement_date_decode(view->latest.stamp);
    box(16, 93, 208, 120, 12, ROSE);
    CENTER(18, 104, 204, ACCENT, "删除最近记录？");
    CENTER(18, 137, 204, INK, "%04d-%02d-%02d", date.year, date.month, date.day);
    CENTER(18, 162, 204, INK, "%02d:%02d:%02d", date.hour, date.minute, date.second);
    if (view->latest.automatic_bpm) {
        CENTER(18, 186, 204, ACCENT, "自动估计 %u BPM", (unsigned)view->latest.automatic_bpm);
    } else {
        CENTER(18, 186, 204, MUTED, "手动记录");
    }
    action("中键确认撤销", view->store_ready, true);
}

void movement_ui_draw(const movement_view_t *view)
{
    const movement_palette_t *palette = view->settings.theme == MOVEMENT_THEME_DARK ? &dark_palette : &pink_palette;
    if (s_palette != palette) {
        s_palette = palette;
        lv_obj_set_style_bg_color(lv_screen_active(), lv_color_hex(PAPER), 0);
    }
    if (s_last_page != view->page) {
        lv_obj_clean(s_background);
        lv_obj_clean(s_foreground);
        memset(s_boxes, 0, sizeof(s_boxes));
        memset(s_labels, 0, sizeof(s_labels));
        s_last_page = view->page;
    }
    s_box_count = s_label_count = 0;
    switch (view->page) {
    case MOVEMENT_HOME: draw_home(view); break;
    case MOVEMENT_WEEK: draw_week(view); break;
    case MOVEMENT_HOURS_VIEW:
    case MOVEMENT_TODAY: draw_distribution(view); break;
    case MOVEMENT_TIMES: draw_times(view); break;
    case MOVEMENT_MENU: draw_menu(view); break;
    case MOVEMENT_SETTINGS: draw_settings(view); break;
    case MOVEMENT_CLEAR_RECORDS:
    case MOVEMENT_HEART_DELETE: draw_clear_records(view); break;
    case MOVEMENT_CLOCK: draw_clock(view); break;
    case MOVEMENT_UNDO: draw_undo(view); break;
    case MOVEMENT_BACKUP: draw_backup(view); break;
    case MOVEMENT_HEART_CHECK: draw_heart_check(view); break;
    case MOVEMENT_HEART_HISTORY: draw_heart_history(view); break;
    }
    for (unsigned i = s_box_count; i < sizeof(s_boxes) / sizeof(*s_boxes) && s_boxes[i]; ++i) {
        lv_obj_add_flag(s_boxes[i], LV_OBJ_FLAG_HIDDEN);
    }
    for (unsigned i = s_label_count; i < sizeof(s_labels) / sizeof(*s_labels) && s_labels[i]; ++i) {
        lv_obj_add_flag(s_labels[i], LV_OBJ_FLAG_HIDDEN);
    }
}
