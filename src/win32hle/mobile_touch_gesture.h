#ifndef MOBILE_TOUCH_GESTURE_H
#define MOBILE_TOUCH_GESTURE_H

#include <stdint.h>

/*
 * Touch input model for the iPad port (no on-screen mouse buttons):
 *
 *  - Tap (lift without moving): left click at the tapped point.
 *  - Drag (move past a small slop before holding): hover the mouse pointer.
 *    Releasing does not click, so a building placement ghost can be dragged
 *    to a spot, inspected (green/red), and then confirmed with a tap.
 *  - Long press (hold still ~350ms) and release: right click.
 *  - Long press then drag: rubber-band box selection (left button drag).
 *  - Two fingers dragging: pan the battlefield; no clicks are emitted.
 */

typedef enum {
    MOBILE_TOUCH_MOUSE_MOVE,
    MOBILE_TOUCH_LEFT_DOWN,
    MOBILE_TOUCH_LEFT_UP,
    MOBILE_TOUCH_RIGHT_DOWN,
    MOBILE_TOUCH_RIGHT_UP,
    MOBILE_TOUCH_PAN_BEGIN,
    MOBILE_TOUCH_PAN_END
} MobileTouchGestureEventType;

typedef struct {
    MobileTouchGestureEventType type;
    int x;
    int y;
    int update_cursor;
} MobileTouchGestureEvent;

typedef struct {
    int count;
    MobileTouchGestureEvent events[8];
} MobileTouchGestureOutput;

typedef struct {
    int primary_active;
    int secondary_active;
    int pan_active;
    int two_finger_panned;
    int moved;
    int long_press_armed;
    int score_tap;
    int sidebar_button;
    int box_select_active;
    int swallow_active;
    int64_t swallow_finger;
    int64_t primary_finger;
    int64_t secondary_finger;
    int start_x;
    int start_y;
    int last_x;
    int last_y;
    int secondary_last_x;
    int secondary_last_y;
    uint32_t down_tick;
    uint32_t sidebar_down_ms;
} MobileTouchGesture;

static inline int MobileTouchGesture_Abs(int value) {
    return value < 0 ? -value : value;
}

static inline int MobileTouchGesture_MovedPastSlop(MobileTouchGesture const *touch, int x, int y) {
    static const int drag_slop = 14;
    return MobileTouchGesture_Abs(x - touch->start_x) > drag_slop ||
           MobileTouchGesture_Abs(y - touch->start_y) > drag_slop;
}

static inline void MobileTouchGesture_ClearOutput(MobileTouchGestureOutput *out) {
    if (out) out->count = 0;
}

static inline void MobileTouchGesture_Add(
    MobileTouchGestureOutput *out,
    MobileTouchGestureEventType type,
    int x,
    int y,
    int update_cursor)
{
    if (!out || out->count >= (int)(sizeof(out->events) / sizeof(out->events[0]))) return;
    out->events[out->count].type = type;
    out->events[out->count].x = x;
    out->events[out->count].y = y;
    out->events[out->count].update_cursor = update_cursor;
    out->count++;
}

static inline void MobileTouchGesture_ResetState(MobileTouchGesture *touch) {
    touch->primary_active = 0;
    touch->score_tap = 0;
    touch->sidebar_button = 0;
    touch->secondary_active = 0;
    touch->pan_active = 0;
    touch->two_finger_panned = 0;
    touch->moved = 0;
    touch->long_press_armed = 0;
    touch->box_select_active = 0;
    touch->swallow_active = 0;
    touch->swallow_finger = -1;
    touch->primary_finger = -1;
    touch->secondary_finger = -1;
    touch->start_x = 0;
    touch->start_y = 0;
    touch->last_x = 0;
    touch->last_y = 0;
    touch->secondary_last_x = 0;
    touch->secondary_last_y = 0;
    touch->down_tick = 0;
}

static inline void MobileTouchGesture_Init(MobileTouchGesture *touch) {
    if (touch) MobileTouchGesture_ResetState(touch);
}

static inline void MobileTouchGesture_CancelTap(MobileTouchGesture *touch) {
    if (touch) {
        touch->moved = 1;
        touch->long_press_armed = 0;
    }
}

/* Repair/sell toolbar taps should survive a camera fling and a small
 * finger drift. Keep the original target so drift cannot select Sell. */
