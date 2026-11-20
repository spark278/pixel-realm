package px.engine;

import org.libsdl.app.SDLActivity;

// The Android entry point of every game on the engine. SDL is linked statically into the game's own
// library (lib<game>.so, made by engine_add_game), so that is the only library to load; its name comes
// from the build (app/build.gradle, resValue "native_library"). SDL then calls the game's main().
public class GameActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] {getString(R.string.native_library)};
    }

    // Command line for tests and benchmarks, split at spaces (no quoting):
    //   adb shell am start -n <package>/px.engine.GameActivity --es args "--bench 5"
    @Override
    protected String[] getArguments() {
        String args = getIntent() != null ? getIntent().getStringExtra("args") : null;
        if (args == null || args.trim().isEmpty()) return new String[0];
        return args.trim().split("\\s+");
    }
}
