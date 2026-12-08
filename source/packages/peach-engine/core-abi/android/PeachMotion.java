package dev.peach.core;

import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.SystemClock;
import android.util.SparseArray;
import java.util.function.BiConsumer;
import org.json.JSONException;
import org.json.JSONObject;

final class PeachMotion {
  private static final String[] NAMES = {"accelerometer", "gyroscope", "magnetometer", "deviceMotion"};
  private static final int[][] TYPES = {
    {Sensor.TYPE_ACCELEROMETER},
    {Sensor.TYPE_GYROSCOPE},
    {Sensor.TYPE_MAGNETIC_FIELD},
    {Sensor.TYPE_LINEAR_ACCELERATION, Sensor.TYPE_GRAVITY, Sensor.TYPE_GYROSCOPE,
      Sensor.TYPE_GAME_ROTATION_VECTOR}
  };

  private final SensorManager manager;
  private final BiConsumer<String, String> emit;
  private final SparseArray<Stream> streams = new SparseArray<>();
  private final double bootMs = System.currentTimeMillis() - SystemClock.elapsedRealtimeNanos() / 1_000_000.0;
  private HandlerThread worker;

  PeachMotion(SensorManager manager, BiConsumer<String, String> emit) {
    this.manager = manager;
    this.emit = emit;
  }

  int availability() {
    int mask = 0;
    for (int index = 0; index < TYPES.length; index++) {
      if (available(index)) mask |= 1 << index;
    }
    return mask;
  }

  private boolean available(int index) {
    for (int type : TYPES[index]) {
      if (manager.getDefaultSensor(type) == null) return false;
    }
    return true;
  }

  void call(String method, JSONObject options, BiConsumer<String, String> reply) throws JSONException {
    int id = options.getInt("id");
    switch (method) {
      case "listen": {
        String name = options.getString("sensor");
        double interval = options.getDouble("intervalMs");
        int index = java.util.Arrays.asList(NAMES).indexOf(name);
        if (index < 0 || !Double.isFinite(interval) || interval < 0 || interval > 1000) {
          reply.accept(null, "E_MOTION_INPUT: Motion.addListener: invalid sensor or interval");
          return;
        }
        if (!available(index)) {
          reply.accept(null, "E_MOTION_UNAVAILABLE: Motion.addListener: " + name + " is unavailable on this device");
          return;
        }
        if (streams.get(id) != null) {
          reply.accept(null, "E_MOTION_STREAM: Motion.addListener: duplicate subscription");
          return;
        }
        if (worker == null) {
          worker = new HandlerThread("one.motion");
          worker.start();
        }
        Stream stream = new Stream(id, index, interval);
        streams.put(id, stream);
        Handler handler = new Handler(worker.getLooper());
        for (int type : TYPES[index]) {
          Sensor sensor = manager.getDefaultSensor(type);
          int period = interval == 0 ? SensorManager.SENSOR_DELAY_FASTEST
              : Math.max(sensor.getMinDelay(), (int) Math.ceil(interval * 1000));
          if (!manager.registerListener(stream, sensor, period, handler)) {
            remove(id);
            reply.accept(null, "E_MOTION_STREAM: Motion.addListener: sensor registration failed");
            return;
          }
        }
        break;
      }
      case "unlisten":
        remove(id);
        break;
      default:
        reply.accept(null, "E_NATIVE_SOURCE: Unknown Motion method");
        return;
    }
    reply.accept("null", null);
  }

  private void remove(int id) {
    Stream stream = streams.get(id);
    if (stream == null) return;
    manager.unregisterListener(stream);
    streams.remove(id);
    if (streams.size() == 0) {
      worker.quitSafely();
      worker = null;
    }
  }

  void close() {
    while (streams.size() > 0) remove(streams.keyAt(0));
  }

  private static JSONObject vector(double x, double y, double z) throws JSONException {
    return new JSONObject().put("x", x).put("y", y).put("z", z);
  }

  private final class Stream implements SensorEventListener {
    private final String channel;
    private final int sensor;
    private final long intervalNs;
    private final float[] quaternion = new float[4];
    private JSONObject gravity, rotation, attitude;
    private long lastNs;

    Stream(int id, int sensor, double interval) {
      this.channel = "@one/Motion/" + id;
      this.sensor = sensor;
      this.intervalNs = (long) (interval * 1_000_000);
    }

    @Override public void onAccuracyChanged(Sensor changed, int accuracy) {}

    @Override public void onSensorChanged(SensorEvent event) {
      int type = event.sensor.getType();
      double scale = type == Sensor.TYPE_ACCELEROMETER || type == Sensor.TYPE_LINEAR_ACCELERATION ||
          type == Sensor.TYPE_GRAVITY ? -SensorManager.GRAVITY_EARTH : 1;
      try {
        JSONObject value = vector(event.values[0] / scale, event.values[1] / scale, event.values[2] / scale);
        if (sensor == 3) {
          switch (type) {
            case Sensor.TYPE_GRAVITY: gravity = value; return;
            case Sensor.TYPE_GYROSCOPE: rotation = value; return;
            case Sensor.TYPE_GAME_ROTATION_VECTOR: {
              SensorManager.getQuaternionFromVector(quaternion, event.values);
              double w = quaternion[0], x = quaternion[1], y = quaternion[2], z = quaternion[3];
              attitude = vector(Math.atan2(2 * (w*x + y*z), 1 - 2 * (x*x + y*y)),
                  Math.asin(Math.max(-1, Math.min(1, 2 * (w*y - z*x)))),
                  Math.atan2(2 * (w*z + x*y), 1 - 2 * (y*y + z*z)));
              return;
            }
          }
          if (gravity == null || rotation == null || attitude == null) return;
        }
        if (lastNs != 0 && event.timestamp - lastNs < intervalNs) return;
        lastNs = event.timestamp;
        JSONObject reading = new JSONObject().put("sensor", NAMES[sensor])
            .put("timestampMs", bootMs + event.timestamp / 1_000_000.0).put("value", value);
        if (sensor == 3) reading.put("gravity", gravity).put("rotationRate", rotation)
            .put("attitude", attitude).put("userAcceleration", value);
        emit.accept(channel, reading.toString());
      } catch (JSONException invalidReading) {
        // android can publish nonfinite values while a sensor is calibrating.
      }
    }
  }
}