static inline void MobileTouchGesture_TargetToolbar(MobileTouchGesture *touch,
        int battle, int width, int coasting) {
    if (!touch->primary_active || touch->pan_active) return;
    touch->sidebar_button = battle && width>=640 && touch->start_x>=width-168 &&
        touch->start_x<width && touch->start_y>=160;
    if (coasting && !touch->sidebar_button) MobileTouchGesture_CancelTap(touch);
}

static inline void MobileTouchGesture_NotifyPan(MobileTouchGesture *touch) {
    (void)touch;
}

static inline void MobileTouchGesture_NotifyPanMotion(MobileTouchGesture *touch, int64_t finger, int x, int y) {
    (void)touch; (void)finger; (void)x; (void)y;
}

static inline void MobileTouchGesture_Begin(
    MobileTouchGesture *touch,
    int64_t finger,
    int x,
    int y,
    uint32_t tick,
    MobileTouchGestureOutput *out)
{
    MobileTouchGesture_ClearOutput(out);
    if (!touch) return;

    /* After a pan ends, ignore everything until the last pan finger lifts. */
    if (touch->swallow_active) return;

    /* A second finger turns the gesture into a camera pan unless a box
     * selection is already being dragged. */
    if (touch->primary_active) {
        if (!touch->box_select_active && !touch->pan_active) {
            touch->pan_active = 1;
            touch->two_finger_panned = 1;
            touch->secondary_active = 1;
            touch->secondary_finger = finger;
            touch->secondary_last_x = x;
            touch->secondary_last_y = y;
            touch->moved = 1;
            touch->long_press_armed = 0;
            MobileTouchGesture_Add(out, MOBILE_TOUCH_PAN_BEGIN, 0, 0, 0);
        }
        return;
    }

    touch->primary_active = 1;
    touch->primary_finger = finger;
    touch->start_x = x;
    touch->start_y = y;
    touch->last_x = x;
    touch->last_y = y;
    touch->down_tick = tick;
    touch->sidebar_down_ms = tick;
    touch->score_tap = 0;
    touch->sidebar_button = 0;
    touch->moved = 0;
    touch->long_press_armed = 0;
    touch->box_select_active = 0;
    touch->secondary_active = 0;
    touch->pan_active = 0;
    touch->two_finger_panned = 0;

    /* Hover the pointer to the touched point immediately. */
    MobileTouchGesture_Add(out, MOBILE_TOUCH_MOUSE_MOVE, x, y, 0);
}

static inline void MobileTouchGesture_Move(
    MobileTouchGesture *touch,
    int64_t finger,
    int x,
    int y,
    MobileTouchGestureOutput *out)
{
    MobileTouchGesture_ClearOutput(out);
    if (!touch) return;

    if (touch->pan_active) {
        if (finger == touch->primary_finger) {
            touch->last_x = x;
            touch->last_y = y;
        } else if (finger == touch->secondary_finger) {
            touch->secondary_last_x = x;
            touch->secondary_last_y = y;
        }
        return;
    }

    if (!touch->primary_active || finger != touch->primary_finger) return;

    if (touch->box_select_active) {
        touch->last_x = x;
        touch->last_y = y;
        MobileTouchGesture_Add(out, MOBILE_TOUCH_MOUSE_MOVE, x, y, 0);
        return;
    }

    if (!touch->moved) {
        if (!MobileTouchGesture_MovedPastSlop(touch, x, y)) {
            return;   /* still a tap; ignore finger jitter */
        }
        touch->moved = 1;
        if (touch->long_press_armed && !touch->sidebar_button) {
            /* Long press then drag: start a rubber-band selection at the
             * original touch-down point. */
            touch->box_select_active = 1;
            MobileTouchGesture_Add(out, MOBILE_TOUCH_MOUSE_MOVE, touch->start_x, touch->start_y, 0);
            MobileTouchGesture_Add(out, MOBILE_TOUCH_LEFT_DOWN, touch->start_x, touch->start_y, 0);
            touch->last_x = x;
            touch->last_y = y;
            MobileTouchGesture_Add(out, MOBILE_TOUCH_MOUSE_MOVE, x, y, 0);
            return;
        }
        touch->long_press_armed = 0;
    }

    /* Dragging before the long-press arms: hover only. */
    touch->last_x = x;
    touch->last_y = y;
    MobileTouchGesture_Add(out, MOBILE_TOUCH_MOUSE_MOVE, x, y, 0);
}

enum { MOBILE_HOLD_MS = 350 };

