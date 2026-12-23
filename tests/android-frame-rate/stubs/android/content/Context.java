package android.content;

import android.view.Display;

public class Context {
  private final Display display;

  public Context(Display display) { this.display = display; }
  public Display getDisplay() { return display; }
}
