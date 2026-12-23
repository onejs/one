package dev.peach.core;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.SurfaceTexture;
import android.os.Build;
import android.os.Handler;
import android.view.Choreographer;
import android.view.PixelCopy;
import android.view.Surface;
import android.view.TextureView;
import android.view.View;
import android.view.Window;
import android.widget.FrameLayout;
import android.widget.ImageView;

public class SkinRippleCheck {
  private static final int VSYNC_MS = 8, RIPPLE_MS = 40;

  // what the window shows at each vsync: a skin by its letter, or ~ while one ripples away over the next
  public static void main(String[] args) {
    Build.VERSION.SDK_INT = 35;
    for (int vsyncs = 0; vsyncs < 5; vsyncs++) {
      Window.copyVsyncs = vsyncs;
      change();
      changeWhileCopied();
      changeWhileRippling();
      changeWhileAnimating();
      noCopy();
      closed();
    }
    noSurface();
    noAnimations();
    System.out.println("a new skin shows only through its ripple");
  }

  private static void change() {
    App app = new App();
    app.vsyncs(2);
    app.next = 'b';
    app.vsyncs(16);
    int still = 4 + Window.copyVsyncs;
    expect("a skin change", "a".repeat(still) + "~~~~~" + "b".repeat(18 - still - 5), app.seen());
    app.expectFrames();
  }

  private static void changeWhileCopied() {
    App app = new App();
    app.next = 'b';
    app.vsync();
    app.change('c');
    app.vsyncs(17);
    expectOrder("a second change at once", "a+~+c+", app);
    app.expectFrames();
  }

  private static void changeWhileRippling() {
    App app = new App();
    app.next = 'b';
    while (app.shown() != '~') app.vsync();
    app.next = 'c';
    app.vsyncs(20);
    expectOrder("a second change during the ripple", "a+~+c+", app);
    app.expectFrames();
  }

  private static void changeWhileAnimating() {
    App app = new App();
    app.animates = true;
    app.next = 'b';
    app.vsync();
    int before = app.ran;
    app.vsyncs(Window.copyVsyncs);
    if (app.ran != before) throw new AssertionError("the app draws frames its window keeps from the screen");
    app.vsyncs(12);
    expectOrder("a change during an animation", "a+~+b+", app);
  }

  private static void noCopy() {
    PixelCopy.result = PixelCopy.ERROR_SOURCE_NO_DATA;
    App app = new App();
    app.next = 'b';
    app.vsyncs(12);
    PixelCopy.result = PixelCopy.SUCCESS;
    expectOrder("a change Android gives no copy for", "a+b+", app);
    app.expectFrames();
  }

  private static void closed() {
    App app = new App();
    app.next = 'b';
    app.vsync();
    app.ripple.close();
    app.vsyncs(12);
    expectOrder("a change whose activity closes", "a+b+", app);
    if (app.root.getChildCount() > 0) throw new AssertionError("a closed activity ripples");
  }

  private static void noSurface() {
    App app = new App();
    app.window.hasSurface = false;
    app.next = 'b';
    app.vsyncs(6);
    expect("a change in a window with nothing to copy", "bbbbbb", app.seen());
    app.expectFrames();
  }

  private static void noAnimations() {
    ValueAnimator.enabled = false;
    App app = new App();
    app.next = 'b';
    app.vsyncs(6);
    ValueAnimator.enabled = true;
    expect("a change with animations off", "bbbbbb", app.seen());
    app.expectFrames();
  }

  // the activity around the ripple: its page changes the skin in a frame, and its GPU draws the ripple
  private static final class App implements PeachSkinRipple.Shader {
    final FrameLayout root = new FrameLayout(new Context());
    final PeachFrameLoop frames = new PeachFrameLoop(this::frame, null);
    final PeachSkinRipple ripple = new PeachSkinRipple(root, frames, this);
    final StringBuilder seen = new StringBuilder();
    final Window window;
    // the skin of the views, and the one the page changes to in its next frame
    char skin = 'a', next;
    boolean animates;
    private SurfaceTexture target;
    private boolean drawing;
    private long time;
    private int ran;

    App() {
      Choreographer.reset();
      Handler.messages.clear();
      window = new Window(root, 300, 200, this::picture);
      frames.setVisible(true);
    }

    void change(char to) {
      ripple.start(window, "", RIPPLE_MS);
      skin = to;
      root.invalidate();
    }

    private void frame(long now) {
      ran++;
      if (next != 0) change(next);
      next = 0;
      frames.schedule(ripple.step(now) || animates ? 0 : Double.NaN);
    }

    void vsync() {
      if (next != 0) frames.schedule(0);
      time += VSYNC_MS;
      Choreographer.getInstance().vsync(time);
      drawing = true;
      window.traverse();
      drawing = false;
      seen.append(window.shown);
      Handler.runMessages();
      window.render();
      Handler.runMessages();
    }

    void vsyncs(int count) {
      for (int vsync = 0; vsync < count; vsync++) vsync();
    }

    char shown() { return window.shown; }
    String seen() { return seen.toString(); }

    void expectFrames() {
      int before = ran;
      frames.schedule(0);
      vsync();
      if (ran != before + 1) throw new AssertionError("the app draws no more frames after a skin change");
    }

    private char picture() {
      if (root.getChildCount() == 0) return skin;
      FrameLayout cover = (FrameLayout) root.getChildAt(root.getChildCount() - 1);
      View top = cover.getChildAt(cover.getChildCount() - 1);
      if (top instanceof ImageView) return ((ImageView) top).image.skin;
      return ((TextureView) top).hasPicture() ? '~' : skin;
    }

    @Override public boolean prepare(Bitmap image, String source) { return true; }
    @Override public void setSurface(Surface surface) {
      target = surface.texture;
      frames.schedule(0);
    }
    @Override public boolean draw(float seconds) {
      if (drawing) throw new AssertionError("the ripple draws within the window's own draw");
      target.queueFrame();
      return true;
    }
    @Override public void release() { target = null; }
  }

  private static void expect(String what, String expected, String actual) {
    if (!expected.equals(actual)) throw new AssertionError(what + ": " + actual + ", expected " + expected);
  }

  private static void expectOrder(String what, String expected, App app) {
    if (!app.seen().matches(expected)) throw new AssertionError(what + ": " + app.seen() + ", expected " + expected);
  }
}
