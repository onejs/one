package android.view;

import java.util.ArrayList;
import java.util.List;

/** Keeps what goes with the window's next draw. */
public final class AttachedSurfaceControl {
  public int asked;
  private List<SurfaceControl.Transaction> pending = new ArrayList<>();

  public boolean applyTransactionOnDraw(SurfaceControl.Transaction transaction) {
    asked++;
    return pending.add(transaction);
  }

  /** The window draws: the display takes these with its picture. */
  public List<SurfaceControl.Transaction> draw() {
    List<SurfaceControl.Transaction> drawn = pending;
    pending = new ArrayList<>();
    return drawn;
  }
}
