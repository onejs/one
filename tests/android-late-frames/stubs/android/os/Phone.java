package android.os;

import java.util.ArrayList;
import java.util.Comparator;
import java.util.List;

/** The main thread's messages, on a clock that only work and waiting move. */
public final class Phone {
  /** ms between two vsyncs, which fall on its multiples. */
  public static final long REFRESH = 10;
  public static long now;

  record Message(Object owner, Runnable work, long when) {}

  private static final List<Message> messages = new ArrayList<>();

  private Phone() {}

  public static void reset() {
    now = 0;
    messages.clear();
  }

  static void add(Object owner, Runnable work, long when) { messages.add(new Message(owner, work, when)); }

  static void remove(Object owner, Runnable work) {
    messages.removeIf(message -> message.owner == owner && (work == null || message.work == work));
  }

  /** Runs what comes due before a time, each message after the ones it was posted behind. */
  public static void runUntil(long time) {
    while (true) {
      Message next = messages.stream().min(Comparator.comparingLong(Message::when)).orElse(null);
      if (next == null || next.when >= time) break;
      messages.remove(next);
      now = Math.max(now, next.when);
      next.work.run();
    }
    now = Math.max(now, time);
  }
}
