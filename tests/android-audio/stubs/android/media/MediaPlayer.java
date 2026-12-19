package android.media;
import android.content.Context;
import android.net.Uri;
import java.util.Map;
public class MediaPlayer {
  public interface OnPreparedListener { void onPrepared(MediaPlayer player); }
  public interface OnCompletionListener { void onCompletion(MediaPlayer player); }
  public interface OnErrorListener { boolean onError(MediaPlayer player, int what, int extra); }
  public static MediaPlayer last;
  public static boolean failStart;
  public OnPreparedListener prepared;
  public MediaPlayer() { last = this; }
  public void setAudioAttributes(AudioAttributes value) {}
  public void setDataSource(String path) {}
  public void setDataSource(Context context, Uri uri) {}
  public void setDataSource(Context context, Uri uri, Map<String,String> headers) {}
  public void setLooping(boolean loop) {}
  public void setVolume(float left, float right) {}
  public void setOnPreparedListener(OnPreparedListener listener) { prepared = listener; }
  public void setOnCompletionListener(OnCompletionListener listener) {}
  public void setOnErrorListener(OnErrorListener listener) {}
  public void prepareAsync() {}
  public void start() { if (failStart) throw new IllegalStateException("injected failure"); }
  public boolean isPlaying() { return !failStart; }
  public int getCurrentPosition() { return 0; }
  public int getDuration() { return 100; }
  public PlaybackParams getPlaybackParams() { return null; }
  public void setPlaybackParams(PlaybackParams params) {}
}