static inline void MobileTouchGesture_Update(
    MobileTouchGesture *touch,
    uint32_t tick,
    MobileTouchGestureOutput *out)
{


    MobileTouchGesture_ClearOutput(out);
    if (!touch) return;
    if (!touch->primary_active || touch->pan_active || touch->box_select_active) return;
    /* Repair, sell and tab controls are toggles. Only production
     * icons below them need a held tap to cancel a queue item. */
    if (touch->sidebar_button && touch->start_y < 228) return;
    if (touch->score_tap || touch->moved || touch->long_press_armed) return;
    if ((uint32_t)(tick - touch->down_tick) < MOBILE_HOLD_MS) return;

    /* Arm long press; release without moving gives a right click, moving
     * starts box selection. */
    touch->long_press_armed = 1;
}

static inline int MobileTouchGesture_IsTapEnd(
    MobileTouchGesture const *touch,
    int64_t finger,
    int x,
    int y)
{
    (void)x; (void)y;
    return touch && touch->primary_active && finger == touch->primary_finger &&
           !touch->pan_active && !touch->box_select_active && !touch->moved &&
           !touch->long_press_armed;
}

static inline void MobileTouchGesture_End(
    MobileTouchGesture *touch,
    int64_t finger,
    int x,
    int y,
    MobileTouchGestureOutput *out)
{
    MobileTouchGesture_ClearOutput(out);
    if (!touch) return;

    if (touch->swallow_active) {
        if (finger == touch->swallow_finger) {
            touch->swallow_active = 0;
            touch->swallow_finger = -1;
        }
        return;
    }

    if (touch->pan_active) {
        if (finger != touch->primary_finger && finger != touch->secondary_finger) return;
        int64_t other = finger == touch->primary_finger ? touch->secondary_finger : touch->primary_finger;
        MobileTouchGesture_Add(out, MOBILE_TOUCH_PAN_END, 0, 0, 0);
        MobileTouchGesture_ResetState(touch);
        if (other >= 0) {
            touch->swallow_active = 1;
            touch->swallow_finger = other;
        }
        return;
    }

    if (finger != touch->primary_finger) return;

    if (touch->box_select_active) {
        touch->last_x = x;
        touch->last_y = y;
        MobileTouchGesture_Add(out, MOBILE_TOUCH_LEFT_UP, x, y, 0);
        MobileTouchGesture_ResetState(touch);
        return;
    }

    if (!touch->moved && (touch->sidebar_button || touch->score_tap)) {
        if (MobileTouchGesture_MovedPastSlop(touch,x,y)) touch->moved=1;
        else { x=touch->start_x; y=touch->start_y; }
    }
    if (!touch->moved) {
        if (touch->long_press_armed) {
            touch->last_x = x;
            touch->last_y = y;
            MobileTouchGesture_Add(out, MOBILE_TOUCH_MOUSE_MOVE, x, y, 0);
            MobileTouchGesture_Add(out, MOBILE_TOUCH_RIGHT_DOWN, x, y, 0);
            MobileTouchGesture_Add(out, MOBILE_TOUCH_RIGHT_UP, x, y, 0);
        } else {
            touch->last_x = x;
            touch->last_y = y;
            MobileTouchGesture_Add(out, MOBILE_TOUCH_MOUSE_MOVE, x, y, 0);
            MobileTouchGesture_Add(out, MOBILE_TOUCH_LEFT_DOWN, x, y, 0);
            MobileTouchGesture_Add(out, MOBILE_TOUCH_LEFT_UP, x, y, 0);
        }
    }
    /* Drag hover: lifting the finger does not click. */
    MobileTouchGesture_ResetState(touch);
}

/* SDL may deliver down and up in one frame. Use event time for sidebar taps. */
static inline void MobileTouchGesture_EndAt(MobileTouchGesture *touch,
        int64_t finger, int x, int y, uint32_t event_ms, MobileTouchGestureOutput *out) {
    if (touch && touch->sidebar_button && touch->primary_active &&
        touch->primary_finger == finger && !touch->pan_active && !touch->moved) {
        touch->long_press_armed = touch->start_y >= 228 &&
            (uint32_t)(event_ms - touch->sidebar_down_ms) >= MOBILE_HOLD_MS;
    }
    MobileTouchGesture_End(touch, finger, x, y, out);
}

static inline int MobileTouchGesture_IsPanFinger(const MobileTouchGesture *touch, int64_t finger) {
    return touch && touch->pan_active &&
           (finger == touch->primary_finger || finger == touch->secondary_finger);
}

#endif
