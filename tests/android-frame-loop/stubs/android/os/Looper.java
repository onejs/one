package android.os;

public class Looper {
  private static final Looper MAIN = new Looper();
  // the thread the code under test runs on
  public static boolean onMainThread = true;

  public static Looper getMainLooper() { return MAIN; }
  public static Looper myLooper() { return onMainThread ? MAIN : null; }
}
