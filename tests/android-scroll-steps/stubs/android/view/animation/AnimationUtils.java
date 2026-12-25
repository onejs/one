package android.view.animation;

public final class AnimationUtils {
  public static long now;

  private AnimationUtils() {}

  public static long currentAnimationTimeMillis() { return now; }
}
