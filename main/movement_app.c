#include "movement_idle.h"
#include "movement_log.h"
#include "movement_store.h"
#include "movement_ui.h"

#include <stdatomic.h>
#include <stdio.h>

#include "bsp_battery.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "bsp_pins.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "lvgl.h"

#define SECOND_US INT64_C(1000000)
#define BRIGHT_PERCENT 65
#define DIM_PERCENT 12

_Static_assert(BSP_BTN_COUNT <= 32, "Movement idle state stores buttons as bits");

typedef struct {
    bsp_btn_t button;
    movement_key_event_t event;
    int64_t received_at;
} key_input_t;

typedef struct {
    bsp_btn_t button;
    bool held;
    int64_t received_at;
} key_action_t;

static const char *const TAG = "movement";
static QueueHandle_t s_input;
static atomic_bool s_input_lost;
static movement_log_t s_log;
static movement_view_t s_view = {.battery = -1};
static uint32_t s_clock_seed, s_clock_start;
static int64_t s_clock_started_at, s_notice_until;
static int s_week_end, s_week_first, s_week_latest;
static bool s_clock_from_menu;

static void on_button(bsp_btn_t button, bsp_btn_ev_t event, void *context)
{
    (void)context;
    key_input_t input = {.button = button, .received_at = esp_timer_get_time()};
    switch (event) {
    case BSP_BTN_PRESS: input.event = MOVEMENT_KEY_PRESS; break;
    case BSP_BTN_LONG: input.event = MOVEMENT_KEY_LONG; break;
    case BSP_BTN_RELEASE: input.event = MOVEMENT_KEY_RELEASE; break;
    default: return;
    }
    if (xQueueSend(s_input, &input, 0) != pdTRUE) {
        atomic_store(&s_input_lost, true);
    }
}

static void notice(movement_notice_t message)
{
    s_view.notice = message;
    s_notice_until = esp_timer_get_time() + 3 * SECOND_US;
}

static bool store_result(esp_err_t error)
{
    if (error == ESP_OK) {
        return true;
    }
    // An interrupted NVS operation can have committed on Flash despite an error.
    // Reopen from Flash at the next startup before accepting another mutation.
    s_view.store_ready = false;
    ESP_LOGE(TAG, "Local storage unavailable: %s", esp_err_to_name(error));
    return false;
}

static bool clock_at(int64_t at, uint32_t *stamp)
{
    if (!s_view.clock_ready || at < s_clock_started_at) {
        return false;
    }
    uint64_t current = s_clock_start + (uint64_t)(at - s_clock_started_at) / SECOND_US;
    if (current > UINT32_MAX || !movement_stamp_valid(current)) {
        s_view.clock_ready = false;
        return false;
    }
    *stamp = (uint32_t)current;
    return true;
}

static void open_clock(bool from_menu, int64_t at)
{
    uint32_t seed = s_clock_seed;
    clock_at(at, &seed);
    s_view.edit_date = movement_date_decode(seed);
    s_view.edit_date.second = 0;
    s_view.edit_field = MOVEMENT_YEAR;
    s_clock_from_menu = from_menu;
    s_view.page = MOVEMENT_CLOCK;
}

static void confirm_clock(int64_t at)
{
    uint32_t stamp;
    if (movement_date_encode(s_view.edit_date, &stamp) &&
        store_result(movement_store_set_clock(stamp))) {
        s_clock_seed = s_clock_start = stamp;
        s_clock_started_at = at;
        s_view.clock_ready = true;
        notice(MOVEMENT_NOTICE_CLOCK_SET);
    }
    s_view.page = MOVEMENT_HOME;
}

static int calculate_week_latest(int64_t at)
{
    uint32_t current;
    int today = clock_at(at, &current) ? (int)(current / MOVEMENT_DAY) : -1;
    int earliest, latest;
    if (movement_date_bounds(&s_log, &earliest, &latest)) {
        s_week_first = earliest;
        return latest > today ? latest : today;
    }
    s_week_first = today;
    return today;
}

