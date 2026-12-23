package dev.peach.core;

import android.content.Context;
import android.graphics.SurfaceTexture;
import android.view.TextureView;

public class StillPictureCheck {
  public static void main(String[] args) {
    if (shownAgain(new TextureView(new Context())))
      throw new AssertionError("Android's own TextureView keeps its picture, which it loses on a device");
    if (!shownAgain(new PeachTextureView(new Context())))
      throw new AssertionError("a still view is blank once its window shows again");
    System.out.println("a still PeachTextureView keeps its picture as its window stops and shows again");
  }

  // a dialog left for the home screen, whose view draws nothing new before it shows again
  private static boolean shownAgain(TextureView view) {
    view.setSurfaceTextureListener(new TextureView.SurfaceTextureListener() {
      @Override public void onSurfaceTextureAvailable(SurfaceTexture texture, int width, int height) {}
      @Override public void onSurfaceTextureSizeChanged(SurfaceTexture texture, int width, int height) {}
      @Override public boolean onSurfaceTextureDestroyed(SurfaceTexture texture) { return true; }
      @Override public void onSurfaceTextureUpdated(SurfaceTexture texture) {}
    });
    view.attach(300, 200);
    view.traverse();
    view.getSurfaceTexture().queueFrame();
    if (view instanceof PeachTextureView) ((PeachTextureView) view).frameQueued();
    view.traverse();
    if (!view.hasPicture()) throw new AssertionError("a view shows no picture before its window stops");
    view.stop();
    view.show();
    view.traverse();
    return view.hasPicture();
  }
}
