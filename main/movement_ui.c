#include "movement_ui.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "lvgl.h"

LV_FONT_DECLARE(movement_font_16);
LV_FONT_DECLARE(movement_font_24);

#define INK 0x382334
#define MUTED 0x715664
#define ACCENT 0xA23858
#define ROSE 0xF8E1E4
#define PAPER 0xFFF6F1
#define SHEET 0xFFFDFC
#define GRID 0xEBD5D9

static lv_obj_t *s_background;
static lv_obj_t *s_foreground;
static lv_obj_t *s_boxes[28];
static lv_obj_t *s_labels[24];
static unsigned s_box_count, s_label_count;
static movement_page_t s_last_page = (movement_page_t)-1;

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

static void heading(const char *title, int battery)
{
    box(18, 22, 20, 3, 1, ACCENT);
    label(18, 30, 204, LV_TEXT_ALIGN_LEFT, &movement_font_24, INK, "%s", title);
    if (battery >= 0) {
        RIGHT(168, 23, 54, MUTED, "%d%%", battery);
    }
}

static void footer(const char *first, const char *second)
{
    box(18, 268, 204, 1, 0, GRID);
    CENTER(18, 275, 204, INK, "%s", first);
    if (second) {
        CENTER(18, 296, 204, MUTED, "%s", second);
    }
}

static void action(const char *title, bool enabled)
{
    box(16, 250, 208, 36, 9, enabled ? INK : GRID);
    CENTER(18, 257, 204, enabled ? SHEET : MUTED, "%s", title);
}

static void date_line(int day)
{
    movement_date_t date = movement_date_decode((uint32_t)day * MOVEMENT_DAY);
    LEFT(18, 59, 204, MUTED, "%04d-%02d-%02d", date.year, date.month, date.day);
}

static void count_text(int x, int y, unsigned value, bool available)
{
    label(x, y, 130, LV_TEXT_ALIGN_LEFT, &lv_font_montserrat_48, INK,
          available ? "%u" : "-", value);
    LEFT(x + 141, y + 24, 46, MUTED, "次");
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
    case MOVEMENT_NOTICE_NONE: return NULL;
    }
    return NULL;
}

static void draw_home(const movement_view_t *view)
{
    heading("胎动助手", view->battery);
    if (view->clock_ready) {
        movement_date_t date = movement_date_decode(view->now);
        LEFT(18, 59, 204, MUTED, "%04d-%02d-%02d  %02d:%02d",
             date.year, date.month, date.day, date.hour, date.minute);
    } else {
        LEFT(18, 59, 204, ACCENT, "设备时间待确认");
    }
    box(16, 85, 208, 105, 12, ROSE);
    LEFT(28, 93, 184, ACCENT, "今日记录");
    count_text(28, 110, view->home.today, view->clock_ready && view->store_ready);
    const char *notice = status(view);
    if (notice) {
        LEFT(28, 164, 184, ACCENT, "%s", notice);
    } else if (view->has_latest) {
        movement_date_t latest = movement_date_decode(view->latest);
        LEFT(28, 164, 184, MUTED, "最近 %02d-%02d %02d:%02d:%02d",
             latest.month, latest.day, latest.hour, latest.minute, latest.second);
    } else {
        LEFT(28, 164, 184, MUTED, "仅存在本机");
    }

    box(16, 199, 100, 43, 8, SHEET);
    box(124, 199, 100, 43, 8, SHEET);
    LEFT(24, 199, 88, MUTED, "近60分钟");
    LEFT(132, 199, 88, MUTED, "昨日");
    if (view->clock_ready && view->store_ready) {
        LEFT(24, 219, 88, INK, "%u 次", view->home.recent_hour);
        LEFT(132, 219, 88, INK, "%u 次", view->home.yesterday);
    } else {
        LEFT(24, 219, 88, INK, "-");
        LEFT(132, 219, 88, INK, "-");
    }
    action(view->clock_ready ? "中键记录  长按菜单" : "中键设置时间", view->store_ready);
    CENTER(18, 293, 204, MUTED, "上键趋势  下键历史");
}

