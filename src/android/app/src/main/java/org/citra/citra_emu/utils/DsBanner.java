// Pixels inya pocket | GPL-3.0-or-later
package org.citra.citra_emu.utils;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;
import java.nio.charset.StandardCharsets;

public final class DsBanner {
  private DsBanner() {}

  private static void readAt(FileChannel file, long offset, ByteBuffer dest) throws IOException {
    while (dest.hasRemaining()) {
      if (file.read(dest, offset + dest.position()) <= 0)
        throw new IOException("Incomplete DS banner");
    }
  }

  public static byte[] read(FileChannel file, int relative, int size) throws IOException {
    ByteBuffer header = ByteBuffer.allocate(4).order(ByteOrder.LITTLE_ENDIAN);
    readAt(file, 0x68, header);
    int base = header.getInt(0);
    if (base < 512 || base > 536870912)
      throw new IOException("Invalid DS banner offset");
    ByteBuffer data = ByteBuffer.allocate(size);
    readAt(file, (long) base + relative, data);
    return data.array();
  }

  public static String title(FileChannel file) throws IOException {
    // English banner, then Japanese for games without English metadata.
    for (int offset : new int[] {0x340, 0x240}) {
      String raw = new String(read(file, offset, 256), StandardCharsets.UTF_16LE);
      int end = raw.indexOf('\0');
      if (end >= 0) raw = raw.substring(0, end);
      String[] lines = raw.replace("\r", "").split("\n", -1);
      if (lines.length > 3 || raw.indexOf('\uFFFD') >= 0) continue;
      String name = lines[0].trim();
      // Three-line banners put the subtitle in the middle and publisher last.
      if (lines.length == 3 && !lines[2].trim().isEmpty())
        name += " " + lines[1].trim();
      name = name.replaceAll("\\s+", " ").trim();
      if (!name.isEmpty() && !name.matches(".*\\p{Cntrl}.*")) return name;
    }
    return "";
  }

  public static String fallback(String filename) {
    String base = filename.replaceFirst("(?i)\\.nds$", "");
    String name = base.replaceFirst("^\\d{4}\\s*-\\s*", "")
        .replaceAll("(?:\\s*(?:\\([^()]*\\)|\\[[^\\]]*\\]))+$", "")
        .replace('_', ' ').trim().replaceFirst("^Pokemon(?: -)? ", "Pokémon ");
    return name.isEmpty() ? base : name;
  }
}
