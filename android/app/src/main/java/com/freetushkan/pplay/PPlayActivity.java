//
// pPlay on Android: SDL runs the native part (libpplay.so, SDL_main). Here: the paths it
// asks for (libcross2d AndroidIo), the bundled files (assets/romfs) extracted once per
// install, the access to all files asked. The data (settings, logs, progress) in
// <storage>/.pplay: kept when the app is removed, reachable without root; the app's own
// directory if no access.
//

package com.freetushkan.pplay;

import android.Manifest;
import android.app.AlertDialog;
import android.content.Intent;
import android.graphics.Rect;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.IntentFilter;
import android.os.Build;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.media.MediaMetadata;
import android.media.session.MediaSession;
import android.media.session.PlaybackState;
import android.database.Cursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.content.res.AssetManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Environment;
import android.provider.Settings;
import android.text.InputFilter;
import android.text.InputType;
import android.util.Log;
import android.util.DisplayMetrics;
import android.view.WindowManager;
import android.view.View;
import android.view.WindowInsets;
import android.view.KeyEvent;
import android.window.OnBackInvokedCallback;
import android.window.OnBackInvokedDispatcher;
import android.view.inputmethod.EditorInfo;
import android.widget.EditText;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.atomic.AtomicReference;

public class PPlayActivity extends SDLActivity {

    private static final String TAG = "pPlay";
    private static final String DATA_DIR = ".pplay";
    private static String dataPath = "";
    private static String fallbackPath = "";
    private static String romFsPath = "";
    private static PPlayActivity instance;
    // the access asked, the answer awaited (getDataPath waits for it)
    private static final Object accessLock = new Object();
    private static boolean asking = false;
    private static boolean leftForAccess = false;
    private static final long NATIVE_BACK_KEY_MS = 80;
    private final Handler backHandler = new Handler(Looper.getMainLooper());
    private final Runnable releaseNativeBack = () ->
            SDLActivity.onNativeKeyUp(KeyEvent.KEYCODE_BACK);
    private OnBackInvokedCallback systemBackCallback;

