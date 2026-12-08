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
#define HOUR_REFERENCE_LINE (s_palette->hour_reference_line)

typedef struct {
    uint32_t ink, muted, accent, bar_muted, rose, paper, sheet, grid, reference_line, hour_reference_line;
} movement_palette_t;

static const movement_palette_t pink_palette = {
    .ink = 0x382334, .muted = 0x715664, .accent = 0xA23858, .bar_muted = 0xC9778C,
    .rose = 0xF8E1E4, .paper = 0xFFF6F1, .sheet = 0xFFFDFC, .grid = 0xEBD5D9,
    .reference_line = 0x2E7458, .hour_reference_line = 0x78747C,
};

static const movement_palette_t dark_palette = {
    .ink = 0xFFF2F7, .muted = 0xC6ABB9, .accent = 0xFF9FBE, .bar_muted = 0xC46F93,
    .rose = 0x422735, .paper = 0x18121A, .sheet = 0x29202B, .grid = 0x513949,
    .reference_line = 0x8BD7AD, .hour_reference_line = 0xB2ADB7,
};

static const movement_palette_t *s_palette = &pink_palette;

static lv_obj_t *s_background;
static lv_obj_t *s_foreground;
static lv_obj_t *s_hour_reference_plot;
static lv_obj_t *s_heart_trend_lines[MOVEMENT_HEART_TREND_POINTS / 2];
static lv_obj_t *s_heart_wave_lines[2];
enum { HOUR_OUTLINE_POINTS = 6 };
static lv_point_precise_t s_hour_outline_points[MOVEMENT_HOURS_PER_DAY * HOUR_OUTLINE_POINTS];
static unsigned s_hour_outline_count;
static lv_point_precise_t s_heart_trend_points[MOVEMENT_HEART_TREND_POINTS];
static lv_point_precise_t s_heart_wave_points[2][MOVEMENT_HEART_WAVEFORM_POINTS];
// A full day can show 24 bars, plus the header, chart guides and cards.
static lv_obj_t *s_boxes[MOVEMENT_HOURS_PER_DAY + 16];
// The automatic history has four columns, a title, battery, subtitle, page number and footer.
static lv_obj_t *s_labels[MOVEMENT_HEART_HISTORY_ROWS * 4 + 9];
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
    lv_obj_t *obj = *slot;
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    // Reapplying an identical style schedules a repaint of the object.
    if (lv_obj_get_style_radius(obj, LV_PART_MAIN) != radius) {
        lv_obj_set_style_radius(obj, radius, 0);
    }
    lv_color_t background = lv_color_hex(color);
    if (!lv_color_eq(lv_obj_get_style_bg_color(obj, LV_PART_MAIN), background)) {
        lv_obj_set_style_bg_color(obj, background, 0);
    }
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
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
    lv_obj_t *obj = *slot;
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_width(obj, width);
    if (lv_obj_get_style_text_font(obj, LV_PART_MAIN) != font) {
        lv_obj_set_style_text_font(obj, font, 0);
    }
    int letter_space = font == &lv_font_montserrat_12 ? -1 : 0;
    if (lv_obj_get_style_text_letter_space(obj, LV_PART_MAIN) != letter_space) {
        lv_obj_set_style_text_letter_space(obj, letter_space, 0);
    }
    lv_color_t foreground = lv_color_hex(color);
    if (!lv_color_eq(lv_obj_get_style_text_color(obj, LV_PART_MAIN), foreground)) {
        lv_obj_set_style_text_color(obj, foreground, 0);
    }
    if (lv_obj_get_style_text_align(obj, LV_PART_MAIN) != alignment) {
        lv_obj_set_style_text_align(obj, alignment, 0);
    }
    if (strcmp(lv_label_get_text(obj), text) != 0) {
        lv_label_set_text(obj, text);
    }
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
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
    case MOVEMENT_NOTICE_RECORD_CHANGED: return "时间已更新";
    case MOVEMENT_NOTICE_RECORD_DELETED: return "已删除此记录";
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
        const char *kind = view->latest.automatic_bpm ? "最近自动" : "最近一次";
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
        LEFT(record_x + 20, record_y + 9, 53, pink_palette.paper, "记一次");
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

static void add_hour_outline(int x, int top, int width, int bottom)
{
    lv_point_precise_t *points = &s_hour_outline_points[s_hour_outline_count];
    int right = x + width - 1;
    points[0] = (lv_point_precise_t){x, top};
    points[1] = (lv_point_precise_t){right, top};
    points[2] = (lv_point_precise_t){right, bottom};
    points[3] = (lv_point_precise_t){x, bottom};
    points[4] = points[0];
    // Separate columns while drawing all their outlines in one task.
    points[5] = (lv_point_precise_t){LV_DRAW_LINE_POINT_NONE, LV_DRAW_LINE_POINT_NONE};
    s_hour_outline_count += HOUR_OUTLINE_POINTS;
}

static void draw_hour_outlines(lv_event_t *event)
{
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = lv_color_hex(HOUR_REFERENCE_LINE);
    line.dash_width = 3;
    line.dash_gap = 3;
    line.points = s_hour_outline_points;
    line.point_cnt = s_hour_outline_count;
    lv_draw_line(lv_event_get_layer(event), &line);
}

