package android.view;

import android.graphics.Bitmap;
import android.graphics.Rect;
import android.os.Handler;

// the render thread answers with the window's last frame some vsyncs after it is asked
public class PixelCopy {
  public static final int SUCCESS = 0, ERROR_SOURCE_NO_DATA = 3;
  public interface OnPixelCopyFinishedListener { void onPixelCopyFinished(int result); }

  public static int result = SUCCESS;

  public static void request(Window window, Rect rect, Bitmap image, OnPixelCopyFinishedListener listener,
      Handler handler) {
    if (!window.hasSurface) throw new IllegalArgumentException("Window doesn't have a backing surface!");
    window.afterCopy(() -> {
      image.skin = window.shown;
      int answer = result;
      handler.post(() -> listener.onPixelCopyFinished(answer));
    });
  }
}
