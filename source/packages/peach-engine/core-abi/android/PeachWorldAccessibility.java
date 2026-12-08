package dev.peach.core;

import android.graphics.Rect;
import android.os.Bundle;
import android.util.LongSparseArray;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.Button;
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat;
import androidx.customview.widget.ExploreByTouchHelper;
import java.nio.charset.StandardCharsets;
import java.util.List;
import java.util.function.LongSupplier;

final class PeachWorldAccessibility extends ExploreByTouchHelper {
  static final class Entity {
    final long id;
    final String label;
    final double x, y, width, height;

    Entity(long id, byte[] label, double x, double y, double width, double height) {
      this.id = id;
      this.label = new String(label, StandardCharsets.UTF_8);
      this.x = x;
      this.y = y;
      this.width = width;
      this.height = height;
    }

    Rect bounds(View view) {
      return new Rect((int) Math.floor(x * view.getWidth()), (int) Math.floor(y * view.getHeight()),
          (int) Math.ceil((x + width) * view.getWidth()), (int) Math.ceil((y + height) * view.getHeight()));
    }
  }

  private final View host;
  private final LongSupplier core;
  private final long node;
  private final LongSparseArray<Integer> handles = new LongSparseArray<>();
  private int nextId = 1;

  PeachWorldAccessibility(View host, LongSupplier core, long node) {
    super(host);
    this.host = host;
    this.core = core;
    this.node = node;
  }

  private int handle(long entity) {
    Integer existing = handles.get(entity);
    if (existing != null) return existing;
    int id = nextId++;
    handles.put(entity, id);
    return id;
  }

  private Entity entity(int virtualId) {
    for (Entity entity : read(core.getAsLong(), node))
      if (handle(entity.id) == virtualId) return entity;
    return null;
  }

  @Override protected int getVirtualViewAt(float x, float y) {
    for (Entity entity : read(core.getAsLong(), node))
      if (entity.bounds(host).contains((int) x, (int) y)) return handle(entity.id);
    return INVALID_ID;
  }

  @Override protected void getVisibleVirtualViews(List<Integer> result) {
    for (Entity entity : read(core.getAsLong(), node)) result.add(handle(entity.id));
  }

  @Override protected void onPopulateNodeForVirtualView(int id, AccessibilityNodeInfoCompat info) {
    Entity entity = entity(id);
    info.setClassName(Button.class.getName());
    info.setContentDescription(entity == null ? "" : entity.label);
    info.setBoundsInParent(entity == null ? new Rect() : entity.bounds(host));
    info.setEnabled(entity != null);
    info.setClickable(entity != null);
    if (entity != null) info.addAction(AccessibilityNodeInfo.ACTION_CLICK);
  }

  @Override protected boolean onPerformActionForVirtualView(int id, int action, Bundle args) {
    if (action != AccessibilityNodeInfo.ACTION_CLICK) return false;
    Entity entity = entity(id);
    return entity != null && activate(core.getAsLong(), node, entity.id);
  }

  static native Entity[] read(long core, long node);
  private static native boolean activate(long core, long node, long entity);
}
