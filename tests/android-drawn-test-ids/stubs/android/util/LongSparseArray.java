package android.util;

import java.util.TreeMap;

public class LongSparseArray<E> implements Cloneable {
  private TreeMap<Long, E> values = new TreeMap<>();

  public E get(long key) { return values.get(key); }
  public void put(long key, E value) { values.put(key, value); }
  public void clear() { values.clear(); }
  @Override public LongSparseArray<E> clone() {
    LongSparseArray<E> copy = new LongSparseArray<>();
    copy.values = new TreeMap<>(values);
    return copy;
  }
}
