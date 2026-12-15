/*
 * Kingpin: Life of Crime, Android port.
 *
 * LauncherActivity: the first screen. Picks the game folder, the graphics preset and the touch controls, writes
 * launcher.cfg — the file both sides read (GameConfig) — and starts KingpinActivity.
 *
 * The UI is built in code, on purpose: the port has no resource files to keep in step with it, and everything it
 * needs from the platform (a theme, a drawable, a font) is a few lines of Java. No AndroidX: the app compiles against
 * the SDK alone.
 */
package com.kingpin.lifeofcrime;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.ProgressDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.text.InputType;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;

public final class LauncherActivity extends Activity
{
    private static final int REQUEST_IMPORT = 4101;
    private static final String PREFS = "launcher";
    private static final String KEY_GAME_STARTED = "game_started";      // the game was started from here and its end was
                                                                        // not seen yet: a crash is offered as a log

    private static final int COLOR_BACKGROUND = 0xFF12100E;
    private static final int COLOR_CARD = 0xFF1E1A16;
    private static final int COLOR_CARD_EDGE = 0xFF3A322A;
    private static final int COLOR_TEXT = 0xFFEDE6DA;
    private static final int COLOR_DIM = 0xFF9C9084;
    private static final int COLOR_ACCENT = 0xFFC8A24A;
    private static final int COLOR_ACCENT_TEXT = 0xFF1A1408;

    private GameConfig config;

    private TextView statusText;
    private TextView rendererLabel;
    private TextView scaleLabel;
    private SeekBar scaleBar;
    private TextView fpsLabel;
    private TextView alphaLabel;
    private SeekBar alphaBar;
    private TextView touchScaleLabel;
    private SeekBar touchScaleBar;
    private TextView lookLabel;
    private SeekBar lookBar;
    private Switch dynamicSwitch;
    private Switch fpsSwitch;
    private Switch touchSwitch;

    private String gameDir;
    private SharedPreferences prefs;

    @Override
    protected void onCreate(Bundle savedInstanceState)
    {
        super.onCreate(savedInstanceState);
        getWindow().setStatusBarColor(COLOR_BACKGROUND);
        getWindow().setNavigationBarColor(COLOR_BACKGROUND);

        prefs = getSharedPreferences(PREFS, MODE_PRIVATE);
        config = new GameConfig(this);
        gameDir = config.getGameDir();
        if (gameDir.isEmpty())
        {
            String found = GameData.findCommonLocation();
            if (found != null)
                gameDir = found;
        }
        if (config.get(GameConfig.KEY_PRESET, "").isEmpty())
            applyPreset("balanced", false);

        setContentView(buildUi());
        refreshAll();
    }

    @Override
    protected void onResume()
    {
        super.onResume();
        // the game may have changed the resolution scale, the FPS cap or the layout it uses: show what it wrote
        config.load();
        gameDir = config.getGameDir();
        refreshAll();
        offerLogAfterCrash();
    }

    // ---------------------------------------------------------------------------------------------------------------
    // UI
    // ---------------------------------------------------------------------------------------------------------------

