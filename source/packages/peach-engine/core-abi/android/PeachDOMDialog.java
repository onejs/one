package dev.peach.core;

import android.app.Dialog;
import android.content.Context;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.os.Build;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import androidx.core.view.WindowCompat;
import java.util.function.BiConsumer;

final class PeachDOMDialog extends PeachDOMPresentation {
  private Dialog window;
  private Props spec;
  PeachDOMDialog(PeachActivity activity, Context context, long inputRoot, BiConsumer<String, String> emit) {
    super(activity, context, inputRoot, emit);
  }

  @Override void apply(Props next) {
    spec = next;
    if (!next.open) {
      close();
      return;
    }
    if (window != null) return;
    Dialog presented = new Dialog(getContext()) {
      @Override public void cancel() { emitDismiss(spec); }
    };
    window = presented;
    presented.requestWindowFeature(Window.FEATURE_NO_TITLE);
    presented.setContentView(content);
    presented.setCanceledOnTouchOutside(false);
    Window nativeWindow = presented.getWindow();
    nativeWindow.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
    nativeWindow.clearFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND);
    WindowCompat.setDecorFitsSystemWindows(nativeWindow, false);
    nativeWindow.addFlags(WindowManager.LayoutParams.FLAG_DRAWS_SYSTEM_BAR_BACKGROUNDS);
    if (Build.VERSION.SDK_INT < 35) {
      nativeWindow.setStatusBarColor(Color.TRANSPARENT);
      nativeWindow.setNavigationBarColor(Color.TRANSPARENT);
    }
    Window page = activity.getWindow();
    WindowCompat.getInsetsController(nativeWindow, nativeWindow.getDecorView()).setAppearanceLightStatusBars(
        WindowCompat.getInsetsController(page, page.getDecorView()).isAppearanceLightStatusBars());
    if (Build.VERSION.SDK_INT >= 30) {
      // the page lays out over the whole screen, as the activity's own window does
      WindowManager.LayoutParams attributes = nativeWindow.getAttributes();
      attributes.setFitInsetsTypes(0);
      attributes.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
      nativeWindow.setAttributes(attributes);
    }
    presented.show();
    nativeWindow.setLayout(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT);
  }

  @Override void close() {
    if (window == null) return;
    Dialog dismissed = window;
    window = null;
    dismissed.dismiss();
    if (content.getParent() instanceof ViewGroup)
      ((ViewGroup) content.getParent()).removeView(content);
  }
}
