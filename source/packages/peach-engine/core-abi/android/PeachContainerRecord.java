package dev.peach.core;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.Map;

final class PeachContainerRecord {
  private final byte[] bytes;
  private final ByteBuffer fields;
  private int text;

  PeachContainerRecord(byte[] bytes) {
    if (bytes.length < 8) throw invalid();
    this.bytes = bytes;
    fields = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
    fields.getInt();
    int count = fields.getInt();
    if (count < 0 || count > fields.remaining() / Double.BYTES) throw invalid();
    text = fields.position() + count * Double.BYTES;
    fields.limit(text);
  }

  double number() {
    if (!fields.hasRemaining()) throw invalid();
    return fields.getDouble();
  }

  boolean flag() { return number() != 0; }

  int count() {
    double value = number();
    if (!(value >= 0 && value <= fields.remaining() / Double.BYTES) || value != (int) value)
      throw invalid();
    return (int) value;
  }

  String string() {
    double length = number();
    if (length == -1) return null;
    if (!(length >= 0 && length <= bytes.length - text) || length != (int) length)
      throw invalid();
    String value = new String(bytes, text, (int) length, StandardCharsets.UTF_8);
    text += (int) length;
    return value;
  }

  String string(String fallback) {
    String value = string();
    return value == null ? fallback : value;
  }

  Integer color() {
    double value = number();
    if (Double.isNaN(value)) return null;
    if (value == -2) {
      string();
      return null;
    }
    if (!(value >= 0 && value <= 0xffffffffL) || value != (long) value) throw invalid();
    return (int) (long) value;
  }

  int color(int fallback) {
    Integer value = color();
    return value == null ? fallback : value;
  }

  Map<String, Object> properties() {
    int count = count();
    Map<String, Object> result = new LinkedHashMap<>();
    for (int index = 0; index < count; index++) {
      String name = string();
      if (name == null) throw invalid();
      result.put(name, property());
    }
    return result;
  }

  private Object property() {
    double type = number();
    if (type != (int) type) throw invalid();
    switch ((int) type) {
      case 0: return null;
      case 1: return flag();
      case 2: return number();
      case 3: return string();
      case 4: {
        int count = count();
        ArrayList<Object> entries = new ArrayList<>(count);
        for (int index = 0; index < count; index++) entries.add(property());
        return entries;
      }
      case 5: return properties();
      default: throw invalid();
    }
  }

  private static IllegalArgumentException invalid() {
    return new IllegalArgumentException("Invalid Android container record");
  }
}