static void change_recorded_day(int direction)
{
    int next;
    if (movement_adjacent_day(&s_log, s_view.selected_day, direction, &next)) {
        s_view.selected_day = next;
    }
}

static void home_action(key_action_t key)
{
    uint32_t stamp;
    if (key.button == BSP_BTN_UP) {
        s_week_latest = calculate_week_latest(key.received_at);
        s_week_end = s_week_latest;
        s_view.page = MOVEMENT_WEEK;
    } else if (key.button == BSP_BTN_DOWN) {
        int first, last;
        s_view.selected_day = movement_date_bounds(&s_log, &first, &last) ? last : -1;
        s_view.page = MOVEMENT_HISTORY;
    } else if (key.held) {
        s_view.menu_undo = false;
        s_view.page = MOVEMENT_MENU;
    } else if (s_view.store_ready) {
        if (!clock_at(key.received_at, &stamp)) {
            open_clock(false, key.received_at);
        } else if (store_result(movement_store_append(&s_log, stamp))) {
            notice(MOVEMENT_NOTICE_SAVED);
        }
    }
}

static void clock_action(key_action_t key)
{
    if (key.button == BSP_BTN_OK) {
        if (key.held) {
            s_view.page = s_clock_from_menu ? MOVEMENT_MENU : MOVEMENT_HOME;
        } else if (s_view.edit_field == MOVEMENT_CONFIRM_TIME) {
            confirm_clock(key.received_at);
        } else {
            ++s_view.edit_field;
        }
        return;
    }
    if (s_view.edit_field == MOVEMENT_CONFIRM_TIME) {
        if (key.button == BSP_BTN_UP) {
            s_view.edit_field = MOVEMENT_YEAR;
        }
        return;
    }
    bool fast = key.held && (s_view.edit_field == MOVEMENT_YEAR ||
                            s_view.edit_field == MOVEMENT_MINUTES);
    int step = fast ? 5 : 1;
    movement_date_adjust(&s_view.edit_date, s_view.edit_field,
                         key.button == BSP_BTN_UP ? step : -step);
}

static void handle_action(key_action_t key)
{
    if (s_view.page == MOVEMENT_HOME) {
        home_action(key);
        return;
    }
    if (s_view.page == MOVEMENT_CLOCK) {
        clock_action(key);
        return;
    }
    if (key.button == BSP_BTN_OK && key.held) {
        if (s_view.page == MOVEMENT_TIMES) {
            s_view.page = MOVEMENT_HISTORY;
        } else if (s_view.page == MOVEMENT_UNDO) {
            s_view.page = MOVEMENT_MENU;
        } else {
            s_view.page = MOVEMENT_HOME;
        }
        return;
    }

    switch (s_view.page) {
    case MOVEMENT_WEEK:
        if (key.button == BSP_BTN_OK && s_week_end >= 0) {
            s_view.selected_day = s_week_end;
            s_view.page = MOVEMENT_HOURS_VIEW;
        } else if (key.button == BSP_BTN_UP && s_week_end - MOVEMENT_WEEK_DAYS + 1 > s_week_first) {
            s_week_end -= MOVEMENT_WEEK_DAYS;
        } else if (key.button == BSP_BTN_DOWN && s_week_end < s_week_latest) {
            s_week_end += MOVEMENT_WEEK_DAYS;
        }
        break;
    case MOVEMENT_HOURS_VIEW:
        if (key.button == BSP_BTN_OK) {
            s_view.page = MOVEMENT_WEEK;
        } else {
            change_recorded_day(key.button == BSP_BTN_UP ? -1 : 1);
        }
        break;
    case MOVEMENT_HISTORY:
        if (key.button == BSP_BTN_OK && s_view.selected_day >= 0) {
            s_view.history_offset = 0;
            s_view.page = MOVEMENT_TIMES;
        } else if (key.button != BSP_BTN_OK) {
            change_recorded_day(key.button == BSP_BTN_UP ? -1 : 1);
        }
        break;
    case MOVEMENT_TIMES:
        if (key.button == BSP_BTN_UP && s_view.history_offset >= MOVEMENT_HISTORY_ROWS) {
            s_view.history_offset -= MOVEMENT_HISTORY_ROWS;
        } else if (key.button == BSP_BTN_DOWN &&
                   s_view.history_offset + MOVEMENT_HISTORY_ROWS < s_view.day.total) {
            s_view.history_offset += MOVEMENT_HISTORY_ROWS;
        }
        break;
    case MOVEMENT_MENU:
        if (key.button != BSP_BTN_OK) {
            s_view.menu_undo = !s_view.menu_undo;
        } else if (s_view.store_ready) {
            if (!s_view.menu_undo) {
                open_clock(true, key.received_at);
            } else if (s_log.count) {
                s_view.page = MOVEMENT_UNDO;
            } else {
                notice(MOVEMENT_NOTICE_NO_RECORD);
            }
        }
        break;
    case MOVEMENT_UNDO:
        if (key.button == BSP_BTN_OK && s_view.store_ready) {
            if (store_result(movement_store_undo(&s_log))) {
                notice(MOVEMENT_NOTICE_UNDONE);
            }
            s_view.page = MOVEMENT_HOME;
        }
        break;
    case MOVEMENT_HOME:
    case MOVEMENT_CLOCK:
        break;
    }
}

