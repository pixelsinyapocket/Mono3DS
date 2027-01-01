// Pixels inya pocket | GPL-3.0-or-later
package org.citra.citra_emu.utils;

import android.content.ContentResolver;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.net.Uri;
import android.os.ParcelFileDescriptor;

public final class DsIcon {
  private DsIcon() {}

  public static Bitmap read(ContentResolver resolver, Uri uri) {
    try (ParcelFileDescriptor.AutoCloseInputStream input =
             new ParcelFileDescriptor.AutoCloseInputStream(resolver.openFileDescriptor(uri, "r"))) {
      byte[] bytes = DsBanner.read(input.getChannel(), 0, 576);
      int[] colors = new int[1024];
      for (int i = 0; i < 1024; i++) {
        int x = i % 32, y = i / 32;
        int a = 32 + ((y / 8) * 4 + x / 8) * 32 + (y % 8) * 4 + x % 8 / 2;
        int index = (bytes[a] >> ((x % 2) * 4)) & 15;
        int b = 544 + index * 2, v = (bytes[b] & 255) | (bytes[b + 1] << 8);
        if (index != 0)
          colors[i] = Color.rgb(
              (v & 31) * 255 / 31, ((v >> 5) & 31) * 255 / 31, ((v >> 10) & 31) * 255 / 31);
      }
      return Bitmap.createBitmap(colors, 32, 32, Bitmap.Config.ARGB_8888);
    } catch (Exception ignored) {
      return null; // Some document providers cannot seek.
    }
  }
}
