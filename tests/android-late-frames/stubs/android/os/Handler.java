package android.os;

public class Handler {
  public Handler(Looper looper) {}

  public static Handler createAsync(Looper looper) { return new Handler(looper); }

  public final boolean post(Runnable work) { return postDelayed(work, 0); }

  public final boolean postDelayed(Runnable work, long delay) {
    Phone.add(this, work, Phone.now + delay);
    return true;
  }

  public final void removeCallbacks(Runnable work) { Phone.remove(this, work); }
  public final void removeCallbacksAndMessages(Object token) { Phone.remove(this, null); }
}
