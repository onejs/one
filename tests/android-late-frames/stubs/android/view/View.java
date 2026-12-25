package android.view;

public class View {
  private final ViewTreeObserver observer = new ViewTreeObserver();
  private final AttachedSurfaceControl surface = new AttachedSurfaceControl();

  public ViewTreeObserver getViewTreeObserver() { return observer; }
  public AttachedSurfaceControl getRootSurfaceControl() { return surface; }
}
