package com.king.enhanced;

import static android.view.KeyEvent.*;

import java.util.HashMap;
import java.util.Map;

/** Перевод аппаратных клавиш TitanKey в Android-коды для штатного драйвера SDL. */
final class TitanKeyboard {
    interface Output {
        void send(int code, boolean down);
        void textMode(boolean enabled);
        void togglePointer();
        void help();
    }

    // В порядке цифр на клавиатуре, начиная с нуля.
    private static final String NUMBERS = "QWERSDFXCV";
    private static final int[] NONE = {};
    private final Output output;
    private final Map<Integer, int[]> held = new HashMap<>();
    private final Map<Integer, Integer> users = new HashMap<>();
    private boolean text;

    TitanKeyboard(Output output) {
        this.output = output;
    }

    static int[] translate(int key, boolean shift, boolean alt) {
        if (key == KEYCODE_SHIFT_LEFT || key == KEYCODE_SHIFT_RIGHT ||
                key == KEYCODE_ALT_LEFT || key == KEYCODE_ALT_RIGHT) return NONE;
        if (key < KEYCODE_A || key > KEYCODE_Z) return null;
        int digit = NUMBERS.indexOf('A' + key - KEYCODE_A);
        if (alt && digit >= 0) return new int[]{KEYCODE_0 + digit};
        if (shift && digit >= 0) return new int[]{digit == 0 ? KEYCODE_F10 : KEYCODE_F1 + digit - 1};
        if (shift) {
            switch (key) {
                case KEYCODE_I: return new int[]{KEYCODE_MOVE_HOME};
                case KEYCODE_K: return new int[]{KEYCODE_MOVE_END};
                case KEYCODE_J: return new int[]{KEYCODE_FORWARD_DEL};
                case KEYCODE_L: return new int[]{KEYCODE_PAGE_DOWN};
                case KEYCODE_T: return new int[]{KEYCODE_F11};
                case KEYCODE_Y: return new int[]{KEYCODE_F12};
            }
        }
        if (alt && key == KEYCODE_J) return new int[]{KEYCODE_NUMPAD_ADD};
        if (alt && key == KEYCODE_U) return new int[]{KEYCODE_NUMPAD_SUBTRACT};
        switch (key) {
            case KEYCODE_A: return new int[]{KEYCODE_DPAD_LEFT};
            case KEYCODE_D: return new int[]{KEYCODE_DPAD_RIGHT};
            case KEYCODE_W:
            case KEYCODE_I: return new int[]{KEYCODE_DPAD_UP};
            case KEYCODE_S:
            case KEYCODE_K: return new int[]{KEYCODE_DPAD_DOWN};
            case KEYCODE_C:
            case KEYCODE_J: return new int[]{KEYCODE_CTRL_LEFT};
            case KEYCODE_O: return new int[]{KEYCODE_CTRL_LEFT, KEYCODE_DPAD_UP};
            case KEYCODE_U: return new int[]{KEYCODE_CTRL_LEFT, KEYCODE_DPAD_DOWN};
            case KEYCODE_E: return new int[]{KEYCODE_A};
            case KEYCODE_Q: return new int[]{KEYCODE_TAB};
            case KEYCODE_F: return new int[]{KEYCODE_NUMPAD_SUBTRACT};
            case KEYCODE_G: return new int[]{KEYCODE_NUMPAD_ADD};
            case KEYCODE_N: return new int[]{KEYCODE_W};
            case KEYCODE_R: return new int[]{KEYCODE_DEL};
            case KEYCODE_Y: return new int[]{KEYCODE_BREAK};
            default: return new int[]{key};
        }
    }

    // Запоминаем результат при нажатии. Модификатор может быть отпущен раньше
    // буквы. Газ и полный газ могут одновременно удерживать одну стрелку.
    boolean handle(int key, boolean down, boolean repeat, boolean shift, boolean alt) {
        if (!down) {
            int[] codes = held.remove(key);
            if (codes == null) return false;
            for (int i = codes.length - 1; i >= 0; --i) {
                int code = codes[i];
                int count = users.get(code) - 1;
                if (count == 0) {
                    users.remove(code);
                    output.send(code, false);
                } else users.put(code, count);
            }
            return true;
        }
        if (held.containsKey(key)) return true;
        shift |= held.containsKey(KEYCODE_SHIFT_LEFT) || held.containsKey(KEYCODE_SHIFT_RIGHT);
        alt |= held.containsKey(KEYCODE_ALT_LEFT) || held.containsKey(KEYCODE_ALT_RIGHT);
        if (shift && key == KEYCODE_SPACE) {
            if (!repeat) {
                reset();
                held.put(key, NONE);
                text = !text;
                output.textMode(text);
            }
            return true;
        }
        if (text) return false;
        if (shift && key == KEYCODE_M) {
            if (!repeat) {
                reset();
                held.put(key, NONE);
                output.togglePointer();
            }
            return true;
        }
        if (shift && key == KEYCODE_ENTER) {
            if (!repeat) {
                held.put(key, NONE);
                output.help();
            }
            return true;
        }
        int[] codes = translate(key, shift, alt);
        if (codes == null) return false;
        if (!repeat) {
            held.put(key, codes);
            for (int code : codes) {
                int count = users.getOrDefault(code, 0);
                users.put(code, count + 1);
                if (count == 0) output.send(code, true);
            }
        }
        return true;
    }

    void reset() {
        for (int code : users.keySet()) output.send(code, false);
        users.clear();
        held.clear();
    }
}