static bool refresh_view(int64_t now, bool redraw, bool waking)
{
    s_view.has_latest = movement_log_latest(&s_log, &s_view.latest);
    switch (s_view.page) {
    case MOVEMENT_HOME: {
        bool was_set = s_view.clock_ready;
        uint32_t previous_minute = s_view.now / 60;
        movement_home_stats_t previous = s_view.home;
        if (clock_at(now, &s_view.now)) {
            s_view.home = movement_home_stats(&s_log, s_view.now);
        }
        if (!redraw && was_set == s_view.clock_ready && previous_minute == s_view.now / 60 &&
            previous.today == s_view.home.today && previous.yesterday == s_view.home.yesterday &&
            previous.recent_hour == s_view.home.recent_hour) {
            return true;
        }
        break;
    }
    case MOVEMENT_WEEK:
        s_view.selected_day = s_week_end;
        s_view.week = movement_week_stats(&s_log, s_week_end);
        break;
    case MOVEMENT_TIMES:
        s_view.history_count = movement_history(&s_log, s_view.selected_day, s_view.history_offset,
                                               s_view.history);
        // The date summary also supplies pagination bounds.
        /* fall through */
    case MOVEMENT_HOURS_VIEW:
    case MOVEMENT_HISTORY:
        s_view.day = movement_day_stats(&s_log, s_view.selected_day);
        break;
    default:
        break;
    }
    if (!bsp_lvgl_lock(50)) {
        return false;
    }
    movement_ui_draw(&s_view);
    if (waking) {
        // Paint current data before turning the backlight on.
        lv_obj_invalidate(lv_screen_active());
        lv_refr_now(NULL);
    }
    bsp_lvgl_unlock();
    return true;
}

static void load_storage(void)
{
    movement_date_t build_date = {.year = MOVEMENT_FIRST_YEAR, .month = 1, .day = 1};
    if (sscanf(MOVEMENT_BUILD_DATE, "%d-%d-%d", &build_date.year, &build_date.month,
               &build_date.day) == 3) {
        movement_date_encode(build_date, &s_clock_seed);
    }
    s_view.store_ready = store_result(movement_store_open(&s_log));
    if (!s_view.store_ready) {
        return;
    }
    uint32_t saved;
    uint32_t last;
    if (movement_store_get_clock(&saved) == ESP_OK) {
        s_clock_seed = saved;
    }
    if (movement_log_latest(&s_log, &last) && last > s_clock_seed) {
        s_clock_seed = last;
    }
}

