package android.view;

import java.util.ArrayList;
import java.util.List;

public class ViewGroup extends View {
  private final List<View> children = new ArrayList<>();

  public int getChildCount() { return children.size(); }
  public View getChildAt(int index) { return children.get(index); }
  public void addView(View child) {
    child.parent = this;
    children.add(child);
  }
}
