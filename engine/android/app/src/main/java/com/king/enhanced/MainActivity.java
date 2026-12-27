package com.king.enhanced;

import java.io.File;

import org.libsdl.app.SDLActivity;

public class MainActivity extends SDLActivity {
    // Только каталоги приложения. Не передаём игре произвольные аргументы из Intent.
    @Override
    protected String[] getArguments() {
        File dir = getExternalFilesDir(null);
        if (dir == null) return new String[0];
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
