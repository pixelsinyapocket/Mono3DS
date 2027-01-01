// Pixels inya pocket | GPL-3.0-or-later
package org.citra.citra_emu.activities;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;

// Side controls use the same libretro bit positions as DsActivity.Screen.codes.
final class DsTouchPad {
  private static final String[] LABELS = {
      "B", "Y", "Select", "Start", "▲", "▼", "◀", "▶", "A", "X", "L", "R", "Screen", "Menu"
  };
  static final int SCREEN = 12, MENU = 13;
  private final RectF[] bounds = new RectF[LABELS.length];
  private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
  private final float density;
  private float size;
  int inset;
  int held;

  DsTouchPad(float density) {
    this.density = density;
    for (int i = 0; i < bounds.length; i++) bounds[i] = new RectF();
    paint.setTextAlign(Paint.Align.CENTER);
    paint.setFakeBoldText(true);
  }

  private void place(int id, float x, float y, float width) {
    bounds[id].set(x - width / 2, y - size / 2, x + width / 2, y + size / 2);
  }

  void layout(int w, int h) {
    size = Math.min(56 * density, Math.min(w / 14f, h / 6.25f));
    inset = (int) Math.ceil(size * 3.4f);
    float l = inset / 2f, r = w - l, y = h - 3.05f * size;
    place(4, l, y - size, size);
    place(5, l, y + size, size);
    place(6, l - size, y, size);
    place(7, l + size, y, size);
    place(9, r, y - size, size);
    place(0, r, y + size, size);
    place(1, r - size, y, size);
    place(8, r + size, y, size);
    place(10, l, size * .75f, 2.4f * size);
    place(11, r, size * .75f, 2.4f * size);
    place(2, l - .78f * size, h - .78f * size, 1.5f * size);
    place(3, r + .78f * size, h - .78f * size, 1.5f * size);
    place(SCREEN, l + .78f * size, h - .78f * size, 1.5f * size);
    place(MENU, r - .78f * size, h - .78f * size, 1.5f * size);
  }

  int hit(float x, float y) {
    for (int i = 0; i < bounds.length; i++)
      if (bounds[i].contains(x, y)) return i;
    return -1;
  }

  int buttons(float x, float y) {
    float dx = (x - bounds[4].centerX()) / size;
    float dy = (y - bounds[6].centerY()) / size;
    if (Math.abs(dx) < 1.5f && Math.abs(dy) < 1.5f)
      return (dx < -.4f ? 64 : dx > .4f ? 128 : 0) | (dy < -.4f ? 16 : dy > .4f ? 32 : 0);
    int i = hit(x, y);
    return i >= 0 && i < SCREEN ? 1 << i : 0;
  }

  void draw(Canvas canvas) {
    for (int i = 0; i < bounds.length; i++) {
      RectF b = bounds[i];
      boolean pressed = (held & (1 << i)) != 0;
      float radius = size * (i == 0 || i == 1 || i == 8 || i == 9 ? .46f : .21f);
      float gap = .045f * size;
      paint.setColor(pressed ? 0xff63e6cc : 0xff243449);
      canvas.drawRoundRect(b.left + gap, b.top + gap, b.right - gap, b.bottom - gap,
          radius, radius, paint);
      paint.setColor(pressed ? 0xff0c1421 : 0xffeef5ff);
      paint.setTextSize(size * (LABELS[i].length() > 1 ? .30f : .44f));
      canvas.drawText(LABELS[i], b.centerX(), b.centerY() - (paint.ascent() + paint.descent()) / 2, paint);
    }
  }
}
