package com.king.enhanced;

import static android.view.KeyEvent.*;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

// Host JVM. Only inlined key constants are needed from android.jar.
public final class TitanKeyboardTest implements TitanKeyboard.Output {
    private final List<Integer> sent = new ArrayList<>();
    private final TitanKeyboard keyboard = new TitanKeyboard(this);
    private boolean text;
    private int dialogs;
    private boolean pointer;

    public void send(int code, boolean down) { sent.add(down ? code : -code); }
    public void textMode(boolean enabled) { text = enabled; }
    public void help() { ++dialogs; }
    public void togglePointer() { pointer = !pointer; }

    private static void check(boolean ok) {
        if (!ok) throw new AssertionError();
    }

    private static void binding(char key, int modifier, int... keys) {
        int[] actual = TitanKeyboard.translate(KEYCODE_A + key - 'A',
                modifier == KEYCODE_SHIFT_LEFT, modifier == KEYCODE_ALT_RIGHT);
        if (!Arrays.equals(actual, keys)) throw new AssertionError(key + " -> " + Arrays.toString(actual));
    }

    private void expect(Integer... events) {
        if (!sent.equals(Arrays.asList(events))) throw new AssertionError(sent.toString());
        sent.clear();
    }

    private void key(int code) {
        check(keyboard.handle(Math.abs(code), code > 0, false, false, false));
    }

    private void test() {
        // All 43 non-empty bindings from InputDeviceRecord, including the
        // two unchanged keys (Space and Backspace) handled directly by SDL.
        binding('W', 0, KEYCODE_DPAD_UP);
        binding('I', 0, KEYCODE_DPAD_UP);
        binding('K', 0, KEYCODE_DPAD_DOWN);
        binding('A', 0, KEYCODE_DPAD_LEFT);
        binding('D', 0, KEYCODE_DPAD_RIGHT);
        binding('S', 0, KEYCODE_DPAD_DOWN);
        binding('J', 0, KEYCODE_CTRL_LEFT);
        binding('C', 0, KEYCODE_CTRL_LEFT);
        binding('E', 0, KEYCODE_A);
        binding('N', 0, KEYCODE_W);
        binding('R', 0, KEYCODE_DEL);
        binding('Q', 0, KEYCODE_TAB);
        binding('G', 0, KEYCODE_NUMPAD_ADD);
        binding('F', 0, KEYCODE_NUMPAD_SUBTRACT);
        binding('Y', 0, KEYCODE_BREAK);
        binding('O', 0, KEYCODE_CTRL_LEFT, KEYCODE_DPAD_UP);
        binding('U', 0, KEYCODE_CTRL_LEFT, KEYCODE_DPAD_DOWN);
        for (char c : "ZXVHBLMTP".toCharArray()) binding(c, 0, KEYCODE_A + c - 'A');
        for (int i = 0; i < 10; ++i) {
            char key = "WERSDFXCVQ".charAt(i);
            binding(key, KEYCODE_SHIFT_LEFT, KEYCODE_F1 + i);
            binding(key, KEYCODE_ALT_RIGHT, KEYCODE_0 + (i + 1) % 10);
        }
        binding('I', KEYCODE_SHIFT_LEFT, KEYCODE_MOVE_HOME);
        binding('J', KEYCODE_SHIFT_LEFT, KEYCODE_FORWARD_DEL);
        binding('K', KEYCODE_SHIFT_LEFT, KEYCODE_MOVE_END);
        binding('L', KEYCODE_SHIFT_LEFT, KEYCODE_PAGE_DOWN);
        binding('T', KEYCODE_SHIFT_LEFT, KEYCODE_F11);
        binding('Y', KEYCODE_SHIFT_LEFT, KEYCODE_F12);
        binding('J', KEYCODE_ALT_RIGHT, KEYCODE_NUMPAD_ADD);
        binding('U', KEYCODE_ALT_RIGHT, KEYCODE_NUMPAD_SUBTRACT);
        for (int code : new int[]{KEYCODE_SPACE, KEYCODE_DEL, KEYCODE_ENTER, KEYCODE_BACK,
                KEYCODE_VOLUME_UP, KEYCODE_APP_SWITCH}) {
            check(!keyboard.handle(code, true, false, false, false));
        }

        key(KEYCODE_SHIFT_LEFT);
        key(KEYCODE_C);
        key(-KEYCODE_SHIFT_LEFT);
        check(keyboard.handle(KEYCODE_C, true, true, false, false));
        key(-KEYCODE_C);
        expect(KEYCODE_F8, -KEYCODE_F8);
        key(KEYCODE_I);
        key(KEYCODE_O);
        key(-KEYCODE_I);
        key(-KEYCODE_O);
        expect(KEYCODE_DPAD_UP, KEYCODE_CTRL_LEFT, -KEYCODE_DPAD_UP, -KEYCODE_CTRL_LEFT);
        key(KEYCODE_A);
        keyboard.reset();
        expect(KEYCODE_DPAD_LEFT, -KEYCODE_DPAD_LEFT);
        check(keyboard.handle(KEYCODE_ENTER, true, false, true, false));
        check(dialogs == 1);
        keyboard.reset();
        key(KEYCODE_I);
        check(keyboard.handle(KEYCODE_M, true, false, true, false));
        check(pointer);
        expect(KEYCODE_DPAD_UP, -KEYCODE_DPAD_UP);
        key(-KEYCODE_M);
        check(keyboard.handle(KEYCODE_SPACE, true, false, true, false));
        key(-KEYCODE_SPACE);
        check(text && !keyboard.handle(KEYCODE_W, true, false, false, false));
        check(keyboard.handle(KEYCODE_SPACE, true, false, true, false));
        check(!text);
        expect();
    }

    public static void main(String[] args) {
        new TitanKeyboardTest().test();
        System.out.println("TitanKeyboard OK");
    }
}