static void draw_day_chart(const movement_view_t *view,
                           unsigned hourly_reference, unsigned daily_reference,
                           unsigned reference_count)
{
    enum { chart_x = 23, hour_spacing = 8, bar_width = 6, card_top = 83 };
    bool today = view->page == MOVEMENT_TODAY;
    const movement_day_stats_t *day = &view->day;
    const uint16_t *reference = view->hour_reference.mean_tenths;
    int extra = daily_reference ? 20 : 0;
    int chart_top = 134 + extra;
    int chart_bottom = today ? 217 : 202 + extra;
    int plot_height = chart_bottom - chart_top;
    unsigned peak = 0, reference_peak = 0;
    int peak_hour = 0;
    for (int hour = 0; hour < MOVEMENT_HOURS_PER_DAY; ++hour) {
        if (day->hours[hour] > peak) {
            peak = day->hours[hour];
            peak_hour = hour;
        }
        if (reference_count && reference[hour] > reference_peak) {
            reference_peak = reference[hour];
        }
    }
    int card_bottom = chart_bottom + (reference_count ? 40 : 21);
    box(16, card_top, 208, card_bottom - card_top, 10, SHEET);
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
    unsigned scale_tenths = 10 * (peak > hourly_reference ? peak : hourly_reference);
    if (reference_peak > scale_tenths) {
        scale_tenths = reference_peak;
    }
    box(chart_x, chart_bottom, chart_width, 1, 0, GRID);
    if (hourly_reference) {
        reference_legend("每小时", hourly_reference);
        int height = count_height(hourly_reference * 10, scale_tenths, plot_height);
        box(chart_x, chart_bottom - height, chart_width, 1, 0, REFERENCE_LINE);
    }
    if (reference_count) {
        int hour = view->reference_hour;
        unsigned mean_tenths = reference[hour];
        int x = chart_x + hour * hour_spacing;
        if (reference_count > 1) {
            box(x + 1, chart_bottom + 1, 4, 2, 1, HOUR_REFERENCE_LINE);
        }
        int legend_y = chart_bottom + 19;
        box(27, legend_y + 9, 3, 1, 0, HOUR_REFERENCE_LINE);
        box(33, legend_y + 9, 3, 1, 0, HOUR_REFERENCE_LINE);
        LEFT(42, legend_y, 171, MUTED, "%02d:00 参考 %u.%u 次", hour, mean_tenths / 10, mean_tenths % 10);
    }
    for (int hour = 0; hour < MOVEMENT_HOURS_PER_DAY; ++hour) {
        int x = chart_x + hour * hour_spacing;
        bool has_reference = reference_count && reference[hour];
        unsigned count = day->hours[hour];
        if (count) {
            int height = count_height(count * 10, scale_tenths, plot_height);
            // Leave the reference visible at both sides when this hour also has an entry.
            box(has_reference ? x + 1 : x, chart_bottom - height,
                has_reference ? bar_width - 2 : bar_width, height, 1,
                hour == peak_hour ? ACCENT : BAR_MUTED);
        }
        if (has_reference) {
            int height = count_height(reference[hour], scale_tenths, plot_height);
            add_hour_outline(x, chart_bottom - height, bar_width, chart_bottom - 1);
        }
        if (hour % 6 == 0 || hour == MOVEMENT_HOURS_PER_DAY - 1) {
            label(x - 9, chart_bottom + 4, 24, LV_TEXT_ALIGN_CENTER, &lv_font_montserrat_12,
                  MUTED, "%02d", hour);
        }
    }
    if (reference_count) {
        if (!s_hour_reference_plot) {
            s_hour_reference_plot = lv_obj_create(s_foreground);
            plain(s_hour_reference_plot);
            lv_obj_add_event_cb(s_hour_reference_plot, draw_hour_outlines, LV_EVENT_DRAW_MAIN, NULL);
        }
        lv_obj_set_pos(s_hour_reference_plot, chart_x, chart_top);
        lv_obj_set_size(s_hour_reference_plot, chart_width, plot_height);
        lv_obj_remove_flag(s_hour_reference_plot, LV_OBJ_FLAG_HIDDEN);
    }
    if (day->total) {
        first_and_last(day, today ? 260 : chart_bottom + (daily_reference ? 20 : 24));
    }
}

static void draw_distribution(const movement_view_t *view)
{
    bool today = view->page == MOVEMENT_TODAY;
    s_hour_outline_count = 0;
    if (s_hour_reference_plot) {
        lv_obj_add_flag(s_hour_reference_plot, LV_OBJ_FLAG_HIDDEN);
    }
    heading(today ? "今日分析" : "时段分布", view->battery);
    if (view->selected_day < 0) {
        const char *message = today ? "请先校时" : "暂无记录";
        LEFT(18, 59, 204, MUTED, "%s", view->store_ready ? message : "存储异常，请重启");
        footer(NULL);
        return;
    }
    date_line(view->selected_day);
    unsigned reference_count = today && view->store_ready ? view->hour_reference.count : 0;
    unsigned hourly_reference = view->store_ready ? view->settings.hourly_reference : 0;
    unsigned daily_reference = view->store_ready ? view->settings.daily_reference : 0;
    if (view->day.total || hourly_reference || daily_reference || reference_count) {
        draw_day_chart(view, hourly_reference, daily_reference, reference_count);
    } else {
        box(16, 83, 208, 112, 10, SHEET);
        const char *empty = view->day.record_count ? "当天暂无胎动" : "当天暂无记录";
        CENTER(24, 127, 192, MUTED, "%s", view->store_ready ? empty : "存储异常，请重启");
    }
    const char *hint = NULL;
    if (!today) {
        hint = view->day.record_count ? "上旧下新 中键明细" : "上旧下新";
    } else if (reference_count > 1) {
        hint = view->day.record_count ? "上下选时 中键明细" : "上下选时";
    } else if (view->day.record_count) {
        hint = "中键明细";
    }
    bottom_hint(today ? 299 : 280, hint, hint ? INK : MUTED);
}