    private int dp(int value)
    {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private View buildUi()
    {
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(COLOR_BACKGROUND);
        root.setPadding(dp(16), dp(18), dp(16), dp(24));

        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.addView(root, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));

        // title
        TextView title = new TextView(this);
        title.setText("KINGPIN");
        title.setTextColor(COLOR_ACCENT);
        title.setTextSize(34f);
        title.setTypeface(Typeface.create(Typeface.SERIF, Typeface.BOLD));
        title.setLetterSpacing(0.22f);
        title.setGravity(Gravity.CENTER_HORIZONTAL);
        root.addView(title);

        TextView subtitle = new TextView(this);
        subtitle.setText("Life of Crime · Android");
        subtitle.setTextColor(COLOR_DIM);
        subtitle.setTextSize(14f);
        subtitle.setGravity(Gravity.CENTER_HORIZONTAL);
        LinearLayout.LayoutParams subtitleParams = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        subtitleParams.bottomMargin = dp(18);
        root.addView(subtitle, subtitleParams);

        // ---- game folder
        LinearLayout files = card("Файлы игры");
        statusText = new TextView(this);
        statusText.setTextSize(14f);
        statusText.setTextColor(COLOR_TEXT);
        files.addView(statusText, matchWrap(dp(8)));

        LinearLayout fileButtons = row();
        fileButtons.addView(button("Папка игры", v -> chooseFolder()), weighted());
        fileButtons.addView(button("Импорт из «Файлов»", v -> startImport()), weighted());
        files.addView(fileButtons);
        root.addView(files, cardParams());

        // ---- graphics
        LinearLayout graphics = card("Графика");

        rendererLabel = label("");
        graphics.addView(rendererLabel, matchWrap(dp(6)));
        Button rendererButton = button("Выбрать рендерер", v -> chooseRenderer());
        graphics.addView(rendererButton, matchWrap(dp(12)));

        scaleLabel = label("Детализация рендера");
        graphics.addView(scaleLabel, matchWrap(dp(10)));
        scaleBar = new SeekBar(this);
        scaleBar.setMax(50); // 50..100 %
        scaleBar.setOnSeekBarChangeListener(new SimpleSeek() {
            @Override
            public void onProgressChanged(SeekBar seekBar, int progress, boolean fromUser)
            {
                scaleLabel.setText(String.format(java.util.Locale.US, "Детализация рендера: %d %%", 50 + progress));
            }
        });
        graphics.addView(scaleBar);

        dynamicSwitch = switchRow(graphics, "Адаптивное разрешение",
                "Просадки FPS уменьшают разрешение, запас — возвращают");
        fpsSwitch = switchRow(graphics, "Счётчик FPS", "Кадры в секунду и график поверх игры");

        fpsLabel = label("Ограничение FPS: 60");
        graphics.addView(fpsLabel, matchWrap(dp(10)));
        LinearLayout fpsRow = row();
        int[] caps = { 30, 60, 90, 120, 0 };
        for (int cap : caps)
        {
            String text = cap == 0 ? "∞" : Integer.toString(cap);
            Button button = button(text, v -> {
                config.setInt(GameConfig.KEY_FPS_CAP, ((int[]) v.getTag())[0]);
                config.save();
                refreshFps();
            });
            button.setTag(new int[] { cap });
            fpsRow.addView(button, weighted());
        }
        graphics.addView(fpsRow);

        LinearLayout presets = row();
        presets.addView(button("Производительность", v -> applyPresetUi("performance")), weighted());
        presets.addView(button("Баланс", v -> applyPresetUi("balanced")), weighted());
        presets.addView(button("Качество", v -> applyPresetUi("quality")), weighted());
        graphics.addView(presets, matchWrap(dp(10)));
        root.addView(graphics, cardParams());

        // ---- touch
        LinearLayout touch = card("Управление");
        touchSwitch = switchRow(touch, "Сенсорное управление", "Кнопки и стики поверх игры");
        touchSwitch.setOnCheckedChangeListener((buttonView, isChecked) -> {
            config.setBool(GameConfig.KEY_TOUCH_ENABLED, isChecked);
            config.save();
        });

        alphaLabel = label("Прозрачность кнопок");
        touch.addView(alphaLabel, matchWrap(dp(10)));
        alphaBar = new SeekBar(this);
        alphaBar.setMax(80); // 20..100 %
        alphaBar.setOnSeekBarChangeListener(new SimpleSeek() {
            @Override
            public void onProgressChanged(SeekBar seekBar, int progress, boolean fromUser)
            {
                alphaLabel.setText(String.format(java.util.Locale.US, "Прозрачность кнопок: %d %%", 20 + progress));
            }
        });
        touch.addView(alphaBar);

        touchScaleLabel = label("Размер кнопок");
        touch.addView(touchScaleLabel, matchWrap(dp(10)));
        touchScaleBar = new SeekBar(this);
        touchScaleBar.setMax(80); // 70..150 %
        touchScaleBar.setOnSeekBarChangeListener(new SimpleSeek() {
            @Override
            public void onProgressChanged(SeekBar seekBar, int progress, boolean fromUser)
            {
                touchScaleLabel.setText(String.format(java.util.Locale.US, "Размер кнопок: %d %%", 70 + progress));
            }
        });
        touch.addView(touchScaleBar);

        lookLabel = label("Чувствительность обзора");
        touch.addView(lookLabel, matchWrap(dp(10)));
        lookBar = new SeekBar(this);
        lookBar.setMax(100); // 20..120 % of the engine's sensitivity
        lookBar.setOnSeekBarChangeListener(new SimpleSeek() {
            @Override
            public void onProgressChanged(SeekBar seekBar, int progress, boolean fromUser)
            {
                lookLabel.setText(String.format(java.util.Locale.US, "Чувствительность обзора: %d %%", 20 + progress));
            }
        });
        touch.addView(lookBar);

        LinearLayout layouts = row();
        layouts.addView(button("Раскладка", v -> editLayout()), weighted());
        layouts.addView(button("Сброс раскладки", v -> resetLayout()), weighted());
        touch.addView(layouts, matchWrap(dp(8)));
        root.addView(touch, cardParams());

        // ---- play
        Button play = button("ИГРАТЬ", v -> play());
        play.setTextSize(20f);
        play.setTypeface(Typeface.create(Typeface.DEFAULT, Typeface.BOLD));
        play.setTextColor(COLOR_ACCENT_TEXT);
        play.setBackground(rounded(COLOR_ACCENT, dp(10)));
        LinearLayout.LayoutParams playParams = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(58));
        playParams.topMargin = dp(6);
        playParams.bottomMargin = dp(14);
        root.addView(play, playParams);

