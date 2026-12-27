package com.king.enhanced;

import android.os.SystemClock;
import android.view.MotionEvent;
import android.view.View;

import static android.view.KeyEvent.*;
import static org.libsdl.app.SDLActivity.onNativeMouse;

/** Указатель меню. Координаты в пикселях поверхности SDL, включая поля кадра. */
final class TitanPointer implements Runnable {
    private final View surface;
    private float x, y;
    private int directions, buttons;
    private long last;

    TitanPointer(View surface) {
        this.surface = surface;
        x = surface.getWidth() * 0.5f;
        y = surface.getHeight() * 0.5f;
        move(0);
    }

    boolean handle(int key, boolean down) {
        int direction;
        switch (key) {
            case KEYCODE_W: direction = 1; break;
            case KEYCODE_S: direction = 2; break;
            case KEYCODE_A: direction = 4; break;
            case KEYCODE_D: direction = 8; break;
            case KEYCODE_ENTER:
            case KEYCODE_DEL:
                int button = key == KEYCODE_ENTER ? MotionEvent.BUTTON_PRIMARY : MotionEvent.BUTTON_SECONDARY;
                if (down != ((buttons & button) != 0)) {
                    buttons ^= button;
                    onNativeMouse(buttons, down ? MotionEvent.ACTION_DOWN : MotionEvent.ACTION_UP, x, y, false);
                }
                return true;
            default: return false;
        }
        boolean moving = directions != 0;
        directions = down ? directions | direction : directions & ~direction;
        if (!moving && directions != 0) {
            last = SystemClock.uptimeMillis();
            move(0.007f);
            surface.postOnAnimation(this);
        } else if (directions == 0) surface.removeCallbacks(this);
        return true;
    }

    private void move(float fraction) {
        float distance = fraction * Math.min(surface.getWidth(), surface.getHeight());
        int dx = (directions >> 3 & 1) - (directions >> 2 & 1);
        int dy = (directions >> 1 & 1) - (directions & 1);
        x = Math.max(0, Math.min(surface.getWidth() - 1, x + dx * distance));
        y = Math.max(0, Math.min(surface.getHeight() - 1, y + dy * distance));
        onNativeMouse(buttons, MotionEvent.ACTION_MOVE, x, y, false);
    }

    @Override
    public void run() {
        if (directions == 0) return;
        long now = SystemClock.uptimeMillis();
        move(Math.min(50, now - last) * 0.00055f);
        last = now;
        surface.postOnAnimation(this);
    }

    void stop() {
        surface.removeCallbacks(this);
        directions = 0;
        handle(KEYCODE_ENTER, false);
        handle(KEYCODE_DEL, false);
    }
}
