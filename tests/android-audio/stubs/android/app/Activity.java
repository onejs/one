package android.app;
import android.content.Context;
import android.os.Looper;
public class Activity extends Context {
  public Context getApplicationContext() { return this; }
  public Looper getMainLooper() { return null; }
}