        // ---- the log
        LinearLayout logs = card("Лог и диагностика");
        TextView logHint = new TextView(this);
        logHint.setText("Игра не запускается или вылетает - пришлите лог: в нём видно, на чём она остановилась.");
        logHint.setTextSize(13f);
        logHint.setTextColor(COLOR_DIM);
        logs.addView(logHint, matchWrap(dp(8)));

        LinearLayout logRow1 = row();
        logRow1.addView(button("Показать", v -> showLog()), weighted());
        logRow1.addView(button("Скопировать", v -> copyLog()), weighted());
        logs.addView(logRow1);
        LinearLayout logRow2 = row();
        logRow2.addView(button("Отправить", v -> shareLog()), weighted());
        logRow2.addView(button("Сохранить", v -> saveLog()), weighted());
        logs.addView(logRow2, matchWrap(dp(2)));
        root.addView(logs, cardParams());

        TextView note = new TextView(this);
        note.setText("Порт не содержит файлов игры: нужна ваша собственная копия Kingpin: Life of Crime "
                + "(папка main с pak0.pak). Неофициальный порт, к авторам игры отношения не имеет.");
        note.setTextColor(COLOR_DIM);
        note.setTextSize(12f);
        root.addView(note);

        return scroll;
    }

    /** A titled panel of the launcher's dark theme. */
    private LinearLayout card(String title)
    {
        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        GradientDrawable background = rounded(COLOR_CARD, dp(12));
        background.setStroke(dp(1), COLOR_CARD_EDGE);
        card.setBackground(background);
        card.setPadding(dp(14), dp(12), dp(14), dp(14));

        TextView header = new TextView(this);
        header.setText(title.toUpperCase(java.util.Locale.US));
        header.setTextColor(COLOR_ACCENT);
        header.setTextSize(12f);
        header.setLetterSpacing(0.18f);
        card.addView(header, matchWrap(dp(8)));
        return card;
    }

    private LinearLayout.LayoutParams cardParams()
    {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        params.bottomMargin = dp(12);
        return params;
    }

    private LinearLayout.LayoutParams matchWrap(int bottomMargin)
    {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        params.bottomMargin = bottomMargin;
        return params;
    }

    private LinearLayout.LayoutParams weighted()
    {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(0,
                ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        params.rightMargin = dp(4);
        params.leftMargin = dp(4);
        return params;
    }

    private LinearLayout row()
    {
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        return row;
    }

    private TextView label(String text)
    {
        TextView view = new TextView(this);
        view.setText(text);
        view.setTextColor(COLOR_TEXT);
        view.setTextSize(14f);
        return view;
    }

    private Button button(String text, View.OnClickListener listener)
    {
        Button button = new Button(this);
        button.setText(text);
        button.setAllCaps(false);
        button.setTextSize(14f);
        button.setTextColor(COLOR_TEXT);
        button.setBackground(rounded(COLOR_CARD_EDGE, dp(8)));
        button.setOnClickListener(listener);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        button.setLayoutParams(params);
        button.setPadding(dp(8), dp(6), dp(8), dp(6));
        return button;
    }

    private Switch switchRow(LinearLayout parent, String title, String hint)
    {
        LinearLayout line = row();
        line.setOrientation(LinearLayout.HORIZONTAL);
        line.setGravity(Gravity.CENTER_VERTICAL);

        LinearLayout texts = new LinearLayout(this);
        texts.setOrientation(LinearLayout.VERTICAL);
        TextView label = label(title);
        texts.addView(label);
        if (hint != null && !hint.isEmpty())
        {
            TextView small = new TextView(this);
            small.setText(hint);
            small.setTextColor(COLOR_DIM);
            small.setTextSize(12f);
            texts.addView(small);
        }
        LinearLayout.LayoutParams textsParams = new LinearLayout.LayoutParams(0,
                ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        line.addView(texts, textsParams);

        Switch toggle = new Switch(this);
        toggle.setOnCheckedChangeListener((buttonView, isChecked) -> {
            // the switch rows that mean something in the config handle it themselves; see refreshAll/writeConfig
        });
        line.addView(toggle);
        parent.addView(line, matchWrap(dp(8)));
        return toggle;
    }

    private GradientDrawable rounded(int color, int radius)
    {
        GradientDrawable drawable = new GradientDrawable();
        drawable.setColor(color);
        drawable.setCornerRadius(radius);
        return drawable;
    }

    private abstract static class SimpleSeek implements SeekBar.OnSeekBarChangeListener
    {
        @Override
        public void onStartTrackingTouch(SeekBar seekBar)
        {
        }

        @Override
        public void onStopTrackingTouch(SeekBar seekBar)
        {
        }
    }

    // ---------------------------------------------------------------------------------------------------------------
    // state
    // ---------------------------------------------------------------------------------------------------------------

    private void refreshAll()
    {
        if (statusText == null)
            return;

        File dir = gameDir == null || gameDir.isEmpty() ? null : new File(gameDir);
        if (dir != null && GameData.isValidGameDir(dir))
        {
            statusText.setText("Найдена: " + dir.getAbsolutePath()
                    + (GameData.canUseDeviceFolders() ? "" : "\nнет доступа к папкам устройства — импортируйте игру"));
            statusText.setTextColor(0xFF9BD27A);
        }
        else if (gameDir == null || gameDir.isEmpty())
        {
            statusText.setText("Файлы игры не выбраны.\nПоложите папку Kingpin на устройство и нажмите «Папка игры», "
                    + "или импортируйте её из «Файлов».");
            statusText.setTextColor(COLOR_TEXT);
        }
        else
        {
            statusText.setText("В папке нет main/pak0.pak:\n" + gameDir);
            statusText.setTextColor(0xFFE0876B);
        }

        float scale = config.getFloat(GameConfig.KEY_RENDER_SCALE, 1.0f);
        scaleBar.setProgress(Math.max(0, Math.min(50, Math.round(scale * 100f) - 50)));
        scaleLabel.setText(String.format(java.util.Locale.US, "Детализация рендера: %d %%",
                50 + scaleBar.getProgress()));

        dynamicSwitch.setChecked(config.getBool(GameConfig.KEY_DYN_RES, true));
        fpsSwitch.setChecked(config.getBool(GameConfig.KEY_SHOW_FPS, false));
        refreshRenderer();
        refreshFps();

        touchSwitch.setChecked(config.getBool(GameConfig.KEY_TOUCH_ENABLED, true));
        float alpha = config.getFloat(GameConfig.KEY_TOUCH_ALPHA, 0.45f);
        alphaBar.setProgress(Math.max(0, Math.min(80, Math.round(alpha * 100f) - 20)));
        alphaLabel.setText(String.format(java.util.Locale.US, "Прозрачность кнопок: %d %%", 20 + alphaBar.getProgress()));

        float touchScale = config.getFloat(GameConfig.KEY_TOUCH_SCALE, 1.0f);
        touchScaleBar.setProgress(Math.max(0, Math.min(80, Math.round(touchScale * 100f) - 70)));
        touchScaleLabel.setText(String.format(java.util.Locale.US, "Размер кнопок: %d %%",
                70 + touchScaleBar.getProgress()));

        float look = config.getFloat(GameConfig.KEY_TOUCH_LOOK, 1.0f);
        lookBar.setProgress(Math.max(0, Math.min(100, Math.round(look * 100f) - 20)));
        lookLabel.setText(String.format(java.util.Locale.US, "Чувствительность обзора: %d %%", 20 + lookBar.getProgress()));
    }

    private void refreshRenderer()
    {
        String backend = config.get(GameConfig.KEY_RENDERER, GameConfig.RENDERER_GL4ES);
        if (GameConfig.RENDERER_GLES3.equals(backend))
        {
            rendererLabel.setText("Рендерер: GLES 3 · экспериментальный. В этой сборке backend ещё не завершён, запуск может не состояться.");
            rendererLabel.setTextColor(0xFFE6B86B);
        }
        else
        {
            rendererLabel.setText("Рендерер: GL4ES · совместимый режим");
            rendererLabel.setTextColor(COLOR_TEXT);
        }
    }

    private void chooseRenderer()
    {
        String current = config.get(GameConfig.KEY_RENDERER, GameConfig.RENDERER_GL4ES);
        int selected = GameConfig.RENDERER_GLES3.equals(current) ? 1 : 0;
        String[] choices = { "GL4ES — совместимый режим", "GLES 3 — экспериментальный backend" };
        new AlertDialog.Builder(this)
                .setTitle("Рендерер")
                .setSingleChoiceItems(choices, selected, (dialog, which) -> {
                    dialog.dismiss();
                    if (which == 0)
                    {
                        config.set(GameConfig.KEY_RENDERER, GameConfig.RENDERER_GL4ES);
                        config.save();
                        refreshRenderer();
                        return;
                    }
                    new AlertDialog.Builder(this)
                            .setTitle("Экспериментальный GLES 3")
                            .setMessage("Интеграция GLES 3 с ref_gl ещё не закончена. Игра может не запуститься; чтобы вернуться, выберите GL4ES в этом меню. Настройки и файлы игры не изменяются.")
                            .setNegativeButton("Назад", null)
                            .setPositiveButton("Выбрать GLES 3", (confirm, action) -> {
                                config.set(GameConfig.KEY_RENDERER, GameConfig.RENDERER_GLES3);
                                config.save();
                                refreshRenderer();
                            })
                            .show();
                })
                .setNegativeButton("Отмена", null)
                .show();
    }

    private void refreshFps()
    {
        int cap = config.getInt(GameConfig.KEY_FPS_CAP, 60);
        fpsLabel.setText("Ограничение FPS: " + (cap <= 0 ? "без ограничения" : Integer.toString(cap)));
    }

    /** Writes every control back into launcher.cfg. Called before the game starts and when leaving the screen. */
    private void writeConfig()
    {
        config.setFloat(GameConfig.KEY_RENDER_SCALE, (50 + scaleBar.getProgress()) / 100f);
        config.setBool(GameConfig.KEY_DYN_RES, dynamicSwitch.isChecked());
        config.setBool(GameConfig.KEY_SHOW_FPS, fpsSwitch.isChecked());
        config.setBool(GameConfig.KEY_TOUCH_ENABLED, touchSwitch.isChecked());
        config.setFloat(GameConfig.KEY_TOUCH_ALPHA, (20 + alphaBar.getProgress()) / 100f);
        config.setFloat(GameConfig.KEY_TOUCH_SCALE, (70 + touchScaleBar.getProgress()) / 100f);
        config.setFloat(GameConfig.KEY_TOUCH_LOOK, (20 + lookBar.getProgress()) / 100f);
        config.set(GameConfig.KEY_BASEDIR, gameDir == null ? "" : gameDir);
        config.save();
        // the engine clears it when it has read it; a launcher that wrote it never leaves it set for a later start
        config.set("touch_edit", "0");
    }

    @Override
    protected void onPause()
    {
        super.onPause();
        if (scaleBar != null)
            writeConfig();
    }

    private void applyPresetUi(String name)
    {
        applyPreset(name, true);
        refreshAll();
    }

    private void applyPreset(String name, boolean save)
    {
        config.set(GameConfig.KEY_PRESET, name);
        switch (name)
        {
            case "performance":
                config.setFloat(GameConfig.KEY_RENDER_SCALE, 0.6f);
                config.setBool(GameConfig.KEY_DYN_RES, true);
                config.setInt(GameConfig.KEY_FPS_CAP, 60);
                config.setInt(GameConfig.KEY_MIPMAP, 0);
                config.setInt(GameConfig.KEY_SHRINK, 1);
                config.setInt(GameConfig.KEY_BATCH, 2);
                break;
            case "quality":
                config.setFloat(GameConfig.KEY_RENDER_SCALE, 1.0f);
                config.setBool(GameConfig.KEY_DYN_RES, false);
                config.setInt(GameConfig.KEY_FPS_CAP, 60);
                config.setInt(GameConfig.KEY_MIPMAP, 1);
                config.setInt(GameConfig.KEY_SHRINK, 0);
                config.setInt(GameConfig.KEY_BATCH, 0);
                break;
            default:
                config.setFloat(GameConfig.KEY_RENDER_SCALE, 0.8f);
                config.setBool(GameConfig.KEY_DYN_RES, true);
                config.setInt(GameConfig.KEY_FPS_CAP, 60);
                config.setInt(GameConfig.KEY_MIPMAP, 1);
                config.setInt(GameConfig.KEY_SHRINK, 1);
                config.setInt(GameConfig.KEY_BATCH, 2);
                break;
        }
        if (save)
        {
            if (scaleBar != null)
            {
                scaleBar.setProgress(Math.round(config.getFloat(GameConfig.KEY_RENDER_SCALE, 1f) * 100f) - 50);
                scaleLabel.setText(String.format(java.util.Locale.US, "Детализация рендера: %d %%",
                        50 + scaleBar.getProgress()));
                dynamicSwitch.setChecked(config.getBool(GameConfig.KEY_DYN_RES, true));
                refreshFps();
            }
            config.save();
        }
    }

    // ---------------------------------------------------------------------------------------------------------------
    // game folder
    // ---------------------------------------------------------------------------------------------------------------

    private void chooseFolder()
    {
        if (!GameData.canUseDeviceFolders())
        {
            new AlertDialog.Builder(this)
                    .setTitle("Доступ к папкам")
                    .setMessage("Чтобы игра читала папку на устройстве напрямую, приложению нужно разрешение "
                            + "«Доступ ко всем файлам». Разрешите его на следующем экране, или импортируйте игру "
                            + "в память приложения — тогда разрешение не нужно.")
                    .setPositiveButton("Разрешить", (dialog, which) -> {
                        if (Build.VERSION.SDK_INT >= 30)
                        {
                            try
                            {
                                Intent intent = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                                        Uri.parse("package:" + getPackageName()));
                                startActivity(intent);
                            }
                            catch (Exception e)
                            {
                                startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
                            }
                        }
                    })
                    .setNegativeButton("Отмена", null)
                    .show();
            return;
        }

        EditText input = new EditText(this);
        input.setInputType(InputType.TYPE_CLASS_TEXT);
        input.setText(gameDir == null ? "" : gameDir);
        input.setHint("/sdcard/Kingpin");

        new AlertDialog.Builder(this)
                .setTitle("Папка игры")
                .setMessage("Папка, в которой лежит main с pak0.pak. Например /sdcard/Kingpin.")
                .setView(input)
                .setPositiveButton("ОК", (dialog, which) -> {
                    String path = input.getText().toString().trim();
                    File resolved = GameData.resolveGameDir(path);
                    if (resolved == null)
                    {
                        Toast.makeText(this, "В этой папке нет main/pak0.pak", Toast.LENGTH_LONG).show();
                        gameDir = path;
                    }
                    else
                    {
                        gameDir = resolved.getAbsolutePath();
                    }
                    config.set(GameConfig.KEY_BASEDIR, gameDir);
                    config.save();
                    refreshAll();
                })
                .setNeutralButton("Найти", (dialog, which) -> {
                    String found = GameData.findCommonLocation();
                    if (found == null)
                        Toast.makeText(this, "Стандартных мест не нашлось", Toast.LENGTH_LONG).show();
                    else
                    {
                        gameDir = found;
                        config.set(GameConfig.KEY_BASEDIR, gameDir);
                        config.save();
                        refreshAll();
                    }
                })
                .setNegativeButton("Отмена", null)
                .show();
    }

    private void startImport()
    {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        try
        {
            startActivityForResult(intent, REQUEST_IMPORT);
        }
        catch (Exception e)
        {
            Toast.makeText(this, "Системный выбор папок недоступен", Toast.LENGTH_LONG).show();
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data)
    {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST_IMPORT || resultCode != RESULT_OK || data == null || data.getData() == null)
            return;
        Uri treeUri = data.getData();
        try
        {
            getContentResolver().takePersistableUriPermission(treeUri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        }
        catch (Exception ignored)
        {
            // reading once is enough
        }
        importTree(treeUri);
    }

    private void importTree(Uri treeUri)
    {
        final File dest = GameData.importDir(this);
        final ProgressDialog dialog = new ProgressDialog(this);
        dialog.setTitle("Импорт файлов игры");
        dialog.setMessage("Копирование…");
        dialog.setProgressStyle(ProgressDialog.STYLE_HORIZONTAL);
        dialog.setMax(100);
        dialog.setCanceledOnTouchOutside(false);
        dialog.setCancelable(false);
        dialog.show();

        final Handler handler = new Handler(Looper.getMainLooper());
        final boolean[] cancelled = { false };
        dialog.setOnDismissListener(d -> cancelled[0] = true);

        new Thread(() -> {
            String error = null;
            long bytes = 0;
            try
            {
                bytes = GameData.importTree(this, treeUri, dest, (name, total, files) -> {
                    int percent = (int) Math.min(99, (total / (64L * 1024L * 1024L)) * 100L);
                    handler.post(() -> {
                        dialog.setMessage("Копирование: " + name + "\nфайлов: " + files);
                        dialog.setProgress(Math.max(1, percent));
                    });
                    return !cancelled[0];
                });
            }
            catch (Exception e)
            {
                error = e.getMessage() == null ? e.toString() : e.getMessage();
            }
            final String failure = error;
            final long copied = bytes;
            handler.post(() -> {
                if (!isFinishing())
                    dialog.dismiss();
                if (failure != null)
                {
                    Toast.makeText(this, "Импорт не удался: " + failure, Toast.LENGTH_LONG).show();
                    return;
                }
                File resolved = GameData.resolveGameDir(dest.getAbsolutePath());
                if (resolved == null)
                {
                    Toast.makeText(this, "Файлы скопированы (" + (copied / (1024 * 1024)) + " МБ), но main/pak0.pak "
                            + "не найдены: выберите папку, внутри которой лежит main", Toast.LENGTH_LONG).show();
                    gameDir = dest.getAbsolutePath();
                }
                else
                {
                    gameDir = resolved.getAbsolutePath();
                    Toast.makeText(this, "Импортировано " + (copied / (1024 * 1024)) + " МБ", Toast.LENGTH_LONG).show();
                }
                config.set(GameConfig.KEY_BASEDIR, gameDir);
                config.save();
                refreshAll();
            });
        }, "kingpin-import").start();
    }

    // ---------------------------------------------------------------------------------------------------------------
    // touch layout and the game itself
    // ---------------------------------------------------------------------------------------------------------------

    private void editLayout()
    {
        if (!ensurePlayable())
            return;
        // one shot: the engine opens the editor on the next start and clears the key itself
        config.setBool("touch_edit", true);
        writeConfig();
        startActivity(new Intent(this, KingpinActivity.class));
    }

    private void resetLayout()
    {
        File layouts = new File(config.getHome(), "touch.cfg");
        boolean deleted = layouts.isFile() && layouts.delete();
        Toast.makeText(this, deleted ? "Раскладка сброшена к стандартной" : "Раскладка уже стандартная",
                Toast.LENGTH_SHORT).show();
    }

    private boolean ensurePlayable()
    {
        File resolved = GameData.resolveGameDir(gameDir);
        if (resolved == null)
        {
            Toast.makeText(this, "Сначала выберите папку с файлами игры (main/pak0.pak)", Toast.LENGTH_LONG).show();
            return false;
        }
        gameDir = resolved.getAbsolutePath();
        GameData.ensureRetailCfg(this, resolved);
        return true;
    }

    private void play()
    {
        if (!ensurePlayable())
            return;
        config.setBool("touch_edit", false);
        writeConfig();
        // commit, not apply: the process may be gone before the game starts, and this is what tells the next start of
        // the launcher that the run has to be accounted for
        prefs.edit().putBoolean(KEY_GAME_STARTED, true).commit();
        startActivity(new Intent(this, KingpinActivity.class));
        overridePendingTransition(0, 0);
    }

    // ---------------------------------------------------------------------------------------------------------------
    // the log
    // ---------------------------------------------------------------------------------------------------------------

    private String logReport()
    {
        return GameLog.report(this, config);
    }

    /** The report in a selectable dialog: the player can read it, or take it from here. */
    private void showLog()
    {
        String report = logReport();
        TextView view = new TextView(this);
        view.setText(report);
        view.setTextSize(10f);
        view.setTypeface(Typeface.MONOSPACE);
        view.setTextColor(COLOR_TEXT);
        view.setTextIsSelectable(true);
        view.setHorizontallyScrolling(false);
        ScrollView scroll = new ScrollView(this);
        int pad = dp(12);
        scroll.setPadding(pad, pad, pad, pad);
        scroll.addView(view);

        new AlertDialog.Builder(this)
                .setTitle("Лог (" + (report.length() / 1024) + " КБ)")
                .setView(scroll)
                .setPositiveButton("Отправить", (dialog, which) -> shareReport(report))
                .setNeutralButton("Скопировать", (dialog, which) -> copyReport(report))
                .setNegativeButton("Закрыть", null)
                .show();
    }

    private void copyLog()
    {
        copyReport(logReport());
    }

    private void shareLog()
    {
        shareReport(logReport());
    }

    private void shareReport(String report)
    {
        GameLog.share(this, "Kingpin Android: лог (" + Build.MODEL + ")", report);
    }

    private void copyReport(String report)
    {
        boolean copied = GameLog.copy(this, report);
        Toast.makeText(this, copied ? "Лог скопирован: " + (report.length() / 1024) + " КБ, можно вставлять"
                : "Не удалось скопировать лог — откройте «Показать» и выделите текст", Toast.LENGTH_LONG).show();
    }

    private void saveLog()
    {
        String where = GameLog.save(this, logReport());
        Toast.makeText(this, where != null ? "Лог сохранён: " + where : "Не удалось сохранить лог",
                Toast.LENGTH_LONG).show();
    }

    /**
     * The game was started from here and the launcher is back: if the run never reached its own end, the log is what
     * explains it, so the player is offered it instead of a silent black screen.
     */
    private void offerLogAfterCrash()
    {
        if (prefs == null || !prefs.getBoolean(KEY_GAME_STARTED, false))
            return;
        prefs.edit().putBoolean(KEY_GAME_STARTED, false).apply();
        if (!GameLog.crashedLastRun(this))
            return;

        String hint = GameLog.hint(this, 12);
        new AlertDialog.Builder(this)
                .setTitle("Игра завершилась с ошибкой")
                .setMessage("Прошлый запуск не дошёл до конца. Вот чем он закончился:\n\n" + hint)
                .setPositiveButton("Отправить лог", (dialog, which) -> shareReport(logReport()))
                .setNeutralButton("Скопировать", (dialog, which) -> copyReport(logReport()))
                .setNegativeButton("Закрыть", null)
                .show();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus)
    {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus)
            getWindow().setFlags(WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS,
                    WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS);
    }
}
