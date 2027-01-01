// Pixels inya pocket | GPL-3.0-or-later
package org.citra.citra_emu.activities;

import android.app.*;
import android.content.*;
import android.database.Cursor;
import android.graphics.*;
import android.hardware.input.InputManager;
import android.hardware.display.DisplayManager;
import org.citra.citra_emu.display.HandheldDisplays;
import org.citra.citra_emu.R;
import org.citra.citra_emu.overlay.ControllerVisibility;
import org.citra.citra_emu.utils.EmulationMenuSettings;
import android.media.*;
import android.net.Uri;
import android.os.*;
import android.provider.DocumentsContract;
import android.view.*;
import android.widget.*;
import java.io.*;
import java.util.*;

public final class DsActivity extends Activity {
  static {
    System.loadLibrary("monods");
  }
  static native int startGame(int fd, String dir, String name);
  static native boolean saveGame();
  static native void stopGame();
  static native int stepGame(
      Bitmap b, short[] audio, int keys, int flags, int x, int y, int action);
  Screen screen;
  AudioTrack track;
  boolean paused, isPausedForDisplay;
  @Override
  public void onCreate(Bundle state) {
    super.onCreate(state);
    getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    immersive();
    if (getIntent().getData() != null)
      open(getIntent().getData());
    else
      library();
  }
  void immersive() {
    getWindow().getDecorView().setSystemUiVisibility(5894);
  }
  static final int ink = 0xff0c1421, panel = 0xff19273a, mint = 0xff63e6cc, muted = 0xffa9bdd0;
  final java.util.concurrent.ExecutorService thumbnails =
      java.util.concurrent.Executors.newSingleThreadExecutor();
  final android.util.LruCache<String, Bitmap> icons = new android.util.LruCache<>(80);
  String playing = "";
  int dp(float v) {
    return Math.round(v * getResources().getDisplayMetrics().density);
  }
  android.graphics.drawable.GradientDrawable tile(int fill, int edge, int radius) {
    android.graphics.drawable.GradientDrawable d = new android.graphics.drawable.GradientDrawable();
    d.setColor(fill);
    d.setCornerRadius(dp(radius));
    d.setStroke(dp(1.5f), edge);
    return d;
  }
  android.graphics.drawable.StateListDrawable selectable() {
    android.graphics.drawable.StateListDrawable d =
        new android.graphics.drawable.StateListDrawable();
    for (int state : new int[] {android.R.attr.state_pressed, android.R.attr.state_selected,
             android.R.attr.state_focused})
      d.addState(new int[] {state}, tile(0xff164447, mint, 12));
    d.addState(new int[] {}, tile(panel, 0xff27384c, 12));
    return d;
  }
  TextView text(String name, int size, int color) {
    TextView t = new TextView(this);
    t.setText(name);
    t.setTextSize(size);
    t.setTextColor(color);
    t.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
    t.setGravity(Gravity.CENTER_VERTICAL);
    t.setIncludeFontPadding(false);
    return t;
  }
  Button action(String name) {
    Button b = new Button(this);
    b.setBackground(selectable());
    b.setText(name);
    b.setTextColor(Color.WHITE);
    b.setTextSize(14);
    b.setAllCaps(false);
    b.setMinWidth(0);
    b.setMinimumWidth(0);
    b.setPadding(dp(13), 0, dp(13), 0);
    return b;
  }
  String filename(Uri u) {
    return new File(u.getLastPathSegment()).getName();
  }
  String title(Uri u) {
    String label = getIntent().getStringExtra("dsTitle");
    if (u.equals(getIntent().getData()) && label != null && !label.isEmpty()) return label;
    return org.citra.citra_emu.utils.DsBanner.fallback(filename(u));
  }
  void artwork(Uri uri, ImageView icon) {
    String key = uri.toString();
    icon.setTag(key);
    Bitmap saved = icons.get(key);
    icon.setImageBitmap(saved);
    if (saved != null)
      return;
    thumbnails.execute(() -> {
      Bitmap art = org.citra.citra_emu.utils.DsIcon.read(getContentResolver(), uri);
      if (art == null) return;
      icons.put(key, art);
      runOnUiThread(() -> {
        if (key.equals(icon.getTag()))
          icon.setImageBitmap(art);
      });
    });
  }
  void library() {
    LinearLayout box = new LinearLayout(this);
    box.setOrientation(LinearLayout.VERTICAL);
    box.setPadding(dp(20), dp(14), dp(20), dp(10));
    box.setBackgroundColor(ink);
    LinearLayout actions = new LinearLayout(this);
    actions.setGravity(Gravity.CENTER_VERTICAL);
    box.addView(actions, -1, dp(44));
    TextView logo = text("Mono3DS", 23, Color.WHITE);
    logo.setTypeface(Typeface.DEFAULT_BOLD);
    logo.setLetterSpacing(-.035f);
    actions.addView(logo, new LinearLayout.LayoutParams(0, -1, 1));
    Button pick = action("Open game");
    pick.setOnClickListener(v
        -> startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT)
                                      .setType("*/*")
                                      .addCategory(Intent.CATEGORY_OPENABLE),
            31));
    actions.addView(pick, -2, -1);
    Button folder = action("Add folder");
    folder.setOnClickListener(v -> {
      Intent pickDir = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
      String initial = getIntent().getStringExtra("initialFolder");
      if (initial != null)
        pickDir.putExtra(DocumentsContract.EXTRA_INITIAL_URI,
            DocumentsContract.buildDocumentUri("com.android.externalstorage.documents", initial));
      startActivityForResult(pickDir, 32);
    });
    actions.addView(new View(this), dp(8), 1);
    actions.addView(folder, -2, -1);
    if (getPackageName().equals("org.mono3ds.dspreview")) {
      Button three = action("3DS library");
      three.setTextColor(mint);
      three.setOnClickListener(v -> {
        try {
          startActivity(new Intent(Intent.ACTION_MAIN)
                  .addCategory(Intent.CATEGORY_LAUNCHER)
                  .setClassName("org.mono3ds.emulator", "org.citra.citra_emu.ui.main.MainActivity")
                  .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
        } catch (ActivityNotFoundException e) {
          Toast.makeText(this, "Install Mono3DS to open the 3DS library", Toast.LENGTH_SHORT)
              .show();
        }
      });
      actions.addView(new View(this), dp(8), 1);
      actions.addView(three, -2, -1);
    }
    GridView games = new GridView(this);
    games.setNumColumns(getResources().getConfiguration().screenWidthDp >= 520 ? 2 : 1);
    games.setSelector(android.R.color.transparent);
    games.setVerticalSpacing(dp(9));
    games.setHorizontalSpacing(dp(10));
    games.setVerticalScrollBarEnabled(false);
    ArrayList<Uri> paths = new ArrayList<>();
    for (android.content.UriPermission p : getContentResolver().getPersistedUriPermissions()) {
      Uri tree = p.getUri();
      if (!p.isReadPermission() || !DocumentsContract.isTreeUri(tree))
        continue;
      Uri children = DocumentsContract.buildChildDocumentsUriUsingTree(
          tree, DocumentsContract.getTreeDocumentId(tree));
      try (Cursor rows = getContentResolver().query(children,
               new String[] {DocumentsContract.Document.COLUMN_DOCUMENT_ID}, null, null, null)) {
        while (rows != null && rows.moveToNext()) {
          String id = rows.getString(0);
          if (id.toLowerCase(Locale.ROOT).endsWith(".nds"))
            paths.add(DocumentsContract.buildDocumentUriUsingTree(tree, id));
        }
      } catch (RuntimeException e) {
        Toast.makeText(this, "Reconnect the DS folder", Toast.LENGTH_SHORT).show();
      }
    }
    for (android.content.UriPermission p : getContentResolver().getPersistedUriPermissions())
      if (p.isReadPermission() && p.getUri().getLastPathSegment().toLowerCase().endsWith(".nds"))
        paths.add(p.getUri());
    HashSet<String> seen = new HashSet<>();
    paths.removeIf(u -> !seen.add(u.getLastPathSegment()));
    String recent = getPreferences(0).getString("recent", "");
    paths.sort(Comparator.comparing((Uri u) -> !recent.equals(u.toString()))
            .thenComparing(u -> title(u), String.CASE_INSENSITIVE_ORDER));
    LinearLayout section = new LinearLayout(this);
    section.addView(text("Nintendo DS", 19, mint), new LinearLayout.LayoutParams(0, -1, 1));
    section.addView(
        text(paths.size() == 1 ? "1 game" : paths.size() + " games", 13, muted), -2, -1);
    box.addView(section, -1, dp(54));
    if (paths.isEmpty()) {
      TextView empty =
          text("Add a folder to build your library\nor open an individual .nds file.", 18, muted);
      empty.setGravity(Gravity.CENTER);
      box.addView(empty, new LinearLayout.LayoutParams(-1, 0, 1));
    } else
      box.addView(games, new LinearLayout.LayoutParams(-1, 0, 1));
    TextView guide = text("A   Play       •       Hold a game for file details", 13, muted);
    LinearLayout foot = new LinearLayout(this);
    foot.addView(guide, new LinearLayout.LayoutParams(0, -1, 1));
    foot.addView(text("Pixels inya pocket", 12, muted), -2, -1);
    box.addView(foot, -1, dp(34));
    games.setAdapter(new BaseAdapter() {
      public int getCount() {
        return paths.size();
      }
      public Uri getItem(int i) {
        return paths.get(i);
      }
      public long getItemId(int i) {
        return i;
      }
      public View getView(int i, View old, ViewGroup parent) {
        LinearLayout row = (LinearLayout) old;
        if (row == null) {
          row = new LinearLayout(DsActivity.this);
          row.setGravity(Gravity.CENTER_VERTICAL);
          row.setLayoutParams(new AbsListView.LayoutParams(-1, dp(73)));
          row.setPadding(dp(12), 0, dp(10), 0);
          row.setBackground(selectable());
          ImageView icon = new ImageView(DsActivity.this);
          icon.setBackground(tile(ink, ink, 10));
          icon.setPadding(dp(5), dp(5), dp(5), dp(5));
          row.addView(icon, dp(50), dp(50));
          LinearLayout labels = new LinearLayout(DsActivity.this);
          labels.setOrientation(LinearLayout.VERTICAL);
          labels.setPadding(dp(12), 0, 0, 0);
          labels.setGravity(Gravity.CENTER_VERTICAL);
          TextView game = text("", 15, Color.WHITE);
          game.setMaxLines(2);
          game.setEllipsize(android.text.TextUtils.TruncateAt.END);
          labels.addView(game);
          TextView sub = text("", 12, muted);
          sub.setPadding(0, dp(4), 0, 0);
          labels.addView(sub);
          row.addView(labels, new LinearLayout.LayoutParams(0, -1, 1));
        }
        Uri u = getItem(i);
        String name = filename(u);
        artwork(u, (ImageView) row.getChildAt(0));
        LinearLayout labels = (LinearLayout) row.getChildAt(1);
        ((TextView) labels.getChildAt(0)).setText(title(u));
        TextView sub = (TextView) labels.getChildAt(1);
        boolean last = recent.equals(u.toString());
        String region = name.contains("(USA, Europe)")     ? "USA / Europe"
            : name.contains("(U)") || name.contains("(US") ? "USA"
            : name.contains("(E")                          ? "Europe"
                                                           : "Nintendo DS";
        sub.setText(last ? "Last played" : region);
        sub.setTextColor(last ? mint : muted);
        return row;
      }
    });
    games.setOnItemLongClickListener((a, v, i, id) -> {
      Uri u = paths.get(i);
      new AlertDialog.Builder(this)
          .setTitle(title(u))
          .setMessage(filename(u))
          .setPositiveButton("Play", (d, w) -> open(u))
          .setNegativeButton("Close", null)
          .show();
      return true;
    });
    games.setOnItemClickListener((a, v, i, id) -> open(paths.get(i)));
    setContentView(box);
    if (!paths.isEmpty()) {
      games.setFocusedByDefault(true);
      games.setId(View.generateViewId());
      for(int i=0;i<actions.getChildCount();++i)actions.getChildAt(i).setNextFocusDownId(games.getId());
      games.post(() -> {
        if(!games.isAttachedToWindow())return;
        games.requestFocusFromTouch();
        games.setSelection(0);
      });
    }
  }
  @Override
  protected void onActivityResult(int r, int result, Intent data) {
    super.onActivityResult(r, result, data);
    if ((r == 31 || r == 32) && result == RESULT_OK && data != null) {
      Uri uri = data.getData();
      try {
        getContentResolver().takePersistableUriPermission(
            uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
      } catch (SecurityException ignored) {
      }
      if (r == 32)
        library();
      else
        open(uri);
    }
  }
  void open(Uri uri) {
    if (screen != null || starting)
      return;
    starting = true;
    LinearLayout loading = new LinearLayout(this);
    loading.setOrientation(LinearLayout.VERTICAL);
    loading.setGravity(Gravity.CENTER);
    loading.setBackgroundColor(ink);
    ImageView icon = new ImageView(this);
    artwork(uri, icon);
    loading.addView(icon, dp(72), dp(72));
    loading.addView(text(title(uri), 22, Color.WHITE), -2, dp(52));
    loading.addView(text("Opening game…", 15, mint));
    setContentView(loading);
    loading.postOnAnimation(() -> loading.post(() -> {
      starting = false;
      if (isFinishing() || isDestroyed())
        return;
      if (paused) {
        library();
        return;
      }
      launch(uri);
    }));
  }
  boolean starting;
  void launch(Uri uri) {
    String name = new File(uri.getLastPathSegment()).getName();
    try (ParcelFileDescriptor fd = getContentResolver().openFileDescriptor(uri, "r")) {
      if (!name.toLowerCase(Locale.ROOT).endsWith(".nds"))
        throw new IOException("Choose an .nds game");
      File root = new File(getFilesDir(), "nds");
      root.mkdirs();
      int rate = startGame(fd.getFd(), root.toString(), name);
      if (rate <= 0)
        throw new IOException("Check the DS file and save size");
      int min = AudioTrack.getMinBufferSize(
          rate, AudioFormat.CHANNEL_OUT_STEREO, AudioFormat.ENCODING_PCM_16BIT);
      track = new AudioTrack(AudioManager.STREAM_MUSIC, rate, AudioFormat.CHANNEL_OUT_STEREO,
          AudioFormat.ENCODING_PCM_16BIT, Math.max(min, 8192), AudioTrack.MODE_STREAM);
      track.play();
      playing = title(uri);
      getPreferences(0).edit().putString("recent", uri.toString()).apply();
      screen = new Screen();
      setContentView(screen);
      immersive();
    } catch (Exception e) {
      stopGame();
      Toast.makeText(this, "Cannot open " + name + " · " + e.getMessage(), Toast.LENGTH_LONG)
          .show();
      library();
    }
  }
  void closeGame() {
    if (screen == null)
      return;
    if (!saveGame())
      Toast.makeText(this, "DS save failed. Check available storage.", Toast.LENGTH_LONG).show();
    stopGame();
    track.release();
    screen.closePanel();
    screen = null;
    if (getIntent().getData() != null)
      finish();
    else
      library();
  }
  @Override
  protected void onPause() {
    isPausedForDisplay = paused = true;
    if (screen != null) {
      screen.closePanel();
      screen.reset();
      track.pause();
      saveGame();
    }
    super.onPause();
  }
  @Override
  protected void onResume() {
    super.onResume();
    isPausedForDisplay = paused = false;
    immersive();
    if (screen != null) {
      screen.updatePanel();
      track.play();
      screen.invalidate();
    }
  }
  @Override
  protected void onDestroy() {
    if (screen != null) {
      saveGame();
      stopGame();
      track.release();
      screen = null;
    }
    thumbnails.shutdownNow();
    super.onDestroy();
  }
  @Override
  public void onBackPressed() {
    if (screen == null) {
      super.onBackPressed();
      return;
    }
    paused = true;
    track.pause();
    screen.reset();
    Dialog dialog = new Dialog(this);
    dialog.requestWindowFeature(Window.FEATURE_NO_TITLE);
    LinearLayout card = new LinearLayout(this);
    card.setOrientation(LinearLayout.VERTICAL);
    card.setPadding(dp(20), dp(16), dp(20), dp(16));
    card.setBackground(tile(ink, 0xff334861, 18));
    card.addView(text("PAUSED   /   NINTENDO DS", 12, mint));
    TextView name = text(playing, 19, Color.WHITE);
    name.setMaxLines(1);
    name.setEllipsize(android.text.TextUtils.TruncateAt.END);
    card.addView(name, -1, dp(40));
    String[] labels = {"Resume", "Automatic layout", "Both screens", "Return to library"};
    for (int i = 0; i < 4; i++) {
      if (screen.lower != null && (i == 1 || i == 2)) continue;
      final int index = i;
      boolean current = !screen.manual && (i == 1 && !screen.both || i == 2 && screen.both);
      Button b = action(labels[i] + (current ? "    ✓" : ""));
      b.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
      if (current)
        b.setTextColor(mint);
      if (i == 3)
        b.setTextColor(0xffffb6aa);
      b.setOnClickListener(v -> {
        if (index == 3) {
          new AlertDialog.Builder(this)
              .setTitle("Leave this game?")
              .setMessage("Progress since your last in-game save will be lost.")
              .setPositiveButton("Leave",
                  (d, which) -> {
                    closeGame();
                    dialog.dismiss();
                  })
              .setNegativeButton("Cancel", null)
              .show();
          return;
        }
        if (index > 0) {
          screen.manual = false;
          screen.both = index == 2;
        }
        dialog.dismiss();
      });
      card.addView(b, -1, dp(44));
      card.addView(new View(this), 1, dp(6));
    }
    if (screen.lower != null) {
      Button mode = action("Screen mode   ·   " + (screen.dual ? "Dual" : "Auto"));
      mode.setOnClickListener(v -> HandheldDisplays.select(this, () -> {
        screen.clearTouches();
        screen.dual = HandheldDisplays.dual(this);
        screen.manual = false;
        dialog.dismiss();
      }));
      card.addView(mode, -1, dp(44));
    }
    Button controls = action(getString(R.string.controller_visibility));
    controls.setOnClickListener(v -> {
      EmulationMenuSettings settings = EmulationMenuSettings.INSTANCE;
      new AlertDialog.Builder(this)
          .setTitle(R.string.controller_visibility)
          .setSingleChoiceItems(new String[] {getString(R.string.auto),
              getString(R.string.controller_always_show), getString(R.string.controller_always_hide)},
              settings.getControllerVisibility().ordinal(), (picker, index) -> {
                settings.setControllerVisibility(ControllerVisibility.values()[index]);
                if (screen != null) screen.updateControls();
                picker.dismiss();
              }).show();
    });
    card.addView(controls, -1, dp(44));
    ScrollView scroll = new ScrollView(this);
    scroll.addView(card);
    dialog.setContentView(scroll);
    dialog.getWindow().setBackgroundDrawableResource(android.R.color.transparent);
    dialog.setOnDismissListener(d -> {
      paused = false;
      immersive();
      if (screen != null) {
        track.play();
        screen.invalidate();
      }
    });
    dialog.setOnKeyListener((d,key,event)->{
      if(key!=KeyEvent.KEYCODE_BUTTON_THUMBR && key!=KeyEvent.KEYCODE_BUTTON_B)return false;
      if(event.getAction()==KeyEvent.ACTION_DOWN && event.getRepeatCount()==0)dialog.dismiss();
      return true;
    });
    dialog.show();
    dialog.getWindow().setLayout(
        Math.min(dp(370), getResources().getDisplayMetrics().widthPixels - dp(24)), -2);
  }
  @Override
  public boolean dispatchKeyEvent(KeyEvent e) {
    if (screen == null && !paused && e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_A) {
      if (e.getAction() == KeyEvent.ACTION_DOWN && e.getRepeatCount() == 0
          && getCurrentFocus() != null) {
        View current = getCurrentFocus();
        if (current instanceof GridView) {
          GridView list = (GridView) current;
          int pos = list.getSelectedItemPosition();
          if (pos < 0)
            pos = 0;
          if (list.getCount() > 0)
            open((Uri) list.getItemAtPosition(pos));
        } else
          current.performClick();
      }
      return true;
    }
    if (screen == null || paused)
      return super.dispatchKeyEvent(e);
    int code = e.getKeyCode();
    boolean press = e.getAction() == 0;
    if (code == 106 || code == 107) {
      if (press && e.getRepeatCount() == 0) {
        if (code == 106)
          screen.toggle();
        else
          onBackPressed();
      }
      return true;
    }
    int i = 0;
    for (int k : Screen.codes) {
      if (k == code) {
        if (press) {
          screen.pad |= 1 << i;
          screen.latch |= 1 << i;
        } else
          screen.pad &= ~(1 << i);
        return true;
      }
      i++;
    }
    return super.dispatchKeyEvent(e);
  }
  @Override
  public boolean dispatchGenericMotionEvent(MotionEvent e) {
    if (screen == null || paused || !e.isFromSource(InputDevice.SOURCE_JOYSTICK))
      return super.dispatchGenericMotionEvent(e);
    float x = e.getAxisValue(0) + e.getAxisValue(15), y = e.getAxisValue(1) + e.getAxisValue(16);
    screen.stick = (x < -.5 ? 64 : x > .5 ? 128 : 0) | (y < -.5 ? 16 : y > .5 ? 32 : 0);
    screen.dx = (int) (e.getAxisValue(11) * 5);
    screen.dy = (int) (e.getAxisValue(14) * 5);
    screen.trigger = e.getAxisValue(18) > .5;
    return true;
  }
  final class Screen extends View implements InputManager.InputDeviceListener {
    final InputManager devices = getSystemService(InputManager.class);
    final DisplayManager displays = getSystemService(DisplayManager.class);
    Presentation panel;
    View lower;
    boolean dual = HandheldDisplays.dual(DsActivity.this);
    boolean split(int frame) { return dual || (frame & 15) == 2; }
    final Rect lowerSource = new Rect(0, 192, 256, 384);
    final DisplayManager.DisplayListener displayChanges = new DisplayManager.DisplayListener() {
      public void onDisplayAdded(int id) { updatePanel(); }
      public void onDisplayRemoved(int id) { updatePanel(); }
      public void onDisplayChanged(int id) { updatePanel(); }
    };

    void closePanel() {
      Presentation old = panel;
      panel = null;
      lower = null;
      if (old != null) {
        clearTouches();
        bottom.setEmpty();
        old.dismiss();
      }
    }

    void updatePanel() {
      if (!HandheldDisplays.rgds || screen != this || !isAttachedToWindow() ||
          DsActivity.this.isFinishing() || DsActivity.this.isDestroyed() || DsActivity.this.isPausedForDisplay)
        return;
      Display target = null;
      for (Display d : displays.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION)) {
        if (HandheldDisplays.isPair(getDisplay(), d)) {
          target = d;
          break;
        }
      }
      if (panel != null && panel.isShowing() && target != null &&
          panel.getDisplay().getDisplayId() == target.getDisplayId()) return;
      closePanel();
      if (target == null) return;
      Presentation next = new Presentation(DsActivity.this, target);
      next.getWindow().addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE |
          WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
      View touchView = new View(next.getContext()) {
        @Override protected void onDraw(Canvas canvas) {
          if (lower != this) return;
          canvas.drawColor(Color.BLACK);
          if (!split(lastFrame)) {
            drawScreens(canvas, lastFrame, true);
            return;
          }
          fit(bottom, 0, 0, getWidth(), getHeight());
          canvas.drawBitmap(bitmap, lowerSource, bottom, null);
          drawCursor(canvas);
        }
        @Override public boolean onTouchEvent(MotionEvent event) {
          if (lower != this || paused) return true;
          int kind = event.getActionMasked();
          if (kind == MotionEvent.ACTION_DOWN) {
            for (int slot = 0; slot < n; ++slot)
              if (boxes[slot].contains((int)event.getX(), (int)event.getY())) {
                action = slot;
                return true;
              }
          }
          if (kind == MotionEvent.ACTION_DOWN && bottom.contains((int)event.getX(), (int)event.getY())) {
            stylus = event.getPointerId(0);
            drag = tap = true;
          }
          int i = event.findPointerIndex(stylus);
          if (i >= 0 && !bottom.isEmpty()) setStylus(event.getX(i), event.getY(i));
          if (kind == MotionEvent.ACTION_CANCEL || kind == MotionEvent.ACTION_UP ||
              (kind == MotionEvent.ACTION_POINTER_UP && i == event.getActionIndex())) {
            stylus = -1;
            drag = false;
            if (kind == MotionEvent.ACTION_CANCEL) tap = false;
          }
          return true;
        }
      };
      next.setContentView(touchView);
      next.setOnDismissListener(d -> { if (panel == next) closePanel(); });
      try {
        next.show();
        clearTouches();
        action = -1;
        n = 0;
        bottom.setEmpty();
        panel = next;
        lower = touchView;
        invalidate();
      } catch (WindowManager.InvalidDisplayException | WindowManager.BadTokenException ex) {
        android.util.Log.w("Mono3DS", "Second DS screen unavailable", ex);
      }
    }

    void setStylus(float px, float py) {
      x = Math.max(0, Math.min(255, (int)((px - bottom.left) * 256 / bottom.width())));
      y = Math.max(0, Math.min(191, (int)((py - bottom.top) * 192 / bottom.height())));
    }
    final DsTouchPad controls = new DsTouchPad(getResources().getDisplayMetrics().density);
    boolean showControls;
    int stylus = -1, padPointers, touchLatch;

    @Override protected void onAttachedToWindow() {
      super.onAttachedToWindow();
      if (HandheldDisplays.rgds) {
        displays.registerDisplayListener(displayChanges, getHandler());
        updatePanel();
      }
      devices.registerInputDeviceListener(this, getHandler());
      updateControls();
    }
    @Override protected void onDetachedFromWindow() {
      if (HandheldDisplays.rgds) displays.unregisterDisplayListener(displayChanges);
      closePanel();
      devices.unregisterInputDeviceListener(this);
      reset();
      super.onDetachedFromWindow();
    }
    @Override protected void onSizeChanged(int w, int h, int oldW, int oldH) {
      controls.layout(w, h);
      clearTouches();
    }
    @Override public void onInputDeviceAdded(int id) { updateControls(); }
    @Override public void onInputDeviceChanged(int id) { updateControls(); }
    @Override public void onInputDeviceRemoved(int id) {
      reset();
      updateControls();
    }
    void updateControls() {
      boolean visible = EmulationMenuSettings.INSTANCE.getControllerVisibility()
          .visible(ControllerVisibility.connected(devices));
      if (visible != showControls) {
        showControls = visible;
        clearTouches();
        bottom.setEmpty();
        n = 0;
        invalidate();
      }
    }
    void clearTouches() {
      stylus = -1;
      padPointers = touchLatch = controls.held = 0;
      drag = tap = false;
    }

    static final int[] codes = {97, 100, 109, 108, 19, 20, 21, 22, 96, 99, 102, 103, 105};
    final Bitmap bitmap = Bitmap.createBitmap(256, 384, Bitmap.Config.ARGB_8888);
    final short[] samples = new short[8192];
    final Rect top = new Rect(), bottom = new Rect(), source = new Rect();
    final Rect[] boxes = {new Rect(), new Rect(), new Rect()};
    final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    final String[] yes = {"Yes", "No"},
                   topics = {"Control info", "Adventure info", "No info needed"};
    int latch, pad, stick, dx, dy, x = 128, y = 96, action = -1, cursor, n;
    boolean manual, both, drag, tap, trigger;
    Screen() {
      super(DsActivity.this);
      paint.setTextAlign(Paint.Align.CENTER);
      paint.setFakeBoldText(true);
    }
    void reset() {
      clearTouches();
      latch = pad = stick = dx = dy = 0;
      drag = trigger = tap = false;
      action = -1;
    }
    void toggle() {
      if (lower != null) return;
      manual = !manual;
      stylus = -1;
      drag = tap = false;
    }
    @Override
    public boolean onTouchEvent(MotionEvent e) {
      int kind = e.getActionMasked();
      if (lower != null && !showControls) return true;
      if (paused || kind == MotionEvent.ACTION_CANCEL) {
        clearTouches();
        return true;
      }
      int index = e.getActionIndex();
      int id = e.getPointerId(index);
      int inset = showControls ? controls.inset : 0;
      if (kind == MotionEvent.ACTION_DOWN || kind == MotionEvent.ACTION_POINTER_DOWN) {
        int px = (int) e.getX(index) - inset, py = (int) e.getY(index);
        if (showControls && (px < 0 || px >= getWidth() - 2 * inset)) {
          int key = controls.hit(e.getX(index), py);
          if (key == DsTouchPad.MENU) {
            DsActivity.this.onBackPressed();
            return true;
          }
          if (key == DsTouchPad.SCREEN) toggle();
          else padPointers |= 1 << id;
        } else {
          boolean selected = false;
          for (int i = 0; lower == null && i < n; i++)
            if (boxes[i].contains(px, py)) {
              action = i;
              selected = true;
              break;
            }
          if (lower == null && !selected && stylus == -1 && bottom.contains(px, py)) {
            stylus = id;
            tap = drag = true;
          }
        }
      }
      if (kind == MotionEvent.ACTION_UP || kind == MotionEvent.ACTION_POINTER_UP) {
        padPointers &= ~(1 << id);
        if (lower == null && stylus == id) {
          stylus = -1;
          drag = false;
        }
      }
      int held = 0;
      for (int i = 0; i < e.getPointerCount(); i++) {
        int pointer = e.getPointerId(i);
        if ((padPointers & (1 << pointer)) != 0)
          held |= controls.buttons(e.getX(i), e.getY(i));
        if (lower == null && pointer == stylus && !bottom.isEmpty())
          setStylus(e.getX(i) - inset, e.getY(i));
      }
      touchLatch |= held & ~controls.held;
      controls.held = held;
      return true;
    }
    void fit(Rect r, int x, int y, int w, int h) {
      int q = Math.min(w / 4, h / 3);
      int a = x + (w - 4 * q) / 2, b = y + (h - 3 * q) / 2;
      r.set(a, b, a + 4 * q, b + 3 * q);
    }
    @Override
    protected void onDraw(Canvas c) {
      if (screen != this)
        return;
      if (paused) {
        drawScreens(c, lastFrame);
        return;
      }
      boolean touch = drag;
      if (!bottom.isEmpty() && !drag) {
        x = Math.max(0, Math.min(255, x + dx));
        y = Math.max(0, Math.min(191, y + dy));
        touch = trigger || (pad & 4096) != 0;
        if (dx != 0 || dy != 0 || touch)
          cursor = 90;
      }
      int out = stepGame(bitmap, samples, ((pad | latch) & 4095) | stick | controls.held | touchLatch,
          (lower != null ? (dual ? 2 : 0) : manual ? 1 : both ? 2 : 0) | (touch ? 4 : 0) | (tap ? 8 : 0), x, y, action);
      action = -1;
      tap = false;
      latch = touchLatch = 0;
      if (out < 0) {
        post(() -> onBackPressed());
        return;
      }
      track.write(samples, 0, out >> 8, AudioTrack.WRITE_NON_BLOCKING);
      lastFrame = out;
      drawScreens(c, out);
      postInvalidateOnAnimation();
    }
    int lastFrame;
    void drawCursor(Canvas c) {
      if (cursor > 0) {
        cursor--;
        paint.setColor(0xffffffff);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(3);
        c.drawCircle(bottom.left + x * bottom.width() / 256,
            bottom.top + y * bottom.height() / 192, 8, paint);
        paint.setStyle(Paint.Style.FILL);
      }
    }
    void drawScreens(Canvas c, int out) {
      drawScreens(c, out, false);
    }
    void drawScreens(Canvas c, int out, boolean onBottom) {
      boolean paintControls = showControls && !onBottom;
      int inset = paintControls ? controls.inset : 0;
      int mode = out & 15, sel = (out >> 6) & 3, w = getWidth() - 2 * inset, h = getHeight();
      if (paintControls) {
        c.save();
        c.translate(inset, 0);
      }
      if (lower == null || onBottom) n = (out >> 4) & 3;
      c.drawColor(0xff0d141e);
      fit(top, 0, 0, w, h);
      if (lower != null && !onBottom) {
        if (split(out)) {
          n = 0;
          source.set(0, 0, 256, 192);
          c.drawBitmap(bitmap, source, top, null);
        } else c.drawColor(Color.BLACK);
        lower.invalidate();
        if (paintControls) {
          c.restore();
          controls.draw(c);
        }
        return;
      }
      bottom.setEmpty();
      if (mode == 1)
        bottom.set(top);
      if (mode == 2) {
        if (w * 3 > h * 4) {
          fit(top, 0, 0, w / 2, h);
          fit(bottom, w / 2, 0, w / 2, h);
        } else {
          fit(top, 0, 0, w, h / 2);
          fit(bottom, 0, h / 2, w, h / 2);
        }
      }
      if (mode == 5) {
        fit(bottom, 0, 0, w * 78 / 100, h * 78 / 100);
        bottom.offsetTo((w - bottom.width()) / 2, (h - bottom.height()) / 2);
      }
      if (mode == 3) {
        fit(bottom, 0, 0, w * 56 / 100, h * 56 / 100);
        bottom.offsetTo(w - bottom.width() - 6, h - bottom.height() - 6);
      }
      if (mode == 4) {
        fit(bottom, 0, h / 5, w, h * 4 / 5);
        top.set(bottom.left, bottom.top - bottom.height() / 4, bottom.right, bottom.top);
      }
      source.set(0, mode == 4 ? 144 : 0, 256, 192);
      if (mode != 1)
        c.drawBitmap(bitmap, source, top, null);
      if (!bottom.isEmpty()) {
        source.set(0, 192, 256, 384);
        c.drawBitmap(bitmap, source, bottom, null);
        drawCursor(c);
      }
      for (int i = 0; i < n; i++) {
        int row = top.height() / 10, b = top.top + row + i * (row + 5);
        Rect r = boxes[i];
        if (n == 3) {
          int col = (top.width() - 24) / 3;
          int left = top.left + 6 + i * (col + 6);
          r.set(left, top.bottom - row - 10, left + col, top.bottom - 10);
        } else
          r.set(top.right - top.width() * 42 / 100, b, top.right - 8, b + row);
        paint.setColor(i == sel ? 0xff087c87 : 0xffe1ebef);
        c.drawRoundRect(r.left, r.top, r.right, r.bottom, 12, 12, paint);
        paint.setTextSize(row * (n == 3 ? .30f : .4f));
        paint.setColor(i == sel ? Color.WHITE : 0xff173247);
        c.drawText((n == 2 ? yes : topics)[i], r.centerX(),
            r.centerY() + row * .14f, paint);
      }
      if (paintControls) {
        c.restore();
        controls.draw(c);
      }
    }
  }
}
