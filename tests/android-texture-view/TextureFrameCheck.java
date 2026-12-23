package dev.peach.core;

import android.content.Context;
import android.graphics.SurfaceTexture;
import android.os.Handler;
import android.view.TextureView;
import android.view.View;

public class TextureFrameCheck {
  private static final int VSYNCS = 12;
  private static final String EVERY = "TTTTTTTTTTTT", NONE = "............";

  public static void main(String[] args) {
    // the stubs lose every other frame of Android's own TextureView, as a device does
    expect("frames only the SurfaceTexture announces", ".T.T.T.T.T.T", vsyncs(plain(), () -> {}));
    expect("shader frames only a late message announces", "..T.T.T.T.T.", shaderVsyncs(plain(), () -> {}));

    PeachTextureView view = laidOut();
    expect("frames told as they are queued", EVERY, vsyncs(view, view::frameQueued));
    if (view.isDirty()) throw new AssertionError("a frame the traversal drew is drawn again");
    view.setVisibility(View.INVISIBLE);
    view.traverse();
    expect("frames of a hidden view", NONE, vsyncs(view, view::frameQueued));
    view.setVisibility(View.VISIBLE);
    expect("frames of the view shown again", EVERY, vsyncs(view, view::frameQueued));

    PeachTextureView shader = laidOut();
    expect("shader frames told in the next vsync", ".TTTTTTTTTTT", shaderVsyncs(shader, shader::frameQueued));

    new PeachTextureView(new Context()).frameQueued();
    System.out.println("Android draws every frame a PeachTextureView is given");
  }

  private static TextureView plain() {
    TextureView view = new TextureView(new Context());
    view.setSurfaceTexture(new SurfaceTexture(false));
    view.traverse();
    return view;
  }

  private static PeachTextureView laidOut() {
    PeachTextureView view = new PeachTextureView(new Context());
    boolean[] available = {false};
    view.setSurfaceTextureListener(new TextureView.SurfaceTextureListener() {
      @Override public void onSurfaceTextureAvailable(SurfaceTexture texture, int width, int height) {
        available[0] = texture == view.getSurfaceTexture() && width == 300 && height == 200;
      }
      @Override public void onSurfaceTextureSizeChanged(SurfaceTexture texture, int width, int height) {}
      @Override public boolean onSurfaceTextureDestroyed(SurfaceTexture texture) { return true; }
      @Override public void onSurfaceTextureUpdated(SurfaceTexture texture) {}
    });
    view.layout(0, 0, 300, 200);
    if (!available[0]) throw new AssertionError("a laid out view gives the GPU no SurfaceTexture");
    view.traverse();
    return view;
  }

  // a vsync runs One's frame callback, the window's traversal, then the messages posted meanwhile
  private static String vsyncs(TextureView view, Runnable frameQueued) {
    StringBuilder drawn = new StringBuilder();
    for (int vsync = 0; vsync < VSYNCS; vsync++) {
      view.getSurfaceTexture().queueFrame();
      frameQueued.run();
      drawn.append(view.traverse() ? 'T' : '.');
      Handler.runMessages();
    }
    return drawn.toString();
  }

  // a shader's worker queues once the window has drawn, and while the main thread is busy the message
  // that announces its frame waits until after the next traversal
  private static String shaderVsyncs(TextureView view, Runnable frameQueued) {
    StringBuilder drawn = new StringBuilder();
    for (int vsync = 0; vsync < VSYNCS; vsync++) {
      frameQueued.run();
      drawn.append(view.traverse() ? 'T' : '.');
      Handler.runMessages();
      view.getSurfaceTexture().queueFrame();
    }
    return drawn.toString();
  }

  private static void expect(String what, String expected, String drawn) {
    if (!expected.equals(drawn))
      throw new AssertionError(what + ": the traversals drew " + drawn + ", expected " + expected);
  }
}
