package android.view;

import android.content.Context;
import java.util.ArrayList;
import java.util.List;

public class ViewGroup extends View {
  public static class LayoutParams {
    final int width, height;

    public LayoutParams(int width, int height) {
      this.width = width;
      this.height = height;
    }
  }

  private final List<View> children = new ArrayList<>();
  private boolean drawing;

  public ViewGroup(Context context) { super(context); }
  public int getChildCount() { return children.size(); }
  public View getChildAt(int index) { return children.get(index); }

  public void addView(View child, LayoutParams params) {
    child.params = params;
    children.add(child);
    if (window != null) child.attach(window);
    invalidate();
  }

  public void removeView(View child) {
    if (!children.remove(child)) return;
    // what Android 16 throws once it draws on past the lost child
    if (drawing) throw new IllegalStateException("dispatchDraw() lost a child while it drew them");
    if (window != null) child.detach();
    invalidate();
  }

  @Override void attach(Window next) {
    super.attach(next);
    for (View child : children) child.attach(next);
  }

  @Override void detach() {
    for (View child : children) child.detach();
    super.detach();
  }

  @Override protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
    for (View child : children) child.layout(child.params.width, child.params.height);
  }

  @Override protected void draw() {
    drawing = true;
    for (View child : new ArrayList<>(children)) child.draw();
    drawing = false;
  }
}