static void draw_week(const movement_view_t *view)
{
    heading("七日趋势", view->battery);
    if (view->selected_day < 0) {
        LEFT(18, 59, 204, MUTED, "暂无记录");
        footer("长按中键返回", NULL);
        return;
    }
    int start = view->selected_day - MOVEMENT_WEEK_DAYS + 1;
    movement_date_t start_date = movement_date_decode(start < 0 ? 0 : (uint32_t)start * MOVEMENT_DAY);
    movement_date_t end = movement_date_decode((uint32_t)view->selected_day * MOVEMENT_DAY);
    LEFT(18, 59, 204, MUTED, "%04d  %02d/%02d - %02d/%02d",
         end.year, start_date.month, start_date.day, end.month, end.day);
    box(16, 86, 208, 55, 9, ROSE);
    LEFT(26, 90, 190, ACCENT, "合计 %u 次", view->week.total);
    unsigned mean_tenths = (view->week.total * 10 + MOVEMENT_WEEK_DAYS / 2) / MOVEMENT_WEEK_DAYS;
    LEFT(26, 113, 190, INK, "日均 %u.%u / 有记录 %u 天",
         mean_tenths / 10, mean_tenths % 10, view->week.recorded_days);

    unsigned peak = 0;
    for (int i = 0; i < MOVEMENT_WEEK_DAYS; ++i) {
        if (view->week.counts[i] > peak) {
            peak = view->week.counts[i];
        }
    }
    box(18, 230, 204, 1, 0, GRID);
    for (int i = 0; i < MOVEMENT_WEEK_DAYS; ++i) {
        int x = 18 + 29 * i;
        unsigned count = view->week.counts[i];
        int height = count > 0 ? 3 + (int)(count * 62 / peak) : 0;
        if (height) {
            box(x + 5, 230 - height, 19, height, 3, ACCENT);
        }
        label(x, 215 - height, 29, LV_TEXT_ALIGN_CENTER, &lv_font_montserrat_12,
              INK, start + i < 0 ? "-" : "%u", count);
        if (start + i >= 0) {
            movement_date_t date = movement_date_decode((uint32_t)(start + i) * MOVEMENT_DAY);
            label(x, 236, 29, LV_TEXT_ALIGN_CENTER, &lv_font_montserrat_12, MUTED, "%02d", date.day);
        }
    }
    footer("上旧下新  每次七天", "中键分布  长按返回");
}

static void first_and_last(const movement_day_stats_t *day, int first_y, int last_y)
{
    movement_date_t first = movement_date_decode(day->first);
    movement_date_t last = movement_date_decode(day->last);
    LEFT(26, first_y, 86, MUTED, "首次");
    RIGHT(92, first_y, 122, INK, "%02d:%02d:%02d", first.hour, first.minute, first.second);
    LEFT(26, last_y, 86, MUTED, "末次");
    RIGHT(92, last_y, 122, INK, "%02d:%02d:%02d", last.hour, last.minute, last.second);
}