static void draw_backup(const movement_view_t *view)
{
    heading(view->phone_clock ? "手机校时" : "数据管理", view->battery);
    switch (view->backup) {
    case MOVEMENT_BACKUP_ONLINE: {
        box(16, 79, 208, 99, 10, ROSE);
        LEFT(27, 87, 186, MUTED, "热点名称");
        LEFT(27, 110, 186, INK, "%s", view->backup_ssid);
        LEFT(27, 141, 186, MUTED, "连接无需密码");
        LEFT(18, 189, 204, MUTED, "网页未弹出时打开");
        LEFT(18, 212, 204, INK, "http://" MOVEMENT_TRANSFER_HOST);
        if (!view->phone_clock) {
            LEFT(18, 239, 204, MUTED, "用手机网页管理记录");
        } else if (view->backup_seconds) {
            LEFT(18, 239, 204, MUTED, "热点剩余 %u 秒", view->backup_seconds);
        } else {
            LEFT(18, 239, 204, MUTED, "正在结束传输");
        }
        footer(view->phone_clock ? "中键手动校时" : NULL);
        return;
    }
    case MOVEMENT_BACKUP_CLOSING:
        CENTER(18, 108, 204, MUTED, "正在关闭热点");
        return;
    case MOVEMENT_BACKUP_TIMEOUT:
        CENTER(18, 108, 204, MUTED, "热点已超时关闭");
        break;
    case MOVEMENT_BACKUP_FAILED:
        CENTER(18, 108, 204, ACCENT, view->phone_clock ? "校时失败" : "热点启动失败");
        break;
    case MOVEMENT_BACKUP_CANCELLED:
        break;
    }
    footer(NULL);
}

static void draw_times(const movement_view_t *view)
{
    heading("记录明细", view->battery);
    const char *message = NULL;
    if (!view->store_ready || view->notice == MOVEMENT_NOTICE_RECORD_CHANGED ||
        view->notice == MOVEMENT_NOTICE_RECORD_DELETED || view->notice == MOVEMENT_NOTICE_NO_RECORD) {
        message = status(view);
    }
    if (view->selected_day >= 0) {
        date_line(view->selected_day);
    }
    if (!view->history_count) {
        const char *empty = view->selected_day < 0 ? "请先校时" : "当天暂无记录";
        LEFT(18, 106, 204, MUTED, "%s", view->store_ready ? empty : message);
        if (view->store_ready && message) {
            CENTER(18, 246, 204, ACCENT, "%s", message);
        }
        footer(NULL);
        return;
    }
    for (unsigned i = 0; i < view->history_count; ++i) {
        int y = 83 + 27 * i;
        unsigned ordinal = view->day.record_count - view->history_offset - i;
        movement_record_t record = view->history[i];
        movement_date_t date = movement_date_decode(record.stamp);
        bool selected = view->history_offset + i == view->history_selected;
        uint32_t row_color = selected ? INK : (i % 2 == 0 ? SHEET : ROSE);
        uint32_t text_color = selected ? SHEET : INK;
        box(16, y, 208, 25, 5, row_color);
        LEFT(22, y + 2, 46, text_color, "#%u", ordinal);
        if (record.automatic_bpm) {
            CENTER(84, y + 2, 72, selected ? SHEET : ACCENT, "%u BPM", (unsigned)record.automatic_bpm);
        }
        RIGHT(157, y + 2, 63, text_color, "%02d:%02d:%02d", date.hour, date.minute, date.second);
    }
    if (message) {
        CENTER(18, 246, 204, ACCENT, "%s", message);
    } else {
        CENTER(18, 246, 204, MUTED, "第 %u / %u 页",
               view->history_offset / MOVEMENT_HISTORY_ROWS + 1,
               (view->day.record_count + MOVEMENT_HISTORY_ROWS - 1) / MOVEMENT_HISTORY_ROWS);
    }
    footer(view->store_ready ? "上下选择 中键编辑" : "上下选择");
}

static void draw_record_options(const movement_view_t *view)
{
    bool deleting = view->page == MOVEMENT_RECORD_DELETE;
    heading(deleting ? "删除记录" : "编辑记录", view->battery);
    movement_record_t record = view->selected_record;
    movement_date_t date = movement_date_decode(record.stamp);
    box(16, 70, 208, 94, 10, ROSE);
    LEFT(28, 77, 64, ACCENT, "#%u", view->record_number);
    if (record.automatic_bpm) {
        RIGHT(128, 77, 84, ACCENT, "%u BPM", (unsigned)record.automatic_bpm);
    }
    CENTER(18, 106, 204, INK, "%04d-%02d-%02d", date.year, date.month, date.day);
    CENTER(18, 132, 204, INK, "%02d:%02d:%02d", date.hour, date.minute, date.second);

    if (view->record_saving) {
        CENTER(18, 202, 204, ACCENT, "正在删除");
        return;
    }
    bool lower = deleting ? view->clear == MOVEMENT_CLEAR_ACCEPT : view->record_delete_selected;
    box(16, 179, 208, 34, 8, lower ? SHEET : INK);
    CENTER(18, 186, 204, lower ? INK : SHEET, "%s", deleting ? "取消" : "修改时间");
    box(16, 221, 208, 34, 8, lower ? INK : SHEET);
    CENTER(18, 228, 204, lower ? SHEET : ACCENT, "%s", deleting ? "确认删除" : "删除记录");
    footer("上下选择 中键确认");
}

