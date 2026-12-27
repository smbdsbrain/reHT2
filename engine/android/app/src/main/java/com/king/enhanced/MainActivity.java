package com.king.enhanced;

import android.app.AlertDialog;
import android.os.Build;
import android.os.Bundle;
import android.system.ErrnoException;
import android.system.Os;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.WindowManager;
import android.widget.Toast;

import java.io.File;

import org.libsdl.app.SDLActivity;

public class MainActivity extends SDLActivity implements TitanKeyboard.Output {
    private TitanKeyboard keyboard;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        if ("Unihertz".equalsIgnoreCase(Build.MANUFACTURER) && "Titan 2".equalsIgnoreCase(Build.MODEL)) {
            // Задать умолчания до создания объектов настроек в libmain.so.
            try {
                Os.setenv("REHT2_TITAN2", "1", true);
            } catch (ErrnoException e) {
                throw new IllegalStateException(e);
            }
            keyboard = new TitanKeyboard(this);
        }
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if (keyboard != null) Toast.makeText(this, R.string.titan_hint, Toast.LENGTH_LONG).show();
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (keyboard != null && !mBrokenLibraries && event.getAction() != KeyEvent.ACTION_MULTIPLE) {
            InputDevice device = event.getDevice();
            // Внешние клавиатуры и геймпады проходят через SDL без изменений.
            if ((event.getDeviceId() == -1 || (device != null && "TitanKey".equals(device.getName())))
                    && keyboard.handle(event.getKeyCode(), event.getAction() == KeyEvent.ACTION_DOWN,
                            event.getRepeatCount() != 0, event.isShiftPressed(), event.isAltPressed())) {
                return true;
            }
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        if (!hasFocus && keyboard != null) keyboard.reset();
        super.onWindowFocusChanged(hasFocus);
    }

    @Override
    protected void onPause() {
        if (keyboard != null) keyboard.reset();
        super.onPause();
    }

    @Override
    public void send(int code, boolean down) {
        if (down) onNativeKeyDown(code);
        else onNativeKeyUp(code);
    }

    @Override
    public void textMode(boolean enabled) {
        Toast.makeText(this, enabled ? R.string.titan_text : R.string.titan_hint, Toast.LENGTH_SHORT).show();
    }

    @Override
    public void help() {
        new AlertDialog.Builder(this).setTitle(R.string.titan_title).setMessage(R.string.titan_controls)
                .setPositiveButton(android.R.string.ok, null).show();
    }

    // Только каталоги приложения. Не передаём игре произвольные аргументы из Intent.
    @Override
    protected String[] getArguments() {
        File dir = getFilesDir();
        return new String[] {
            "--sets", new File(dir, "sets").getAbsolutePath(),
            "--set-settings", new File(dir, "active.cfg").getAbsolutePath(),
            "--profile", new File(getFilesDir(), "profiles").getAbsolutePath()
        };
    }

    // SDL3 вшит статически в libmain.so
    @Override
    protected String[] getLibraries() {
        return new String[] {"main"};
    }
}