static void draw_hours(const movement_view_t *view)
{
    heading("时段分布", view->battery);
    date_line(view->selected_day);
    if (!view->day.total) {
        LEFT(18, 106, 204, MUTED, "当天暂无记录");
        footer("上旧下新  跳至有记录日", "中键趋势  长按返回");
        return;
    }

    unsigned peak = 0;
    int peak_hour = 0;
    for (int hour = 0; hour < 24; ++hour) {
        if (view->day.hours[hour] > peak) {
            peak = view->day.hours[hour];
            peak_hour = hour;
        }
    }
    LEFT(18, 88, 204, INK, "当日 %u 次", view->day.total);
    LEFT(18, 111, 204, ACCENT, "峰值 %02d:00 / %u 次", peak_hour, peak);
    box(22, 189, 193, 1, 0, GRID);
    for (int hour = 0; hour < 24; ++hour) {
        unsigned count = view->day.hours[hour];
        if (count) {
            int height = 2 + (int)(count * 47 / peak);
            box(22 + hour * 8, 189 - height, 5, height, 1, hour == peak_hour ? ACCENT : 0xC9778C);
        }
    }
    for (int hour = 0; hour < 24; hour += 6) {
        label(16 + hour * 8, 195, 24, LV_TEXT_ALIGN_CENTER, &lv_font_montserrat_12, MUTED, "%02d", hour);
    }
    label(198, 195, 24, LV_TEXT_ALIGN_RIGHT, &lv_font_montserrat_12, MUTED, "23");
    box(16, 215, 208, 46, 8, SHEET);
    first_and_last(&view->day, 217, 237);
    footer("上旧下新  跳至有记录日", "中键趋势  长按返回");
}

static void draw_history(const movement_view_t *view)
{
    heading("历史记录", view->battery);
    if (!view->day.total) {
        LEFT(18, 59, 204, MUTED, "暂无记录");
        footer(view->store_ready ? "长按下键备份" : "存储异常，请重启", "长按中键返回");
        return;
    }
    date_line(view->selected_day);
    box(16, 86, 208, 104, 12, ROSE);
    LEFT(28, 94, 184, ACCENT, "当日记录");
    count_text(28, 117, view->day.total, true);
    box(16, 200, 208, 56, 8, SHEET);
    first_and_last(&view->day, 205, 230);
    footer("上旧下新  中键明细",
           view->store_ready ? "长按：下备份 / 中返回" : "长按中键返回");
}

static void draw_backup(const movement_view_t *view)
{
    heading("记录备份", view->battery);
    switch (view->backup) {
    case MOVEMENT_BACKUP_ONLINE: {
        box(16, 79, 208, 126, 10, ROSE);
        LEFT(27, 87, 186, MUTED, "热点名称");
        LEFT(27, 110, 186, INK, "%s", view->backup_network.ssid);
        LEFT(27, 141, 186, MUTED, "热点密码");
        LEFT(27, 164, 186, INK, "%s", view->backup_network.password);
        LEFT(18, 215, 204, MUTED, "浏览器打开");
        LEFT(18, 237, 204, INK, "http://" MOVEMENT_TRANSFER_HOST);
        box(18, 268, 204, 1, 0, GRID);
        if (view->backup_seconds) {
            CENTER(18, 275, 204, INK, "热点剩余 %u 秒", view->backup_seconds);
        } else {
            CENTER(18, 275, 204, INK, "正在结束传输");
        }
        CENTER(18, 296, 204, MUTED, "长按中键关闭");
        return;
    }
    case MOVEMENT_BACKUP_CONFIRM:
        box(16, 89, 208, 93, 10, ROSE);
        CENTER(18, 106, 204, INK, "可导入 %u 笔", view->backup_count);
        CENTER(18, 139, 204, MUTED, "保留已有记录");
        action("中键确认导入", true);
        CENTER(18, 296, 204, MUTED, "长按中键取消");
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
        CENTER(18, 108, 204, ACCENT, "备份操作失败");
        break;
    case MOVEMENT_BACKUP_CANCELLED:
        break;
    }
    footer("长按中键返回", NULL);
}

static void draw_times(const movement_view_t *view)
{
    heading("记录明细", view->battery);
    date_line(view->selected_day);
    for (unsigned i = 0; i < view->history_count; ++i) {
        int y = 83 + 27 * i;
        movement_date_t date = movement_date_decode(view->history[i]);
        box(16, y, 208, 25, 5, i % 2 == 0 ? SHEET : ROSE);
        LEFT(26, y + 2, 62, MUTED, "#%u", view->history_offset + i + 1);
        RIGHT(96, y + 2, 115, INK, "%02d:%02d:%02d", date.hour, date.minute, date.second);
    }
    CENTER(18, 246, 204, MUTED, "第 %u / %u 页",
           view->history_offset / MOVEMENT_HISTORY_ROWS + 1,
           (view->day.total + MOVEMENT_HISTORY_ROWS - 1) / MOVEMENT_HISTORY_ROWS);
    footer("上下键翻页", "长按中键返回");
}

