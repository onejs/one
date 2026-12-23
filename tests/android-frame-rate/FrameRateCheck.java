package dev.peach.core;

import android.content.Context;
import android.os.Handler;
import android.view.Display;
import android.view.Window;
import java.util.Arrays;

public class FrameRateCheck {
  public static void main(String[] args) {
    asksWhileTheAppMoves();
    asksAgainAfterRest();
    asksForAHighRate();
    leavesASlowDisplayAlone();
    leavesOtherRatesAlone();
    System.out.println("a window asks for 120 Hz while its app moves, and for no rate once it rests");
  }

  private static void asksWhileTheAppMoves() {
    Window window = window(60, 120);
    PeachWindowRate rate = new PeachWindowRate(window);
    move(rate, 10_000);
    expect("a window whose app moves", 120, asked(window));
    expect("the layouts of 10 s of motion", 1, window.layouts());
    Handler.runUntil(Handler.now + 900);
    expect("a window whose app moved within the last second", 120, asked(window));
    Handler.runUntil(Handler.now + 200);
    expect("a window whose app rests", 0, asked(window));
    expect("the layouts of a motion and its rest", 2, window.layouts());
    Handler.runUntil(Handler.now + 10_000);
    expect("the layouts of a rest", 2, window.layouts());
  }

  private static void asksAgainAfterRest() {
    Window window = window(60, 120);
    PeachWindowRate rate = new PeachWindowRate(window);
    for (int motion = 0; motion < 5; motion++) {
      move(rate, 100);
      Handler.runUntil(Handler.now + 500);
    }
    expect("the layouts of motions half a second apart", 1, window.layouts());
    Handler.runUntil(Handler.now + 2_000);
    move(rate, 100);
    expect("a window whose app moves after a rest", 120, asked(window));
    rate.close();
    Handler.runUntil(Handler.now + 10_000);
    expect("the layouts of a window no longer in use", 3, window.layouts());
  }

  private static void asksForAHighRate() {
    asksFor(120, 60, 120);
    asksFor(120, 60, 90, 120, 144, 165);
    asksFor(120, 144, 120, 60);
    asksFor(119.88f, 59.94f, 119.88f, 144);
    asksFor(144, 60, 90, 165, 144);
    asksFor(90, 60, 90);
  }

  private static void leavesASlowDisplayAlone() {
    for (float[] rates : new float[][] {{60}, {60, 75}}) {
      Window window = window(rates);
      move(new PeachWindowRate(window), 10_000);
      Handler.runUntil(Handler.now + 10_000);
      expect("a display of " + Arrays.toString(rates) + " Hz", 0, asked(window));
      expect("the layouts it costs", 0, window.layouts());
      expect("the times a motion reads its modes", 1, window.getContext().getDisplay().reads());
    }
  }

  private static void leavesOtherRatesAlone() {
    Window window = new Window(new Context(new Display(
        new Display.Mode(1080, 2340, 60), new Display.Mode(1080, 2340, 90), new Display.Mode(1440, 3120, 120))));
    move(new PeachWindowRate(window), 100);
    expect("a display with a higher rate in another size", 90, asked(window));

    Window own = window(60, 120);
    PeachWindowRate rate = new PeachWindowRate(own);
    own.getAttributes().preferredRefreshRate = 60;
    move(rate, 100);
    Handler.runUntil(Handler.now + 10_000);
    expect("a window its app asks another rate with", 60, asked(own));
    own.getAttributes().preferredRefreshRate = 0;
    move(rate, 100);
    expect("a window its app no longer asks a rate with", 120, asked(own));
    own.getAttributes().preferredRefreshRate = 60;
    move(rate, 100);
    Handler.runUntil(Handler.now + 10_000);
    expect("a window its app asked another rate with as it moved", 60, asked(own));
    own.getAttributes().preferredRefreshRate = 0;
    move(rate, 100);
    expect("a window its app no longer asks a rate with after that", 120, asked(own));
  }

  private static void asksFor(float expected, float... rates) {
    Window window = window(rates);
    move(new PeachWindowRate(window), 100);
    expect("a display of " + Arrays.toString(rates) + " Hz", expected, asked(window));
  }

  private static void move(PeachWindowRate rate, long duration) {
    for (long end = Handler.now + duration; Handler.now < end; Handler.runUntil(Handler.now + 8)) rate.moved();
  }

  private static Window window(float... rates) {
    Display.Mode[] modes = new Display.Mode[rates.length];
    for (int index = 0; index < rates.length; index++) modes[index] = new Display.Mode(1080, 2340, rates[index]);
    return new Window(new Context(new Display(modes)));
  }

  private static float asked(Window window) { return window.getAttributes().preferredRefreshRate; }

  private static void expect(String what, float expected, float value) {
    if (Float.compare(value, expected) != 0) throw new AssertionError(what + ": " + value + ", expected " + expected);
  }
}