static void draw_menu(const movement_view_t *view)
{
    static const char *const options[MOVEMENT_MENU_ITEM_COUNT] = {
        [MOVEMENT_MENU_UNDO] = "撤销最近一次",
        [MOVEMENT_MENU_CLOCK] = "校准设备时间",
        [MOVEMENT_MENU_BACKUP] = "数据管理",
        [MOVEMENT_MENU_HEART_CHECK] = "胎心监测（实验）",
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

static void draw_heart_guide(const movement_view_t *view)
{
    heading("胎心监测", view->battery);
    LEFT(18, 62, 204, ACCENT, "实验功能 仅供研究");
    box(16, 94, 208, 110, 9, SHEET);
    CENTER(24, 107, 192, MUTED, "在安静环境下");
    CENTER(24, 130, 192, INK, "将设备的麦克风一侧");
    label(24, 156, 192, LV_TEXT_ALIGN_CENTER, &movement_font_24, INK, "贴紧腹部");
    action("按 OK 进入", true, false);
    bottom_hint(298, NULL, MUTED);
}

static const char *heart_status(const movement_view_t *view)
{
    if (view->heart == MOVEMENT_HEART_MOVEMENT_SAVE_FAILED) {
        return "保存失败";
    }
    if (view->heart == MOVEMENT_HEART_CLEAR_FAILED) {
        return "清空失败";
    }
    if (view->heart == MOVEMENT_HEART_CLEARED) {
        return "已清空监测记录";
    }
    if (!view->store_ready) {
        return "存储异常";
    }
    if (view->heart == MOVEMENT_HEART_STORAGE_FULL) {
        return "空间不足";
    }
    if (!view->clock_ready) {
        return "待校时";
    }
    if (view->heart_paused) {
        return "已暂停";
    }
    switch (view->heart) {
    case MOVEMENT_HEART_LISTENING: return "监测中";
    case MOVEMENT_HEART_SAVED: return "已保存估计";
    case MOVEMENT_HEART_MIC_ERROR: return "麦克风异常";
    case MOVEMENT_HEART_STOPPED: return "已停止";
    case MOVEMENT_HEART_FINISHED: return "监测已结束";
    case MOVEMENT_HEART_READY: return "待采样";
    case MOVEMENT_HEART_LOW_SIGNAL: return "本分钟无效";
    case MOVEMENT_HEART_CLEARED:
    case MOVEMENT_HEART_CLEAR_FAILED:
    case MOVEMENT_HEART_MOVEMENT_SAVED:
    case MOVEMENT_HEART_MOVEMENT_SAVE_FAILED:
    case MOVEMENT_HEART_STORAGE_FULL: break;
    }
    return "";
}

static void draw_heart_check(const movement_view_t *view)
{
    enum { status_y = 64, meter_y = status_y + 35 };
    const movement_heart_diagnostics_t *meter = &view->heart_diagnostics;
    bool monitoring = movement_heart_running(view);
    heading("胎心监测", view->battery);

    box(16, status_y, 208, 31, 9, ROSE);
    if (view->heart == MOVEMENT_HEART_MOVEMENT_SAVED) {
        LEFT(26, status_y + 5, 117, ACCENT, "已保存 %u 次", view->heart_movement_saved);
    } else if (view->heart == MOVEMENT_HEART_SAVED && view->heart_total) {
        LEFT(26, status_y + 5, 117, ACCENT, "已记录第%u次", view->heart_total);
    } else {
        LEFT(26, status_y + 5, 117, ACCENT, "%s", heart_status(view));
    }
    unsigned remaining = view->heart_seconds_left;
    if (!remaining && view->heart == MOVEMENT_HEART_READY) {
        remaining = MOVEMENT_HEART_SESSION_MINUTES * 60;
    }
    label(144, status_y, 70, LV_TEXT_ALIGN_RIGHT, &movement_font_24, INK,
          "%02u:%02u", remaining / 60, remaining % 60);

    if (monitoring) {
        box(16, meter_y, 208, 60, 9, SHEET);
        if (meter->seconds) {
            LEFT(26, meter_y, 104, meter->clipped_samples ? ACCENT : INK, "峰值 %u", (unsigned)meter->input_peak);
            LEFT(132, meter_y, 86, INK, "频带 %u", (unsigned)meter->band_mean);
        } else {
            LEFT(26, meter_y, 104, MUTED, "峰值 --");
            LEFT(132, meter_y, 86, MUTED, "频带 --");
        }
        if (meter->candidate_bpm) {
            LEFT(26, meter_y + 20, 104, INK, "候选 %u BPM", (unsigned)meter->candidate_bpm);
        } else {
            LEFT(26, meter_y + 20, 104, MUTED, "候选 --");
        }
        unsigned required = meter->stable_bpm && meter->agreeing_windows == MOVEMENT_HEART_REQUIRED_CLEAR_WINDOWS
            ? MOVEMENT_HEART_REQUIRED_CLEAR_WINDOWS : MOVEMENT_HEART_REQUIRED_WINDOWS;
        LEFT(132, meter_y + 20, 86, INK, "稳定 %u/%u", (unsigned)meter->agreeing_windows, required);
        LEFT(26, meter_y + 40, 104, meter->clipped_samples ? ACCENT : MUTED, "削波 %u", (unsigned)meter->clipped_samples);
        if (meter->inferred_beats) {
            LEFT(132, meter_y + 40, 86, INK, "补拍 %u", (unsigned)meter->inferred_beats);
        } else {
            LEFT(132, meter_y + 40, 86, INK, "双音 %u/%u", (unsigned)meter->paired_windows,
                 (unsigned)MOVEMENT_HEART_REQUIRED_PAIRS);
        }
    }

    const char *start = monitoring ? "暂停监测" : (view->heart_paused ? "继续监测" :
                        (view->clock_ready ? "开始监测" : "校准设备时间"));
    const char *const names[] = {[MOVEMENT_HEART_START] = start, [MOVEMENT_HEART_STOP] = "停止监测",
                                 [MOVEMENT_HEART_SHOW_TREND] = "胎心趋势",
                                 [MOVEMENT_HEART_SHOW_WAVEFORM] = "信号波形",
                                 [MOVEMENT_HEART_SAVE_MOVEMENT] = "保存自动胎动",
                                 [MOVEMENT_HEART_SHOW_SETTINGS] = "胎心设置"};
    int y = monitoring ? meter_y + 63 : status_y + 47;
    for (int i = 0; i < MOVEMENT_HEART_ACTION_COUNT; ++i) {
        if (!movement_heart_action_visible(view, i)) {
            continue;
        }
        bool enabled = view->store_ready || i == MOVEMENT_HEART_STOP ||
                       (i == MOVEMENT_HEART_START && monitoring) ||
                       i == MOVEMENT_HEART_SHOW_TREND || i == MOVEMENT_HEART_SHOW_WAVEFORM;
        if (i == MOVEMENT_HEART_SAVE_MOVEMENT && !view->heart_pending) {
            enabled = false;
        }
        bool selected = i == (int)view->heart_selected;
        box(16, y, 208, 22, 7, selected && enabled ? INK : SHEET);
        uint32_t color = enabled ? (selected ? SHEET : INK) : MUTED;
        LEFT(26, y + 1, 187, color, "%s", names[i]);
        if (i == MOVEMENT_HEART_SHOW_TREND) {
            RIGHT(112, y + 1, 102, color, "%u 次", view->heart_total);
        } else if (i == MOVEMENT_HEART_SHOW_WAVEFORM) {
            RIGHT(112, y + 1, 102, color, "%u 次", meter->analyzed_windows);
        } else if (i == MOVEMENT_HEART_SAVE_MOVEMENT) {
            RIGHT(112, y + 1, 102, color, "%u 次", view->heart_pending);
        }
        y += monitoring ? 23 : 25;
    }
    bottom_hint(298, "上下选择 中键执行", INK);
}

static void heart_history_footer(const movement_view_t *view, unsigned rows)
{
    bool pages = view->heart_total > rows;
    bool preview = view->page == MOVEMENT_HEART_REVIEW;
    bool trend = view->page == MOVEMENT_HEART_TREND;
    if (pages) {
        CENTER(18, 246, 204, MUTED, preview || trend ? "第 %u / %u 页 上下翻页" : "第 %u / %u 页",
               view->heart_offset / rows + 1, (view->heart_total + rows - 1) / rows);
    }
    if (preview) {
        if (view->heart_saving) {
            CENTER(18, 275, 204, ACCENT, "保存中");
        } else {
            footer("中键确认保存");
        }
    } else if (trend) {
        footer("中键胎心记录");
    } else {
        footer(pages ? "上下键翻页" : NULL);
    }
}

static const char *heart_record_status(movement_record_t record)
{
    if (record.suspected_movement) {
        return "胎动";
    }
    switch (record.heart_quality) {
    case MOVEMENT_HEART_QUALITY_MEASURED: return "整拍";
    case MOVEMENT_HEART_QUALITY_INFERRED: return "补拍";
    case MOVEMENT_HEART_QUALITY_MISSING: return "无效";
    case MOVEMENT_HEART_QUALITY_ESTIMATED: return "预估";
    case MOVEMENT_HEART_QUALITY_UNSPECIFIED: return "--";
    }
    return "--";
}

static void draw_heart_history(const movement_view_t *view)
{
    bool preview = view->page == MOVEMENT_HEART_REVIEW;
    heading(preview ? "胎动预览" : "胎心记录", view->battery);
    LEFT(18, 62, 204, MUTED, preview ? "待保存 %u 次" : "实验估计  共 %u 次", view->heart_total);
    if (view->heart_count) {
        LEFT(20, 83, 36, MUTED, "次数");
        LEFT(57, 83, 93, MUTED, "记录时间");
        RIGHT(150, 83, 35, MUTED, "BPM");
        CENTER(188, 83, 32, MUTED, "状态");
    }
    for (unsigned i = 0; i < view->heart_count; ++i) {
        movement_record_t record = view->heart_history[i];
        movement_date_t time = movement_date_decode(record.stamp);
        unsigned ordinal = view->heart_total - view->heart_offset - i;
        int y = 105 + 23 * (int)i;
        box(16, y, 208, 22, 5, i % 2 ? ROSE : SHEET);
        label(20, y + 4, 36, LV_TEXT_ALIGN_LEFT, &lv_font_montserrat_12, INK, "#%u", ordinal);
        label(57, y + 4, 99, LV_TEXT_ALIGN_LEFT, &lv_font_montserrat_12, INK,
              "%02d-%02d-%02d %02d:%02d:%02d", time.year % 100, time.month, time.day,
              time.hour, time.minute, time.second);
        if (record.automatic_bpm) {
            RIGHT(156, y + 1, 29, ACCENT, "%u", (unsigned)record.automatic_bpm);
        } else {
            RIGHT(156, y + 1, 29, MUTED, "--");
        }
        if (record.suspected_movement) {
            box(186, y + 1, 36, 20, 5, ACCENT);
        }
        bool highlight_quality = record.heart_quality == MOVEMENT_HEART_QUALITY_INFERRED ||
                                 record.heart_quality == MOVEMENT_HEART_QUALITY_ESTIMATED;
        uint32_t status_color = record.suspected_movement ? SHEET : (highlight_quality ? ACCENT : MUTED);
        CENTER(188, y + 1, 32, status_color, "%s", heart_record_status(record));
    }
    if (!view->heart_count) {
        CENTER(18, 148, 204, MUTED, "%s", preview ? "暂无待保存胎动" : "暂无胎心记录");
    }
    heart_history_footer(view, MOVEMENT_HEART_HISTORY_ROWS);
}

static void draw_heart_trend_lines(unsigned count)
{
    unsigned first = 0, used = 0;
    for (unsigned end = 0; end <= count; ++end) {
        if (end < count && s_heart_trend_points[end].y >= 0) {
            continue;
        }
        if (end >= first + 2) {
            lv_obj_t **line = &s_heart_trend_lines[used++];
            if (!*line) {
                *line = lv_line_create(s_background);
                plain(*line);
                lv_obj_set_size(*line, 240, 231);
                lv_obj_set_style_line_width(*line, 2, 0);
            }
            lv_obj_set_style_line_color(*line, lv_color_hex(ACCENT), 0);
            lv_line_set_points(*line, s_heart_trend_points + first, end - first);
            lv_obj_remove_flag(*line, LV_OBJ_FLAG_HIDDEN);
        }
        first = end + 1;
    }
    for (; used < sizeof(s_heart_trend_lines) / sizeof(*s_heart_trend_lines) && s_heart_trend_lines[used]; ++used) {
        lv_obj_add_flag(s_heart_trend_lines[used], LV_OBJ_FLAG_HIDDEN);
    }
}

static void draw_heart_trend(const movement_view_t *view)
{
    enum { left = 56, right = 207, top = 105, bottom = 202 };
    heading("胎心趋势", view->battery);
    LEFT(18, 62, 109, ACCENT, "估计 BPM");
    box(127, 69, 8, 8, 4, INK);
    LEFT(141, 62, 81, MUTED, "疑似胎动");
    unsigned count = view->heart_count;
    if (!count) {
        draw_heart_trend_lines(0);
        CENTER(18, 148, 204, MUTED, "暂无胎心记录");
        footer("中键胎心记录");
        return;
    }

    unsigned minimum = MOVEMENT_HEART_MAX_BPM, maximum = 0;
    for (unsigned i = 0; i < count; ++i) {
        unsigned bpm = view->heart_history[i].automatic_bpm;
        if (bpm) {
            minimum = bpm < minimum ? bpm : minimum;
            maximum = bpm > maximum ? bpm : maximum;
        }
    }
    box(16, 87, 208, 151, 9, SHEET);
    if (maximum) {
        // Round outward to keep both the highest and lowest sample inside the plot.
        unsigned low = (minimum - 1) / 10 * 10;
        unsigned high = (maximum + 10) / 10 * 10;
        int middle = top + (bottom - top + 1) / 2;
        box(left, top, right - left + 1, 1, 0, GRID);
        box(left, middle, right - left + 1, 1, 0, GRID);
        box(left, bottom, right - left + 1, 1, 0, GRID);
        RIGHT(19, top - 10, 31, MUTED, "%u", high);
        RIGHT(19, middle - 10, 31, MUTED, "%u", (high + low) / 2);
        RIGHT(19, bottom - 10, 31, MUTED, "%u", low);
        for (unsigned i = 0; i < count; ++i) {
            const movement_record_t *entry = &view->heart_history[count - 1 - i];
            if (!entry->automatic_bpm) {
                // Keep the minute's place on the x-axis and break the line at its missing value.
                s_heart_trend_points[i].y = -1;
                continue;
            }
            int x = count == 1 ? (left + right) / 2 : left + (right - left) * i / (count - 1);
            int y = bottom - (bottom - top) * (entry->automatic_bpm - low) / (high - low);
            s_heart_trend_points[i] = (lv_point_precise_t){x, y};
            int radius = entry->suspected_movement ? 4 : 2;
            box(x - radius, y - radius, 2 * radius + 1, 2 * radius + 1, radius + 1,
                entry->suspected_movement ? INK : ACCENT);
        }
        draw_heart_trend_lines(count);
    } else {
        draw_heart_trend_lines(0);
        CENTER(18, 146, 204, MUTED, "本页胎心记录均无效");
    }
    if (count > 1) {
        LEFT(left - 7, 212, 68, MUTED, "#%u", view->heart_total - view->heart_offset - count + 1);
        RIGHT(right - 62, 212, 68, MUTED, "#%u", view->heart_total - view->heart_offset);
    } else {
        CENTER(90, 212, 82, MUTED, "#%u", view->heart_total - view->heart_offset);
    }
    heart_history_footer(view, MOVEMENT_HEART_TREND_POINTS);
}

static void draw_wave_band(const movement_heart_waveform_t *waveform, bool low_band, int y,
                           bool waveform_changed)
{
    enum { left = 26, right = 214, plot_height = 50, point_count = MOVEMENT_HEART_WAVEFORM_POINTS };
    unsigned count = waveform->count;
    unsigned peak = 0;
    lv_point_precise_t *points = s_heart_wave_points[low_band];
    for (unsigned i = 0; i < count; ++i) {
        unsigned level = low_band ? waveform->points[i].low_band : waveform->points[i].heart_band;
        peak = level > peak ? level : peak;
    }

    int bottom = y + 82;
    box(16, y, 208, 93, 9, SHEET);
    LEFT(left, y + 4, 104, INK, "%s", low_band ? "低频波动" : "心音强度");
    RIGHT(132, y + 4, 82, MUTED, "峰值 %u", peak);
    box(left, bottom - plot_height / 2, right - left + 1, 1, 0, GRID);
    box(left, bottom, right - left + 1, 1, 0, GRID);

    lv_obj_t **line = &s_heart_wave_lines[low_band];
    bool redraw_line = waveform_changed || !*line;
    if (!*line) {
        *line = lv_line_create(s_background);
        plain(*line);
        lv_obj_set_pos(*line, left, bottom - plot_height);
        lv_obj_set_size(*line, right - left + 1, plot_height + 1);
        lv_obj_set_style_line_width(*line, 1, 0);
    }
    if (redraw_line) {
        unsigned scale = peak > 32 ? peak : 32;
        for (unsigned i = 0; i < count; ++i) {
            unsigned level = low_band ? waveform->points[i].low_band : waveform->points[i].heart_band;
            points[i].x = (right - left) * (point_count - count + i) / (point_count - 1);
            points[i].y = plot_height - plot_height * level / scale;
        }
        lv_line_set_points(*line, points, count);
    }
    lv_color_t color = lv_color_hex(low_band ? REFERENCE_LINE : ACCENT);
    if (!lv_color_eq(lv_obj_get_style_line_color(*line, LV_PART_MAIN), color)) {
        lv_obj_set_style_line_color(*line, color, 0);
    }
    lv_obj_remove_flag(*line, LV_OBJ_FLAG_HIDDEN);
}

static void draw_heart_waveform(const movement_view_t *view)
{
    static uint32_t last_revision;
    bool waveform_changed = view->heart_waveform_revision != last_revision;
    last_revision = view->heart_waveform_revision;
    heading("信号波形", view->battery);
    LEFT(18, 62, 90, ACCENT, "最近 %u 秒", MOVEMENT_HEART_WAVEFORM_SECONDS);
    if (view->heart_capturing && view->heart_diagnostics.stable_bpm) {
        RIGHT(112, 62, 110, INK, "%u BPM", (unsigned)view->heart_diagnostics.stable_bpm);
    } else {
        RIGHT(112, 62, 110, MUTED, "%s", heart_status(view));
    }
    if (!view->heart_waveform.count) {
        for (unsigned band = 0; band < 2; ++band) {
            if (s_heart_wave_lines[band]) {
                lv_obj_add_flag(s_heart_wave_lines[band], LV_OBJ_FLAG_HIDDEN);
            }
        }
        CENTER(18, 142, 204, MUTED, "暂无采样");
    } else {
        draw_wave_band(&view->heart_waveform, false, 85, waveform_changed);
        draw_wave_band(&view->heart_waveform, true, 181, waveform_changed);
        LEFT(26, 274, 57, MUTED, "-%u 秒", MOVEMENT_HEART_WAVEFORM_SECONDS);
        CENTER(84, 274, 72, MUTED, "-%u 秒", MOVEMENT_HEART_WAVEFORM_SECONDS / 2);
        RIGHT(158, 274, 56, MUTED, "0 秒");
    }
    CENTER(18, 298, 204, INK, "长按 OK 返回");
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

static void settings_save_row(int y, int height, bool selected)
{
    box(16, y, 208, height, 8, selected ? INK : SHEET);
    CENTER(18, y + (height - movement_font_16.line_height) / 2, 204, selected ? SHEET : MUTED, "保存设置");
}

static void settings_clear_row(int y, int height, bool selected)
{
    box(16, y, 208, height, 8, selected ? ROSE : SHEET);
    CENTER(18, y + (height - movement_font_16.line_height) / 2, 204, selected ? ACCENT : MUTED, "清空记录");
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
    enum { row_top = 68, row_step = 22, row_height = 21 };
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

    bool ready_to_save = editor->field == MOVEMENT_SETTING_SAVE;
    settings_save_row(row_top + row_step * MOVEMENT_SETTING_SAVE, row_height, ready_to_save);
    int clear_y = row_top + row_step * MOVEMENT_SETTING_CLEAR;
    bool ready_to_clear = editor->field == MOVEMENT_SETTING_CLEAR;
    settings_clear_row(clear_y, row_height, ready_to_clear);

    const char *hint = editor->editing ? "上下调整 中键确认" : "上下选择 中键进入";
    if (!view->store_ready) {
        hint = "清空未完成，请重启";
    } else if (editor->editing &&
               (editor->field == MOVEMENT_SETTING_HOURLY_REFERENCE ||
                editor->field == MOVEMENT_SETTING_DAILY_REFERENCE)) {
        hint = "上下±1 长按±10 中键确认";
    } else if (ready_to_clear) {
        hint = view->notice == MOVEMENT_NOTICE_CLEARED || view->notice == MOVEMENT_NOTICE_NO_RECORD
               ? status(view) : "上下选择 中键进入";
    } else if (ready_to_save) {
        hint = view->notice == MOVEMENT_NOTICE_SETTINGS_SAVE_FAILED ? "保存失败，按中键重试" : "上下选择 中键保存";
    }
    footer(hint);
}

static void draw_heart_settings(const movement_view_t *view)
{
    enum { row_height = 34 };
    const movement_settings_editor_t *editor = &view->setting_editor;
    bool rate_selected = editor->field == MOVEMENT_SETTING_HEART_ANALYSIS_RATE;
    bool threshold_selected = editor->field == MOVEMENT_SETTING_HEART_MOVEMENT_MIN_BPM;
    bool coverage_selected = editor->field == MOVEMENT_SETTING_HEART_MIN_COVERAGE;
    bool ready_to_save = editor->field == MOVEMENT_SETTING_HEART_SAVE;
    bool ready_to_clear = editor->field == MOVEMENT_SETTING_HEART_CLEAR;
    char rate[sizeof("255 次")], threshold[sizeof("255")], coverage[sizeof("255 秒")];
    snprintf(rate, sizeof(rate), "%u 次", (unsigned)view->settings.heart_analysis_rate);
    snprintf(threshold, sizeof(threshold), "%u", (unsigned)view->settings.heart_movement_min_bpm);
    snprintf(coverage, sizeof(coverage), "%u 秒", (unsigned)view->settings.heart_min_coverage_seconds);
    heading("胎心设置", view->battery);
    editable_value_row(74, row_height, "每秒分析次数", rate, rate_selected, rate_selected && editor->editing);
    editable_value_row(112, row_height, "胎动最低 BPM", view->settings.heart_movement_min_bpm ? threshold : "关闭",
                       threshold_selected, threshold_selected && editor->editing);
    editable_value_row(150, row_height, "可信节拍时长", coverage, coverage_selected, coverage_selected && editor->editing);
    settings_save_row(198, row_height, ready_to_save);
    settings_clear_row(236, row_height, ready_to_clear);

    const char *hint = "上下选择 中键进入";
    if (!view->store_ready) {
        hint = view->heart == MOVEMENT_HEART_CLEAR_FAILED ? "清空失败" : status(view);
    } else if (editor->editing) {
        hint = threshold_selected || coverage_selected ? "上下±1 长按±10 中键确认" : "上下调整 中键确认";
    } else if (ready_to_save) {
        hint = view->notice == MOVEMENT_NOTICE_SETTINGS_SAVE_FAILED ? "保存失败，按中键重试" : "上下选择 中键保存";
    } else if (ready_to_clear && view->notice == MOVEMENT_NOTICE_CLEARED) {
        hint = "已清空监测记录";
    }
    footer(hint);
}

static void draw_confirmation_choices(bool cancel_selected, const char *cancel, const char *confirm)
{
    box(16, 185, 208, 34, 8, cancel_selected ? INK : SHEET);
    CENTER(18, 192, 204, cancel_selected ? SHEET : INK, "%s", cancel);
    box(16, 226, 208, 34, 8, cancel_selected ? SHEET : ROSE);
    CENTER(18, 233, 204, cancel_selected ? MUTED : ACCENT, "%s", confirm);
    footer("上下选择 中键确认");
}

static void draw_heart_exit(const movement_view_t *view)
{
    heading("胎心监测", view->battery);
    box(16, 88, 208, 84, 10, ROSE);
    if (view->heart_exit == MOVEMENT_HEART_EXIT_CLEARING) {
        CENTER(18, 111, 204, ACCENT, "正在清空监测数据");
        return;
    }
    if (view->heart_exit == MOVEMENT_HEART_EXIT_FAILED) {
        CENTER(18, 101, 204, ACCENT, "清空失败");
        CENTER(18, 135, 204, MUTED, "监测已停止");
        footer("中键返回");
        return;
    }
    CENTER(18, 101, 204, INK, "退出将清空监测数据");
    CENTER(18, 135, 204, MUTED, "记录明细将保留");
    draw_confirmation_choices(view->heart_exit == MOVEMENT_HEART_EXIT_CANCEL, "继续监测", "清空并退出");
}

static void draw_clear_records(const movement_view_t *view)
{
    bool heart = view->page == MOVEMENT_HEART_CLEAR;
    heading("清空记录", view->battery);
    box(16, 88, 208, 84, 10, ROSE);
    if (view->clear == MOVEMENT_CLEAR_RUNNING) {
        if (heart) {
            CENTER(18, 111, 204, ACCENT, "正在清空监测数据");
        } else {
            CENTER(18, 111, 204, ACCENT, "正在清空 %u 次记录", view->clear_count);
        }
        return;
    }

    if (heart) {
        CENTER(18, 101, 204, INK, "清空胎心监测数据？");
        CENTER(18, 135, 204, ACCENT, "保留记录明细");
    } else {
        CENTER(18, 101, 204, INK, "清空全部 %u 次记录？", view->clear_count);
        CENTER(18, 135, 204, ACCENT, "删除后无法撤销");
    }
    draw_confirmation_choices(view->clear == MOVEMENT_CLEAR_CANCEL, "取消", "确认清空");
}

static void draw_clock(const movement_view_t *view)
{
    enum { row_height = 26 };
    static const char *const fields[] = {"年", "月", "日", "小时", "分钟", "秒"};
    const movement_clock_editor_t *editor = &view->clock_editor;
    const movement_date_t *date = &editor->date;
    int values[] = {date->year, date->month, date->day, date->hour, date->minute, date->second};
    int field_count = editor->show_seconds ? MOVEMENT_CONFIRM_TIME : MOVEMENT_SECONDS;
    int row_top = editor->show_seconds ? 65 : 86;
    int row_step = editor->show_seconds ? 28 : 30;
    heading(editor->show_seconds ? "修改时间" : "校准时间", view->battery);
    if (!view->store_ready) {
        CENTER(18, 142, 204, ACCENT, "存储异常，请重启");
        bottom_hint(298, NULL, MUTED);
        return;
    }
    if (view->record_saving) {
        CENTER(18, 142, 204, ACCENT, "保存中");
        return;
    }
    if (!editor->show_seconds) {
        LEFT(18, 58, 204, MUTED, "请对照当前本地时间");
    }
    for (int i = 0; i < field_count; ++i) {
        char value[12];
        snprintf(value, sizeof(value), "%02d", values[i]);
        bool selected = (int)editor->field == i;
        editable_value_row(row_top + row_step * i, row_height, fields[i], value,
                           selected, selected && editor->editing);
    }
    int save_y = row_top + row_step * field_count;
    bool ready_to_save = editor->field == MOVEMENT_CONFIRM_TIME;
    box(16, save_y, 208, row_height, 8, ready_to_save ? INK : SHEET);
    CENTER(18, save_y + 3, 204, ready_to_save ? SHEET : MUTED, "%s",
           editor->show_seconds ? "保存修改" : "保存时间");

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
    movement_date_t date = movement_date_decode(view->selected_record.stamp);
    box(16, 93, 208, 120, 12, ROSE);
    CENTER(18, 104, 204, ACCENT, "删除最近记录？");
    CENTER(18, 137, 204, INK, "%04d-%02d-%02d", date.year, date.month, date.day);
    CENTER(18, 162, 204, INK, "%02d:%02d:%02d", date.hour, date.minute, date.second);
    if (view->selected_record.automatic_bpm) {
        CENTER(18, 186, 204, ACCENT, "自动估计 %u BPM", (unsigned)view->selected_record.automatic_bpm);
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
        s_hour_reference_plot = NULL;
        memset(s_heart_trend_lines, 0, sizeof(s_heart_trend_lines));
        memset(s_heart_wave_lines, 0, sizeof(s_heart_wave_lines));
        s_last_page = view->page;
    }
    s_box_count = s_label_count = 0;
    switch (view->page) {
    case MOVEMENT_HOME: draw_home(view); break;
    case MOVEMENT_WEEK: draw_week(view); break;
    case MOVEMENT_HOURS_VIEW:
    case MOVEMENT_TODAY: draw_distribution(view); break;
    case MOVEMENT_TIMES: draw_times(view); break;
    case MOVEMENT_RECORD_ACTIONS:
    case MOVEMENT_RECORD_DELETE: draw_record_options(view); break;
    case MOVEMENT_MENU: draw_menu(view); break;
    case MOVEMENT_SETTINGS: draw_settings(view); break;
    case MOVEMENT_CLEAR_RECORDS:
    case MOVEMENT_HEART_CLEAR: draw_clear_records(view); break;
    case MOVEMENT_CLOCK:
    case MOVEMENT_RECORD_TIME: draw_clock(view); break;
    case MOVEMENT_UNDO: draw_undo(view); break;
    case MOVEMENT_BACKUP: draw_backup(view); break;
    case MOVEMENT_HEART_GUIDE: draw_heart_guide(view); break;
    case MOVEMENT_HEART_CHECK: draw_heart_check(view); break;
    case MOVEMENT_HEART_SETTINGS: draw_heart_settings(view); break;
    case MOVEMENT_HEART_EXIT: draw_heart_exit(view); break;
    case MOVEMENT_HEART_HISTORY:
    case MOVEMENT_HEART_REVIEW: draw_heart_history(view); break;
    case MOVEMENT_HEART_TREND: draw_heart_trend(view); break;
    case MOVEMENT_HEART_WAVEFORM: draw_heart_waveform(view); break;
    }
    for (unsigned i = s_box_count; i < sizeof(s_boxes) / sizeof(*s_boxes) && s_boxes[i]; ++i) {
        lv_obj_add_flag(s_boxes[i], LV_OBJ_FLAG_HIDDEN);
    }
    for (unsigned i = s_label_count; i < sizeof(s_labels) / sizeof(*s_labels) && s_labels[i]; ++i) {
        lv_obj_add_flag(s_labels[i], LV_OBJ_FLAG_HIDDEN);
    }
}