void app_main(void)
{
    // Hold the APB at its normal rate so LCD backlight PWM and board buses keep their timing.
    esp_pm_config_t power = {
        .max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
        .min_freq_mhz = 80,
        .light_sleep_enable = false,
    };
    esp_err_t power_error = esp_pm_configure(&power);
    if (power_error != ESP_OK) {
        ESP_LOGW(TAG, "CPU frequency scaling unavailable: %s", esp_err_to_name(power_error));
    }
    if (bsp_display_init() != ESP_OK || !bsp_lvgl_init() || !bsp_lvgl_lock(1000)) {
        ESP_LOGE(TAG, "Display initialization failed");
        return;
    }
    movement_ui_init();
    bsp_lvgl_unlock();

    load_storage();
    s_input = xQueueCreate(32, sizeof(key_input_t));
    s_view.buttons_ready = s_input && bsp_button_init(on_button, NULL) == ESP_OK;
    if (!s_view.buttons_ready) {
        ESP_LOGE(TAG, "Button initialization failed");
    }

    bsp_display_backlight(BRIGHT_PERCENT);
    refresh_view(esp_timer_get_time(), true, false);
    bool battery_ready = bsp_battery_init() == ESP_OK;
    ESP_LOGI(TAG, "Offline movement assistant ready, heap free=%u, largest=%u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));

    movement_idle_t idle = {.last_input_us = esp_timer_get_time()};
    int64_t next_battery_sample = 0;
    int64_t rendered_second = -1;
    bool dirty = true;
    bool waking = false;
    for (;;) {
        movement_screen_t previous = idle.screen;
        TickType_t wait = previous == MOVEMENT_SCREEN_OFF ? portMAX_DELAY : pdMS_TO_TICKS(150);
        key_input_t input;
        bool received = false;
        if (s_input) {
            received = xQueueReceive(s_input, &input, wait) == pdTRUE;
        } else {
            vTaskDelay(wait);
        }
        if (atomic_exchange(&s_input_lost, false)) {
            xQueueReset(s_input);
            idle = (movement_idle_t){.last_input_us = esp_timer_get_time()};
            notice(MOVEMENT_NOTICE_INPUT_LOST);
            dirty = true;
        } else if (received) {
            movement_key_action_t action = movement_idle_key(&idle, input.button, input.event,
                                                             input.received_at);
            if (action != MOVEMENT_KEY_NONE) {
                key_action_t key = {input.button, action == MOVEMENT_KEY_LONG_ACTION, input.received_at};
                handle_action(key);
                dirty = true;
            }
        }
        int64_t now = esp_timer_get_time();
        if (s_view.buttons_ready) {
            movement_idle_update(&idle, now);
        }
        if (idle.screen == MOVEMENT_SCREEN_OFF) {
            if (previous != MOVEMENT_SCREEN_OFF) {
                bsp_display_backlight(0);
                esp_err_t error = bsp_lvgl_set_standby(true);
                if (error != ESP_OK) {
                    ESP_LOGW(TAG, "LCD standby unavailable: %s", esp_err_to_name(error));
                }
            }
            // In standby the application waits for input, without UI or I2C polling.
            continue;
        }
        if (previous == MOVEMENT_SCREEN_OFF) {
            waking = true;
            dirty = true;
            next_battery_sample = 0;
        }
        if (waking) {
            if (bsp_lvgl_set_standby(false) != ESP_OK) {
                continue;
            }
            now = esp_timer_get_time();
        } else if (idle.screen != previous) {
            bsp_display_backlight(idle.screen == MOVEMENT_SCREEN_DIM ? DIM_PERCENT : BRIGHT_PERCENT);
        }
        if (battery_ready && now >= next_battery_sample) {
            int battery = bsp_battery_soc();
            dirty |= battery != s_view.battery;
            s_view.battery = battery;
            next_battery_sample = now + 30 * SECOND_US;
        }
        if (s_view.notice != MOVEMENT_NOTICE_NONE && now >= s_notice_until) {
            s_view.notice = MOVEMENT_NOTICE_NONE;
            dirty = true;
        }
        int64_t second = now / SECOND_US;
        bool clock_tick = s_view.page == MOVEMENT_HOME && s_view.clock_ready &&
                          second != rendered_second;
        if (dirty || clock_tick) {
            dirty = !refresh_view(now, dirty, waking);
            if (!dirty) {
                rendered_second = second;
            }
        }
        if (waking && !dirty) {
            bsp_display_backlight(BRIGHT_PERCENT);
            waking = false;
        }
    }
}
