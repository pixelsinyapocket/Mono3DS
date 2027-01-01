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
    try (ParcelFileDescriptor fd = resolver.openFileDescriptor(uri, "r")) {
      java.io.FileDescriptor f = fd.getFileDescriptor();
      byte[] bytes = new byte[576];
      android.system.Os.lseek(f, 104, 0);
      if (android.system.Os.read(f, bytes, 0, 4) != 4)
        return null;
      int offset =
          java.nio.ByteBuffer.wrap(bytes).order(java.nio.ByteOrder.LITTLE_ENDIAN).getInt();
      if (offset < 512 || offset > 536870912)
        return null;
      android.system.Os.lseek(f, offset, 0);
      if (android.system.Os.read(f, bytes, 0, 576) != 576)
        return null;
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