static void draw_menu(const movement_view_t *view)
{
    heading("记录选项", view->battery);
    box(16, 91, 208, 54, 9, view->menu_undo ? SHEET : ROSE);
    box(16, 157, 208, 54, 9, view->menu_undo ? ROSE : SHEET);
    LEFT(30, 107, 172, view->menu_undo ? MUTED : ACCENT, "校准设备时间");
    LEFT(30, 173, 172, view->menu_undo ? ACCENT : MUTED, "撤销最近一笔");
    if (status(view)) {
        CENTER(18, 231, 204, ACCENT, "%s", status(view));
    }
    footer("上下键选择  中键进入", "长按中键返回");
}

static void draw_clock(const movement_view_t *view)
{
    static const char *const fields[] = {"年", "月", "日", "小时", "分钟"};
    int values[] = {view->edit_date.year, view->edit_date.month, view->edit_date.day,
                    view->edit_date.hour, view->edit_date.minute};
    heading("校准时间", view->battery);
    LEFT(18, 58, 204, MUTED, "请对照当前本地时间");
    for (unsigned i = 0; i < sizeof(values) / sizeof(*values); ++i) {
        int y = 86 + 30 * i;
        bool selected = (unsigned)view->edit_field == i;
        box(16, y, 208, 26, 6, selected ? ROSE : SHEET);
        LEFT(28, y + 2, 120, selected ? ACCENT : MUTED, "%s", fields[i]);
        RIGHT(148, y + 2, 62, INK, "%02d", values[i]);
    }
    if (view->edit_field == MOVEMENT_CONFIRM_TIME) {
        box(16, 238, 208, 27, 7, INK);
        CENTER(18, 240, 204, SHEET, "校对完成后按中键确认");
        footer("上键返回修改", "长按中键返回");
    } else {
        footer("上下键调整  中键下一项", "长按中键返回");
    }
}

static void draw_undo(const movement_view_t *view)
{
    heading("撤销记录", view->battery);
    movement_date_t date = movement_date_decode(view->latest);
    box(16, 93, 208, 105, 12, ROSE);
    CENTER(18, 104, 204, ACCENT, "删除最近记录？");
    CENTER(18, 137, 204, INK, "%04d-%02d-%02d", date.year, date.month, date.day);
    CENTER(18, 162, 204, INK, "%02d:%02d:%02d", date.hour, date.minute, date.second);
    action("中键确认撤销", view->store_ready);
    CENTER(18, 293, 204, MUTED, "长按中键取消");
}

void movement_ui_draw(const movement_view_t *view)
{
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
    case MOVEMENT_HOURS_VIEW: draw_hours(view); break;
    case MOVEMENT_HISTORY: draw_history(view); break;
    case MOVEMENT_TIMES: draw_times(view); break;
    case MOVEMENT_MENU: draw_menu(view); break;
    case MOVEMENT_CLOCK: draw_clock(view); break;
    case MOVEMENT_UNDO: draw_undo(view); break;
    case MOVEMENT_BACKUP: draw_backup(view); break;
    }
    for (unsigned i = s_box_count; i < sizeof(s_boxes) / sizeof(*s_boxes) && s_boxes[i]; ++i) {
        lv_obj_add_flag(s_boxes[i], LV_OBJ_FLAG_HIDDEN);
    }
    for (unsigned i = s_label_count; i < sizeof(s_labels) / sizeof(*s_labels) && s_labels[i]; ++i) {
        lv_obj_add_flag(s_labels[i], LV_OBJ_FLAG_HIDDEN);
    }
}
