package com.king.enhanced;

import android.app.AlertDialog;
import android.content.pm.ActivityInfo;
import android.hardware.input.InputManager;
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

public class MainActivity extends SDLActivity implements TitanKeyboard.Output, InputManager.InputDeviceListener {
    private static final boolean TITAN = "Unihertz".equalsIgnoreCase(Build.MANUFACTURER)
            && "Titan 2".equalsIgnoreCase(Build.MODEL);
    private TitanKeyboard keyboard;
    private TitanPointer pointer;
    private InputManager devices;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        // SDL запрашивает размеры экрана уже на первой поверхности.
        setRequestedOrientation(TITAN ? ActivityInfo.SCREEN_ORIENTATION_PORTRAIT
                : ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
        // Задать умолчания до создания объектов настроек в libmain.so.
        try {
            if (TITAN) Os.setenv("REHT2_TITAN2", "1", true);
            boolean touch = getPackageManager().hasSystemFeature(android.content.pm.PackageManager.FEATURE_TOUCHSCREEN);
            Os.setenv("REHT2_NO_TOUCH", touch ? "0" : "1", true);
        } catch (ErrnoException e) {
            throw new IllegalStateException(e);
        }
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if (!mBrokenLibraries) {
            devices = (InputManager) getSystemService(INPUT_SERVICE);
            devices.registerInputDeviceListener(this, null);
        }
    }

    // Список SDL обновляет сам игровой поток. В частности, не ждём
    // следующего периодического опроса после отключения с нажатым газом.
    private static native void inputDevicesChanged();
    @Override public void onInputDeviceAdded(int id) { inputDevicesChanged(); }
    @Override public void onInputDeviceRemoved(int id) { inputDevicesChanged(); }
    @Override public void onInputDeviceChanged(int id) { }

    @Override
    protected void onDestroy() {
        if (devices != null) devices.unregisterInputDeviceListener(this);
        super.onDestroy();
    }

    // Загрузка профиля и выбор раскладки происходят в потоке SDL.
    public void setTitanLayout(boolean enabled) {
        runOnUiThread(() -> {
            if (enabled == (keyboard != null)) return;
            resetControls();
            keyboard = enabled ? new TitanKeyboard(this) : null;
            if (enabled) Toast.makeText(this, R.string.titan_hint, Toast.LENGTH_LONG).show();
        });
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (keyboard != null && !mBrokenLibraries && event.getAction() != KeyEvent.ACTION_MULTIPLE) {
            InputDevice device = event.getDevice();
            // На Titan внешняя клавиатура остаётся обычной. На других
            // телефонах компактную раскладку можно явно выбрать для QWERTY.
            if (event.getDeviceId() == -1 || (device != null && !device.supportsSource(InputDevice.SOURCE_GAMEPAD) &&
                    (TITAN ? "TitanKey".equals(device.getName())
                           : device.getKeyboardType() == InputDevice.KEYBOARD_TYPE_ALPHABETIC))) {
                boolean down = event.getAction() == KeyEvent.ACTION_DOWN;
                if (pointer != null && pointer.handle(event.getKeyCode(), down)) return true;
                if (keyboard.handle(event.getKeyCode(), down, event.getRepeatCount() != 0,
                        event.isShiftPressed(), event.isAltPressed())) return true;
            }
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        if (!hasFocus) resetControls();
        super.onWindowFocusChanged(hasFocus);
    }

    @Override
    protected void onPause() {
        resetControls();
        super.onPause();
    }

    @Override
    public void send(int code, boolean down) {
        if (down) onNativeKeyDown(code);
        else onNativeKeyUp(code);
    }

    @Override
    public void textMode(boolean enabled) {
        stopPointer();
        Toast.makeText(this, enabled ? R.string.titan_text : R.string.titan_hint, Toast.LENGTH_SHORT).show();
    }

    private void stopPointer() {
        if (pointer != null) pointer.stop();
        pointer = null;
    }

    private void resetControls() {
        stopPointer();
        if (keyboard != null) keyboard.reset();
    }

    @Override
    public void togglePointer() {
        if (pointer != null) stopPointer();
        else if (mSurface != null) pointer = new TitanPointer(mSurface);
        Toast.makeText(this, pointer != null ? R.string.titan_pointer : R.string.titan_hint,
                Toast.LENGTH_SHORT).show();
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
