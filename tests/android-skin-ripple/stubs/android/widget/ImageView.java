package android.widget;

import android.content.Context;
import android.graphics.Bitmap;
import android.view.View;

public class ImageView extends View {
  public enum ScaleType { FIT_XY }

  public Bitmap image;

  public ImageView(Context context) { super(context); }
  public void setImageBitmap(Bitmap next) { image = next; }
  public void setScaleType(ScaleType type) {}
}
