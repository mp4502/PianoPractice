#include "pomodoro.h"

void pomo_init(pomo_t *p)
{
    *p = (pomo_t){
        .view = {
            .phase = POMO_IDLE,
            .focus_min = POMO_DEFAULT_FOCUS,
            .break_min = POMO_DEFAULT_BREAK,
            .remaining_sec = POMO_DEFAULT_FOCUS * 60u,
            .running = false,
        },
    };
}

void pomo_adjust_focus(pomo_t *p, int delta_min)
{
    if (p->view.phase != POMO_IDLE) return;
    int next = (int)p->view.focus_min + delta_min;
    if (next < POMO_MIN_FOCUS) next = POMO_MIN_FOCUS;
    if (next > POMO_MAX_FOCUS) next = POMO_MAX_FOCUS;
    p->view.focus_min = (uint16_t)next;
    p->view.remaining_sec = (uint32_t)p->view.focus_min * 60u;
}

void pomo_toggle(pomo_t *p, uint32_t now_ms)
{
    if (p->view.phase == POMO_IDLE) {
        p->view.phase = POMO_FOCUS;
        p->view.remaining_sec = (uint32_t)p->view.focus_min * 60u;
        p->view.running = true;
        p->last_ms = now_ms;
        p->frac_ms = 0;
    } else if (p->view.running) {
        p->view.running = false;
    } else {
        p->view.running = true;
        p->last_ms = now_ms;
        p->frac_ms = 0;
    }
}

void pomo_stop(pomo_t *p)
{
    p->view.phase = POMO_IDLE;
    p->view.running = false;
    p->view.remaining_sec = (uint32_t)p->view.focus_min * 60u;
    p->frac_ms = 0;
}

unsigned pomo_tick(pomo_t *p, uint32_t now_ms, practice_log_t *log)
{
    if (!p->view.running || p->view.phase == POMO_IDLE) return POMO_EVT_NONE;
    uint32_t delta = now_ms - p->last_ms;
    p->last_ms = now_ms;
    // Cap large monotonic jumps (e.g. debugger/suspend) to 5 seconds per tick.
    if (delta > 5000u) delta = 5000u;
    p->frac_ms += delta;
    uint32_t secs = p->frac_ms / 1000u;
    if (!secs) return POMO_EVT_NONE;
    p->frac_ms %= 1000u;

    unsigned events = POMO_EVT_NONE;
    uint32_t prev_min = (p->view.remaining_sec + 59u) / 60u;
    uint32_t step = secs < p->view.remaining_sec ? secs : p->view.remaining_sec;
    p->view.remaining_sec -= step;

    if (p->view.phase == POMO_FOCUS && log) {
        if (practice_log_add_seconds(log, step)) {
            events |= POMO_EVT_LOG_DIRTY | POMO_EVT_DISPLAY;
        }
    }

    uint32_t next_min = (p->view.remaining_sec + 59u) / 60u;
    if (next_min != prev_min) events |= POMO_EVT_DISPLAY;

    if (p->view.remaining_sec == 0) {
        events |= POMO_EVT_DISPLAY;
        if (p->view.phase == POMO_FOCUS) {
            if (log) {
                practice_log_add_pomodoro(log);
                events |= POMO_EVT_LOG_DIRTY;
            }
            p->view.phase = POMO_BREAK;
            p->view.remaining_sec = (uint32_t)p->view.break_min * 60u;
            p->view.running = true;
            events |= POMO_EVT_FOCUS_DONE;
        } else {
            p->view.phase = POMO_IDLE;
            p->view.remaining_sec = (uint32_t)p->view.focus_min * 60u;
            p->view.running = false;
            events |= POMO_EVT_BREAK_DONE;
        }
    }
    return events;
}
