package dev.peach.core;

import android.media.AudioFormat;
import android.media.AudioRecord;
import android.media.AudioRecordingConfiguration;
import android.media.AudioManager;
import android.media.MediaRecorder;
import android.os.Handler;
import android.util.Base64;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.List;
import java.util.function.Consumer;
import org.json.JSONException;
import org.json.JSONObject;

// the microphone as single channel 16-bit samples, held until the app reads
// them: at most two seconds. a thread of its own fills them, the rest runs on
// the main thread.
final class PeachMicrophone extends AudioManager.AudioRecordingCallback {
  private final AudioRecord record;
  private final Handler main;
  private final Consumer<String> emit;
  private final Thread thread = new Thread(this::capture, "one-microphone");
  private final int sampleRate;
  private volatile boolean running = true;

  // a ring, guarded by this
  private final short[] samples;
  private int begin;
  private int count;
  private int dropped;
  private boolean announced;

  // emit gets ready, interrupted or failed on the main thread
  PeachMicrophone(Handler main, Consumer<String> emit) {
    this.main = main;
    this.emit = emit;
    record = new AudioRecord.Builder()
        .setAudioSource(MediaRecorder.AudioSource.MIC)
        // no sample rate, so it is the device's own
        .setAudioFormat(new AudioFormat.Builder()
            .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
            .setChannelMask(AudioFormat.CHANNEL_IN_MONO)
            .build())
        .setBufferSizeInBytes(48000)
        .build();
    sampleRate = record.getSampleRate();
    samples = new short[sampleRate * 2];
    record.registerAudioRecordingCallback(main::post, this);
    record.startRecording();
    if (record.getRecordingState() != AudioRecord.RECORDSTATE_RECORDING) {
      record.release();
      throw new IllegalStateException("the microphone did not start");
    }
    thread.start();
  }

  // a phone call, another app or the background takes the microphone away by
  // silencing it
  @Override public void onRecordingConfigChanged(List<AudioRecordingConfiguration> configurations) {
    for (AudioRecordingConfiguration configuration : configurations)
      if (running && configuration.isClientSilenced()) emit.accept("interrupted");
  }

  void stop() {
    if (!running) return;
    running = false;
    record.unregisterAudioRecordingCallback(this);
    record.stop();
    try {
      thread.join();
    } catch (InterruptedException impossible) {
      throw new IllegalStateException(impossible);
    }
    record.release();
  }

  synchronized JSONObject read() throws JSONException {
    ByteBuffer bytes = ByteBuffer.allocate(count * 2).order(ByteOrder.LITTLE_ENDIAN);
    for (int index = 0; index < count; index++) bytes.putShort(samples[(begin + index) % samples.length]);
    JSONObject value = new JSONObject()
        .put("samples", Base64.encodeToString(bytes.array(), Base64.NO_WRAP))
        .put("sampleRate", sampleRate).put("dropped", dropped);
    begin = count = dropped = 0;
    announced = false;
    return value;
  }

  private void capture() {
    short[] block = new short[sampleRate / 50];
    while (running) {
      int size = record.read(block, 0, block.length);
      if (size < 0) {
        if (running) main.post(() -> emit.accept("failed"));
        return;
      }
      if (append(block, size)) main.post(() -> emit.accept("ready"));
    }
  }

  private synchronized boolean append(short[] block, int size) {
    for (int index = 0; index < size; index++) {
      if (count == samples.length) {
        begin = (begin + 1) % samples.length;
        count--;
        dropped++;
      }
      samples[(begin + count++) % samples.length] = block[index];
    }
    if (announced || count < sampleRate / 20) return false;
    return announced = true;
  }
}
