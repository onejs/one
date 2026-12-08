package dev.peach.core;

import android.content.Context;
import android.view.MotionEvent;
import androidx.media3.common.MediaItem;
import androidx.media3.common.PlaybackException;
import androidx.media3.common.Player;
import androidx.media3.common.VideoSize;
import androidx.media3.common.util.UnstableApi;
import androidx.media3.exoplayer.ExoPlayer;
import androidx.media3.ui.AspectRatioFrameLayout;
import androidx.media3.ui.PlayerView;
import java.util.HashMap;
import java.util.function.BiConsumer;
import java.util.function.BooleanSupplier;
import org.json.JSONObject;

@UnstableApi
final class PeachVideoPlayer extends PeachMount.VideoView implements Player.Listener {
  private final PlayerView content;
  private final ExoPlayer player;
  private final Runnable takeNativeTouch;
  private final BooleanSupplier canStartTouch;
  private final BiConsumer<String, String> events;
  private final Runnable progress = this::reportPlayback;
  private String url;
  private long appliedRevision;
  private VideoSize reportedSize;
  private boolean firstFrame;
  private boolean closed;
  private int eventCount;
  private String reportedState;
  private long reportedPosition = -1;
  private long reportedDuration = -1;

  PeachVideoPlayer(Context context, Runnable takeNativeTouch,
                   BooleanSupplier canStartTouch, BiConsumer<String, String> events) {
    super(context);
    this.takeNativeTouch = takeNativeTouch;
    this.canStartTouch = canStartTouch;
    this.events = events;
    player = new ExoPlayer.Builder(context).build();
    player.addListener(this);
    content = new PlayerView(context);
    content.setPlayer(player);
    addView(content, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
  }

  @Override void configure(PeachMount.VideoProps props) {
    String fit = props.fit;
    content.setUseController("native".equals(fit));
    content.setResizeMode("cover".equals(fit)
        ? AspectRatioFrameLayout.RESIZE_MODE_ZOOM : AspectRatioFrameLayout.RESIZE_MODE_FIT);

    String next = props.url;
    if (!next.equals(url)) {
      url = next;
      reportedSize = null;
      reportedState = null;
      firstFrame = false;
      player.setMediaItem(MediaItem.fromUri(url));
      player.setPlayWhenReady(props.autoplay);
      player.prepare();
    }

    long revision = props.revision;
    if (revision > appliedRevision) {
      appliedRevision = revision;
      switch (props.command) {
        case "play":
          if (player.getPlaybackState() == Player.STATE_ENDED) player.seekTo(0);
          player.play();
          break;
        case "pause":
          player.pause();
          break;
        case "seek":
          player.seekTo(props.seekToMs);
          break;
      }
    }
  }

  @Override public void onEvents(Player player, Player.Events changes) {
    VideoSize size = player.getVideoSize();
    if (player.getPlaybackState() == Player.STATE_READY && !size.equals(reportedSize)) {
      reportedSize = size;
      emit("VideoReady", "width", size.width * size.pixelWidthHeightRatio, "height", size.height);
    }
    reportPlayback();
  }

  @Override public void onRenderedFirstFrame() {
    if (firstFrame) return;
    firstFrame = true;
    emit("FirstFrame");
  }

  @Override public void onPlayerError(PlaybackException error) {
    String message = error.getMessage();
    emit("VideoError", "message", message == null ? error.getErrorCodeName() : message);
  }

  private void reportPlayback() {
    removeCallbacks(progress);
    String state;
    if (player.getPlayerError() != null) state = "failed";
    else if (player.getPlaybackState() == Player.STATE_ENDED) state = "ended";
    else if (player.isPlaying()) state = "playing";
    else if (player.getPlaybackState() == Player.STATE_BUFFERING) state = "loading";
    else state = "paused";
    long position = Math.max(0, player.getCurrentPosition());
    long duration = Math.max(0, player.getDuration());
    if (!state.equals(reportedState) || position != reportedPosition || duration != reportedDuration) {
      reportedState = state;
      reportedPosition = position;
      reportedDuration = duration;
      emit("PlaybackStatus", "state", state, "positionMs", position, "durationMs", duration);
    }
    if (player.isPlaying()) postDelayed(progress, 500);
  }

  private void emit(String event, Object... fields) {
    HashMap<String, Object> payload = new HashMap<>();
    for (int index = 0; index < fields.length; index += 2)
      payload.put((String) fields[index], fields[index + 1]);
    payload.put("eventCount", ++eventCount);
    events.accept("onNativeVideoPlayer" + event, new JSONObject(payload).toString());
  }

  @Override public boolean dispatchTouchEvent(MotionEvent event) {
    if (event.getActionMasked() == MotionEvent.ACTION_DOWN && !canStartTouch.getAsBoolean())
      return false;
    boolean handled = super.dispatchTouchEvent(event);
    if (handled && event.getActionMasked() == MotionEvent.ACTION_DOWN) takeNativeTouch.run();
    return handled;
  }

  @Override public void onVisibilityAggregated(boolean visible) {
    super.onVisibilityAggregated(visible);
    if (!visible && !closed) player.pause();
  }

  @Override void close() {
    if (closed) return;
    closed = true;
    removeCallbacks(progress);
    player.removeListener(this);
    content.setPlayer(null);
    player.release();
  }
}