    @Override
    protected String[] getLibraries() {
        return new String[]{"SDL2", "pplay"};
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        File data = getExternalFilesDir(null);
        if (data == null) {
            data = getFilesDir();
        }
        fallbackPath = data.getAbsolutePath();
        File romfs = new File(getFilesDir(), "romfs");
        romFsPath = romfs.getAbsolutePath();
        extractRomFs(romfs);
        instance = this;
        // Hold native data-path initialization until storage access is resolved.
        setAsking(true);
        super.onCreate(savedInstanceState);
        if (Build.VERSION.SDK_INT >= 33) {
            systemBackCallback = this::sendBackToNative;
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                    OnBackInvokedDispatcher.PRIORITY_DEFAULT, systemBackCallback);
        }
        takeView(getIntent());
        askStorage();
        applyCutoutLayout();
    }

    private void sendBackToNative() {
        SDLActivity.onNativeKeyDown(KeyEvent.KEYCODE_BACK);
        backHandler.removeCallbacks(releaseNativeBack);
        backHandler.postDelayed(releaseNativeBack, NATIVE_BACK_KEY_MS);
    }

    // Older Android releases deliver the system button through this callback;
    // Android 13+ predictive gestures use the registered OnBackInvoked callback.
    @Override
    @SuppressWarnings("deprecation")
    public void onBackPressed() {
        sendBackToNative();
    }

    @Override
    protected void onDestroy() {
        if (Build.VERSION.SDK_INT >= 33 && systemBackCallback != null) {
            getOnBackInvokedDispatcher().unregisterOnBackInvokedCallback(systemBackCallback);
            systemBackCallback = null;
        }
        backHandler.removeCallbacks(releaseNativeBack);
        NotificationManager manager = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
        if (manager != null) {
            manager.cancel(MEDIA_NOTIFICATION);
        }
        super.onDestroy();
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        takeView(intent);
    }

    // VIEW intent: "<url>\n<name>"
    private static volatile String viewed = null;

    @SuppressWarnings("deprecation")
    private void takeView(Intent intent) {
        if (intent == null) return;
        final String action = intent.getAction();
        Uri uri = intent.getData();
        if (Intent.ACTION_SEND.equals(action)) {
            Uri stream = intent.getParcelableExtra(Intent.EXTRA_STREAM);
            if (stream != null) {
                uri = stream;
            } else {
                String text = intent.getStringExtra(Intent.EXTRA_TEXT);
                if (text == null || text.trim().isEmpty()) return;
                String name = intent.getStringExtra(Intent.EXTRA_SUBJECT);
                if (name == null || name.trim().isEmpty()) name = "Shared link";
                viewed = text.trim() + "\\n" + name;
                return;
            }
        } else if (!Intent.ACTION_VIEW.equals(action) || uri == null) {
            return;
        }
        if (uri == null) return;
        String name = uri.getLastPathSegment() != null ? uri.getLastPathSegment() : uri.toString();
        String url = uri.toString();
        if ("content".equals(uri.getScheme())) {
            try (Cursor c = getContentResolver().query(uri, new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null)) {
                if (c != null && c.moveToFirst() && c.getString(0) != null) {
                    name = c.getString(0);
                }
            } catch (Exception ignored) {
            }
            try {
                ParcelFileDescriptor fd = getContentResolver().openFileDescriptor(uri, "r");
                if (fd == null) {
                    return;
                }
                url = "fdclose://" + fd.detachFd();
            } catch (Exception e) {
                Log.e(TAG, "can't open " + uri, e);
                return;
            }
        } else if ("file".equals(uri.getScheme())) {
            url = uri.getPath();
        }
        if (intent.getStringExtra("title") != null) {
            name = intent.getStringExtra("title");
        }
        viewed = url + "\n" + name;
    }

    // media session; commands polled by the native side
    private static MediaSession session = null;
    private static final java.util.concurrent.ConcurrentLinkedQueue<String> commands =
            new java.util.concurrent.ConcurrentLinkedQueue<>();

    public static String takeMediaCommand() {
        return commands.poll();
    }

    public static void mediaState(final String title, final int state, final long position, final long duration) {
        final PPlayActivity activity = instance;
        if (activity == null) {
            return;
        }
        activity.runOnUiThread(() -> {
            if (session == null) {
                session = new MediaSession(activity, "pPlay");
                session.setSessionActivity(PendingIntent.getActivity(activity, 0,
                        new Intent(activity, PPlayActivity.class).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP),
                        PendingIntent.FLAG_IMMUTABLE));
                session.setCallback(new MediaSession.Callback() {
                    @Override public void onPlay() {
                        // in the background the native loop waits: the app brought back first
                        if (background) {
                            activity.startActivity(new Intent(activity, PPlayActivity.class)
                                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_REORDER_TO_FRONT));
                        }
                        commands.add("play");
                    }
                    @Override public void onPause() { commands.add("pause"); }
                    @Override public void onStop() {
                        commands.add("stop");
                        if (background) {
                            activity.endSession();
                        }
                    }
                    @Override public void onSeekTo(long ms) { commands.add("seek " + ms); }
                });
            }
            lastTitle = title;
            lastPosition = position;
            if (state == 0) {
                activity.endSession();
                return;
            }
            // audio focus makes this the active session (shared by Google TV with phones)
            if (state == 2) {
                activity.audioFocus(true);
            }
            session.setMetadata(new MediaMetadata.Builder()
                    .putString(MediaMetadata.METADATA_KEY_TITLE, title)
                    .putString(MediaMetadata.METADATA_KEY_DISPLAY_TITLE, title)
                    .putLong(MediaMetadata.METADATA_KEY_DURATION, duration).build());
            session.setPlaybackState(new PlaybackState.Builder()
                    .setActions(PlaybackState.ACTION_PLAY | PlaybackState.ACTION_PAUSE | PlaybackState.ACTION_PLAY_PAUSE
                            | PlaybackState.ACTION_STOP | PlaybackState.ACTION_SEEK_TO)
                    .setState(state == 2 ? PlaybackState.STATE_PLAYING : PlaybackState.STATE_PAUSED, position,
                            state == 2 ? 1.0f : 0.0f).build());
            session.setActive(true);
            activity.notifyMedia(title, state == 2);
        });
    }

    // the app in the background: paused there (platform.cpp), the native loop waiting
    private static volatile boolean background = false;
    private static String lastTitle = null;
    private static long lastPosition = 0;

    private void endSession() {
        if (session != null) {
            session.setActive(false);
        }
        audioFocus(false);
        notifyMedia(null, false);
    }

    // the state shown paused at once (the native side tells nothing until back)
    private void showPaused() {
        if (session == null || lastTitle == null || !session.isActive()) {
            return;
        }
        session.setPlaybackState(new PlaybackState.Builder()
                .setActions(PlaybackState.ACTION_PLAY | PlaybackState.ACTION_PLAY_PAUSE | PlaybackState.ACTION_STOP)
                .setState(PlaybackState.STATE_PAUSED, lastPosition, 0.0f).build());
        notifyMedia(lastTitle, false);
    }

    private Object focusRequest = null;
    private AudioManager.OnAudioFocusChangeListener focusListener = null;
    private boolean focused = false;

    private void audioFocus(boolean gain) {
        AudioManager audio = (AudioManager) getSystemService(Context.AUDIO_SERVICE);
        if (audio == null || gain == focused) {
            return;
        }
        if (focusListener == null) {
            focusListener = change -> {
                if (change == AudioManager.AUDIOFOCUS_LOSS || change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT) {
                    focused = change != AudioManager.AUDIOFOCUS_LOSS;
                    commands.add("pause");
                }
            };
        }
        AudioManager.OnAudioFocusChangeListener listener = focusListener;
        if (Build.VERSION.SDK_INT >= 26) {
            if (focusRequest == null) {
                focusRequest = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                        .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA)
                                .setContentType(AudioAttributes.CONTENT_TYPE_MOVIE).build())
                        .setOnAudioFocusChangeListener(listener).build();
            }
            if (gain) {
                focused = audio.requestAudioFocus((AudioFocusRequest) focusRequest) == AudioManager.AUDIOFOCUS_REQUEST_GRANTED;
            } else {
                audio.abandonAudioFocusRequest((AudioFocusRequest) focusRequest);
                focused = false;
            }
        } else if (gain) {
            focused = audio.requestAudioFocus(listener, AudioManager.STREAM_MUSIC, AudioManager.AUDIOFOCUS_GAIN)
                      == AudioManager.AUDIOFOCUS_REQUEST_GRANTED;
        } else {
            audio.abandonAudioFocus(listener);
            focused = false;
        }
    }

    // media notification
    private static final String MEDIA_ACTION = "com.freetushkan.pplay.MEDIA";
    private static final int MEDIA_NOTIFICATION = 1;
    private boolean mediaReceiver = false;
    private boolean notificationsAsked = false;

    private PendingIntent mediaIntent(String command, int code) {
        Intent intent = new Intent(MEDIA_ACTION).setPackage(getPackageName()).putExtra("command", command);
        return PendingIntent.getBroadcast(this, code, intent, PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
    }

    private void notifyMedia(String title, boolean playing) {
        NotificationManager manager = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
        if (manager == null) {
            return;
        }
        if (title == null) {
            manager.cancel(MEDIA_NOTIFICATION);
            return;
        }
        if (Build.VERSION.SDK_INT >= 33
                && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
            if (!notificationsAsked) {
                notificationsAsked = true;
                requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS}, 3);
            }
            return;
        }
        if (!mediaReceiver) {
            mediaReceiver = true;
            BroadcastReceiver receiver = new BroadcastReceiver() {
                @Override
                public void onReceive(Context context, Intent intent) {
                    String command = intent.getStringExtra("command");
                    if (command != null) {
                        commands.add(command);
                    }
                }
            };
            if (Build.VERSION.SDK_INT >= 33) {
                registerReceiver(receiver, new IntentFilter(MEDIA_ACTION), Context.RECEIVER_NOT_EXPORTED);
            } else {
                registerReceiver(receiver, new IntentFilter(MEDIA_ACTION));
            }
        }
        Notification.Builder builder;
        if (Build.VERSION.SDK_INT >= 26) {
            manager.createNotificationChannel(new NotificationChannel("playback", "Playback", NotificationManager.IMPORTANCE_LOW));
            builder = new Notification.Builder(this, "playback");
        } else {
            builder = new Notification.Builder(this);
        }
        Intent open = new Intent(this, PPlayActivity.class).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP);
        builder.setSmallIcon(playing ? android.R.drawable.ic_media_play : android.R.drawable.ic_media_pause)
                .setContentTitle(title)
                .setContentIntent(PendingIntent.getActivity(this, 0, open, PendingIntent.FLAG_IMMUTABLE))
                .setVisibility(Notification.VISIBILITY_PUBLIC)
                .setOngoing(playing)
                .setShowWhen(false)
                .addAction(new Notification.Action.Builder(
                        playing ? android.R.drawable.ic_media_pause : android.R.drawable.ic_media_play,
                        playing ? "Pause" : "Play", mediaIntent(playing ? "pause" : "play", 1)).build())
                .addAction(new Notification.Action.Builder(android.R.drawable.ic_menu_close_clear_cancel,
                        "Stop", mediaIntent("stop", 2)).build())
                .setStyle(new Notification.MediaStyle().setMediaSession(session.getSessionToken())
                        .setShowActionsInCompactView(0, 1));
        manager.notify(MEDIA_NOTIFICATION, builder.build());
    }

    public static String takeViewed() {
        String v = viewed;
        viewed = null;
        return v;
    }

    // a new install or update: the bundled files again
    private void extractRomFs(File romfs) {
        long installed;
        try {
            installed = getPackageManager().getPackageInfo(getPackageName(), 0).lastUpdateTime;
        } catch (PackageManager.NameNotFoundException e) {
            installed = 0;
        }
        SharedPreferences prefs = getSharedPreferences("pplay", MODE_PRIVATE);
        if (romfs.isDirectory() && prefs.getLong("romfs", -1) == installed) {
            return;
        }
        long start = System.currentTimeMillis();
        deleteTree(romfs);
        try {
            copyAssets(getAssets(), "romfs", romfs);
            prefs.edit().putLong("romfs", installed).apply();
            try (OutputStream out = new FileOutputStream(new File(getFilesDir(), "romfs.time"))) {
                out.write(Long.toString(System.currentTimeMillis() - start).getBytes());
            }
        } catch (IOException e) {
            Log.e(TAG, "romfs not extracted", e);
        }
    }

    private static void copyAssets(AssetManager assets, String path, File target) throws IOException {
        String[] names = assets.list(path);
        if (names == null || names.length == 0) {
            // a file (an empty directory too: nothing to copy then)
            try (InputStream in = assets.open(path); OutputStream out = new FileOutputStream(target)) {
                byte[] buffer = new byte[65536];
                int n;
                while ((n = in.read(buffer)) > 0) {
                    out.write(buffer, 0, n);
                }
            } catch (IOException e) {
                if (!target.mkdirs() && !target.isDirectory()) {
                    throw e;
                }
            }
            return;
        }
        if (!target.mkdirs() && !target.isDirectory()) {
            throw new IOException("can't create " + target);
        }
        for (String name : names) {
            copyAssets(assets, path + "/" + name, new File(target, name));
        }
    }

    private static void deleteTree(File file) {
        File[] children = file.listFiles();
        if (children != null) {
            for (File child : children) {
                deleteTree(child);
            }
        }
        //noinspection ResultOfMethodCallIgnored
        file.delete();
    }

    // all files (the local files, the saved copies, the playlists): Android 11+ asks in its
    // settings, older ones by the permissions
    private boolean hasStorage() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            return Environment.isExternalStorageManager();
        }
        return checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
    }

    private void askStorage() {
        if (hasStorage()) {
            if (dataPath.equals(fallbackPath)) dataPath = "";
            setAsking(false);
            return;
        }
        setAsking(true);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            try {
                startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                        Uri.parse("package:" + getPackageName())));
            } catch (Exception e) {
                try {
                    startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
                } catch (Exception e2) {
                    Log.w(TAG, "no all files access settings", e2);
                    setAsking(false);
                }
            }
        } else {
            requestPermissions(new String[]{Manifest.permission.READ_EXTERNAL_STORAGE,
                    Manifest.permission.WRITE_EXTERNAL_STORAGE}, 1);
        }
    }

    private static void setAsking(boolean value) {
        synchronized (accessLock) {
            asking = value;
            if (!value) {
                leftForAccess = false;
            }
            accessLock.notifyAll();
        }
    }

    @Override
    protected void onPause() {
        background = true;
        showPaused();
        synchronized (accessLock) {
            if (asking) {
                leftForAccess = true;
            }
        }
        super.onPause();
    }

    @Override
    protected void onResume() {
        super.onResume();
        background = false;
        // back from the access settings
        synchronized (accessLock) {
            if (asking && leftForAccess) {
                setAsking(false);
            }
        }
        // getDataPath() may already have selected the private fallback while the
        // permission screen was open. Re-resolve it after a successful grant.
        if (hasStorage() && dataPath.equals(fallbackPath)) dataPath = "";
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        setAsking(false);
        if (hasStorage() && dataPath.equals(fallbackPath)) dataPath = "";
    }

    // the text input (src/app/keyboard.cpp, the native thread waits): the edited text, null
    // if cancelled
    public static String editText(final String title, final String text, final boolean multiline,
                                  final int max) {
        final PPlayActivity activity = instance;
        if (activity == null) {
            return null;
        }
        final AtomicReference<String> result = new AtomicReference<>(null);
        final CountDownLatch done = new CountDownLatch(1);
        activity.runOnUiThread(() -> {
            final EditText edit = new EditText(activity);
            int safeLeft = 0, safeTop = 0, safeRight = 0, safeBottom = 0;
            String safeInsets = getDisplayTextEditorSafeInsets();
            String[] safeParts = safeInsets.split(",");
            if (safeParts.length == 4) {
                try { safeLeft = Math.max(0, Integer.parseInt(safeParts[0])); } catch (NumberFormatException ignored) {}
                try { safeTop = Math.max(0, Integer.parseInt(safeParts[1])); } catch (NumberFormatException ignored) {}
                try { safeRight = Math.max(0, Integer.parseInt(safeParts[2])); } catch (NumberFormatException ignored) {}
                try { safeBottom = Math.max(0, Integer.parseInt(safeParts[3])); } catch (NumberFormatException ignored) {}
            }
            final android.util.DisplayMetrics metrics = new android.util.DisplayMetrics();
            activity.getWindowManager().getDefaultDisplay().getRealMetrics(metrics);
            final int usableWidth = Math.max(1, metrics.widthPixels - safeLeft - safeRight);
            final int usableHeight = Math.max(1, metrics.heightPixels - safeTop - safeBottom);
            final int padding = Math.max(1, Math.min(
                    Math.round(20 * activity.getResources().getDisplayMetrics().density),
                    Math.max(1, Math.min(usableWidth, usableHeight) / 16)));
            final int safeWidth = Math.max(1, usableWidth - padding * 2);
            final int safeHeight = Math.max(1, usableHeight - padding * 2);
            edit.setPadding(padding, padding, padding, padding);
            edit.setText(text);
            // Keep the first character visible when the system editor opens.
            edit.setSelection(0);
            edit.setFilters(new InputFilter[]{new InputFilter.LengthFilter(max)});
            if (multiline) {
                edit.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE);
                edit.setMinLines(3);
            } else {
                edit.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
                edit.setSingleLine(true);
                edit.setImeOptions(EditorInfo.IME_ACTION_DONE);
            }
            final AlertDialog dialog = new AlertDialog.Builder(activity)
                    .setTitle(title)
                    .setView(edit)
                    .setPositiveButton(android.R.string.ok,
                            (d, w) -> result.set(edit.getText().toString()))
                    .setNegativeButton(android.R.string.cancel, null)
                    .create();
            dialog.setOnDismissListener(d -> done.countDown());
            if (!multiline) {
                // the keyboard's "Done": as OK
                edit.setOnEditorActionListener((v, action, event) -> {
                    if (action == EditorInfo.IME_ACTION_DONE) {
                        result.set(edit.getText().toString());
                        dialog.dismiss();
                        return true;
                    }
                    return false;
                });
            }
            dialog.show();
            if (dialog.getWindow() != null) {
                android.view.Window window = dialog.getWindow();
                // The SDL activity is fullscreen. Android ignores ADJUST_RESIZE on a
                // fullscreen window, so clear the inherited flag on this editor dialog.
                window.clearFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN);
                window.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_VISIBLE |
                        WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE);
                // Clamp content to the actual usable rectangle. A minimum-size floor larger
                // than the safe area would push the editor beneath rounded corners or cutouts.
                edit.setMaxHeight(Math.max(1, safeHeight - padding * 6));
                window.setLayout(safeWidth, WindowManager.LayoutParams.WRAP_CONTENT);
                // Center in the safe display rectangle, not in the physical panel:
                // this also accounts for asymmetric cutouts and rounded top/bottom corners.
                android.view.WindowManager.LayoutParams layout = window.getAttributes();
                layout.gravity = android.view.Gravity.CENTER;
                layout.x = (safeLeft - safeRight) / 2;
                layout.y = (safeTop - safeBottom) / 2;
                window.setAttributes(layout);
            }
            edit.requestFocus();
        });
        try {
            done.await();
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
        return result.get();
    }

    // libcross2d (AndroidIo, ANDROIDDevice)
    // the native thread, once: after the access answered (5 minutes at most)
    public static String getDataPath() {
        synchronized (accessLock) {
            long until = System.currentTimeMillis() + 5 * 60 * 1000;
            while (asking && System.currentTimeMillis() < until) {
                try {
                    accessLock.wait(1000);
                } catch (InterruptedException e) {
                    Thread.currentThread().interrupt();
                    break;
                }
            }
        }
        if (dataPath.isEmpty()) {
            File data = new File(Environment.getExternalStorageDirectory(), DATA_DIR);
            boolean granted = instance != null && instance.hasStorage();
            if (granted && (data.isDirectory() || data.mkdirs())) {
                dataPath = data.getAbsolutePath();
            } else {
                Log.w(TAG, "no access to " + data + ", data in " + fallbackPath);
                dataPath = fallbackPath;
            }
        }
        return dataPath;
    }

    public static String getRomFsPath() {
        return romFsPath;
    }

    public static void shareText(final String title, final String text) {
        final PPlayActivity activity = instance;
        if (activity == null || text == null) return;
        activity.runOnUiThread(() -> {
            Intent share = new Intent(Intent.ACTION_SEND);
            share.setType("text/plain");
            share.putExtra(Intent.EXTRA_SUBJECT, title == null ? "pPlay" : title);
            share.putExtra(Intent.EXTRA_TEXT, text);
            activity.startActivity(Intent.createChooser(share, title == null ? "Share" : title));
        });
    }

    public static String getBatteryLevel() {
        PPlayActivity activity = instance;
        if (activity == null) return "";
        Intent battery = activity.registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
        if (battery == null) return "";
        int level = battery.getIntExtra(android.os.BatteryManager.EXTRA_LEVEL, -1);
        int scale = battery.getIntExtra(android.os.BatteryManager.EXTRA_SCALE, -1);
        if (level < 0 || scale <= 0) return "";
        return Integer.toString(Math.max(0, Math.min(100, Math.round(level * 100.0f / scale))));
    }

    // Keep the two-value JNI contract used by Platform::safeSideInsets().
    public static String getDisplaySafeInsets() {
        String[] insets = getDisplayTextEditorSafeInsets().split(",");
        return insets.length == 4 ? insets[0] + "," + insets[2] : "0,0";
    }

    // Device capability detection is separate from the user's Auto/Off/On setting.
    // Android TV and set-top boxes remain non-touch-first even when they advertise a pointer.
    public static String isTouchDevice() {
        PPlayActivity activity = instance;
        if (activity == null) return "0";
        android.content.pm.PackageManager pm = activity.getPackageManager();
        boolean television = pm.hasSystemFeature(android.content.pm.PackageManager.FEATURE_LEANBACK)
                || pm.hasSystemFeature(android.content.pm.PackageManager.FEATURE_TELEVISION);
        android.app.UiModeManager uiMode =
                (android.app.UiModeManager) activity.getSystemService(Context.UI_MODE_SERVICE);
        if (uiMode != null && uiMode.getCurrentModeType() == android.content.res.Configuration.UI_MODE_TYPE_TELEVISION) {
            television = true;
        }
        boolean touchscreen = pm.hasSystemFeature(android.content.pm.PackageManager.FEATURE_TOUCHSCREEN);
        // Some devices do not advertise touchscreen correctly but do expose safe
        // insets for a cutout or rounded display. Treat that as a handheld hint too.
        boolean roundedOrCutout = false;
        String[] insets = getDisplayTextEditorSafeInsets().split(",");
        if (insets.length == 4) {
            for (String inset : insets) {
                try {
                    roundedOrCutout |= Integer.parseInt(inset) > 0;
                } catch (NumberFormatException ignored) {
                }
            }
        }
        return !television && (touchscreen || roundedOrCutout) ? "1" : "0";
    }

    // Default Button hints follows device capability only. The separate Touch mode
    // setting can force the touch UI on or off independently.
    public static String showKeyHintsByDefault() {
        return "1".equals(isTouchDevice()) ? "0" : "1";
    }

    // Absolute physical Y of the visible software-keyboard top, -1 when hidden,
    // or -2 when the platform cannot provide a reliable edge.
    public static String getSoftwareKeyboardTop() {
        PPlayActivity activity = instance;
        if (activity == null) return "-2";
        View decor = activity.getWindow().getDecorView();
        if (decor == null) return "-2";

        WindowInsets insets = decor.getRootWindowInsets();
        if (Build.VERSION.SDK_INT >= 30) {
            if (insets == null) return "-2";
            if (!insets.isVisible(WindowInsets.Type.ime())) return "-1";
        }

        DisplayMetrics metrics = new DisplayMetrics();
        activity.getWindowManager().getDefaultDisplay().getRealMetrics(metrics);
        final int displayHeight = metrics.heightPixels;
        if (displayHeight <= 0) return "-2";

        Rect visible = new Rect();
        decor.getWindowVisibleDisplayFrame(visible);
        final float density = Math.max(1.0f, activity.getResources().getDisplayMetrics().density);
        final int occlusionThreshold = Math.max(Math.round(100.0f * density), displayHeight / 6);

        // The visible frame gives the actual edge on both resize and overlay IMEs.
        if (visible.bottom > 0 && visible.bottom < displayHeight - occlusionThreshold) {
            return Integer.toString(visible.bottom);
        }

        // Some Android versions keep the visible frame at the display edge while
        // reporting the IME via WindowInsets. Use the measured IME inset in that case.
        if (Build.VERSION.SDK_INT >= 30 && insets != null) {
            final int imeBottom = insets.getInsets(WindowInsets.Type.ime()).bottom;
            final int top = displayHeight - imeBottom;
            if (imeBottom >= occlusionThreshold && top > 0 && top < displayHeight) {
                return Integer.toString(top);
            }
            return "-2";
        }

        return "-1";
    }

    // Safe insets in physical pixels: display cutout and rounded corners on all edges.
    public static String getDisplayTextEditorSafeInsets() {
        PPlayActivity activity = instance;
        if (activity == null) return "0,0,0,0";
        int left = 0, top = 0, right = 0, bottom = 0;
        android.view.WindowInsets insets = activity.getWindow().getDecorView().getRootWindowInsets();
        if (Build.VERSION.SDK_INT >= 28 && insets != null && insets.getDisplayCutout() != null) {
            android.view.DisplayCutout cutout = insets.getDisplayCutout();
            left = cutout.getSafeInsetLeft();
            top = cutout.getSafeInsetTop();
            right = cutout.getSafeInsetRight();
            bottom = cutout.getSafeInsetBottom();
        }
        if (Build.VERSION.SDK_INT >= 31) {
            android.view.Display display = activity.getDisplay();
            if (display != null) {
                android.view.RoundedCorner corner = display.getRoundedCorner(android.view.RoundedCorner.POSITION_TOP_LEFT);
                if (corner != null) { left = Math.max(left, corner.getRadius()); top = Math.max(top, corner.getRadius()); }
                corner = display.getRoundedCorner(android.view.RoundedCorner.POSITION_BOTTOM_LEFT);
                if (corner != null) { left = Math.max(left, corner.getRadius()); bottom = Math.max(bottom, corner.getRadius()); }
                corner = display.getRoundedCorner(android.view.RoundedCorner.POSITION_TOP_RIGHT);
                if (corner != null) { right = Math.max(right, corner.getRadius()); top = Math.max(top, corner.getRadius()); }
                corner = display.getRoundedCorner(android.view.RoundedCorner.POSITION_BOTTOM_RIGHT);
                if (corner != null) { right = Math.max(right, corner.getRadius()); bottom = Math.max(bottom, corner.getRadius()); }
            }
        }
        return left + "," + top + "," + right + "," + bottom;
    }

    private void applyCutoutLayout() {
        if (Build.VERSION.SDK_INT >= 28) {
            WindowManager.LayoutParams attributes = getWindow().getAttributes();
            attributes.layoutInDisplayCutoutMode =
                    WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            getWindow().setAttributes(attributes);
        }
    }

    // JNI getter used by Platform::interfaceScales() for automatic Android UI sizing.
    public static String getDisplayDensity() {
        DisplayMetrics metrics = new DisplayMetrics();
        if (instance != null) {
            instance.getWindowManager().getDefaultDisplay().getMetrics(metrics);
        }
        return Integer.toString(metrics.densityDpi > 0 ? metrics.densityDpi : 160);
    }

    public static String getDeviceName() {
        return Build.MANUFACTURER + " " + Build.MODEL;
    }
}
