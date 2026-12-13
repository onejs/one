package dev.peach.core;

import android.app.job.JobInfo;
import android.app.job.JobParameters;
import android.app.job.JobScheduler;
import android.app.job.JobService;
import android.content.ComponentName;
import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.PersistableBundle;
import java.util.Arrays;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.UUID;
import java.util.function.BiConsumer;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

// One.BackgroundTasks on JobScheduler: each configured identifier is one
// persisted job, and a run reaches the handlers in the app's JS runtime. a job in
// a process without one starts it headless, as iOS does for a background launch.
public final class PeachBackgroundTasks extends JobService {
  private static final String CHANNEL = "@one/BackgroundTasks";
  private static final long LISTENER_WAIT_MS = 20_000;

  private static final class Run {
    final JobService service;
    final JobParameters parameters;
    final String identifier;
    final String kind;

    Run(JobService service, JobParameters parameters, String identifier, String kind) {
      this.service = service;
      this.parameters = parameters;
      this.identifier = identifier;
      this.kind = kind;
    }
  }

  private static final Handler main = new Handler(Looper.getMainLooper());
  private static final Map<String, Run> running = new LinkedHashMap<>();
  private static BiConsumer<String, String> emit;
  private static boolean listening;

  // the runtime's event channel: the activity's, else the host's
  static void attach(BiConsumer<String, String> events) {
    emit = events;
  }

  @Override public boolean onStartJob(JobParameters parameters) {
    PersistableBundle extras = parameters.getExtras();
    String identifier = extras.getString("identifier");
    String kind = identifier == null ? null : kind(this, identifier);
    if (kind == null) return false;
    String executionId = UUID.randomUUID().toString();
    running.put(executionId, new Run(this, parameters, identifier, kind));
    // a runtime that starts here replays the run once its handlers listen
    if (listening) launch(executionId);
    else PeachHost.get(this).startHeadless();
    main.postDelayed(() -> {
      if (!listening) finish(executionId, false);
    }, LISTENER_WAIT_MS);
    return true;
  }

  // the system ended the run early; the app's handler sees its signal abort
  @Override public boolean onStopJob(JobParameters parameters) {
    for (Map.Entry<String, Run> entry : running.entrySet()) {
      if (entry.getValue().parameters.getJobId() != parameters.getJobId()) continue;
      String executionId = entry.getKey();
      running.remove(executionId);
      send(event("expire", executionId));
      break;
    }
    return false;
  }

  static String sync(Context context, String method, String options) {
    try {
      JSONObject input = new JSONObject(options);
      switch (method) {
        case "listen":
          listening = true;
          for (String executionId : running.keySet()) launch(executionId);
          return "{}";
        case "unlisten":
          listening = false;
          return "{}";
        case "complete":
          finish(input.getString("executionId"), input.getBoolean("success"));
          return "{}";
        case "cancel": {
          String identifier = input.getString("identifier");
          if (kind(context, identifier) == null)
            return "{\"error\":\"E_BACKGROUND_TASK_INPUT: BackgroundTasks.cancel: identifier is not configured\"}";
          context.getSystemService(JobScheduler.class).cancel(jobId(identifier));
          return "{}";
        }
        default:
          return new JSONObject().put("error", "E_NATIVE_SOURCE: Unknown BackgroundTasks method " + method).toString();
      }
    } catch (JSONException failure) {
      return "{\"error\":\"E_BACKGROUND_TASK_INPUT: BackgroundTasks: invalid options\"}";
    }
  }

  static void call(Context context, String method, JSONObject options, BiConsumer<String, String> reply)
      throws JSONException {
    JobScheduler scheduler = context.getSystemService(JobScheduler.class);
    switch (method) {
      case "submit": {
        String identifier = options.getString("identifier");
        String kind = kind(context, identifier);
        if (kind == null) {
          reply.accept(null, "E_BACKGROUND_TASK_INPUT: BackgroundTasks.submit: identifier is not configured");
          return;
        }
        boolean network = options.optBoolean("requiresNetworkConnectivity");
        boolean power = options.optBoolean("requiresExternalPower");
        if (kind.equals("refresh") && (network || power)) {
          reply.accept(null, "E_BACKGROUND_TASK_INPUT: BackgroundTasks.submit: refresh does not support processing requirements");
          return;
        }
        PersistableBundle extras = new PersistableBundle();
        extras.putString("identifier", identifier);
        JobInfo.Builder job = new JobInfo.Builder(jobId(identifier),
            new ComponentName(context, PeachBackgroundTasks.class))
            .setPersisted(true)
            .setExtras(extras);
        if (options.has("earliestBeginDateMs")) {
          long earliest = (long) options.getDouble("earliestBeginDateMs");
          extras.putLong("earliestBeginDateMs", earliest);
          job.setMinimumLatency(Math.max(0, earliest - System.currentTimeMillis()));
        }
        if (network) job.setRequiredNetworkType(JobInfo.NETWORK_TYPE_ANY);
        if (power) job.setRequiresCharging(true);
        if (scheduler.schedule(job.build()) != JobScheduler.RESULT_SUCCESS) {
          reply.accept(null, "E_BACKGROUND_TASK_SUBMIT: BackgroundTasks.submit: the system refused the request");
          return;
        }
        reply.accept("null", null);
        return;
      }
      case "getPending": {
        JSONArray pending = new JSONArray();
        for (JobInfo job : scheduler.getAllPendingJobs()) {
          if (!job.getService().getClassName().equals(PeachBackgroundTasks.class.getName())) continue;
          String identifier = job.getExtras().getString("identifier");
          String kind = identifier == null ? null : kind(context, identifier);
          if (kind == null) continue;
          JSONObject task = new JSONObject().put("identifier", identifier).put("kind", kind)
              .put("requiresNetworkConnectivity", job.getRequiredNetwork() != null)
              .put("requiresExternalPower", job.isRequireCharging());
          if (job.getExtras().containsKey("earliestBeginDateMs"))
            task.put("earliestBeginDateMs", job.getExtras().getLong("earliestBeginDateMs"));
          pending.put(task);
        }
        reply.accept(pending.toString(), null);
        return;
      }
      default:
        reply.accept(null, "E_NATIVE_SOURCE: Unknown BackgroundTasks method " + method);
    }
  }

  private static void launch(String executionId) {
    Run run = running.get(executionId);
    if (run == null) return;
    try {
      send(new JSONObject().put("launch", new JSONObject().put("executionId", executionId)
          .put("identifier", run.identifier).put("kind", run.kind)).toString());
    } catch (JSONException impossible) {
      throw new IllegalStateException(impossible);
    }
  }

  private static void finish(String executionId, boolean success) {
    Run run = running.remove(executionId);
    if (run == null) return;
    // a failed run waits for the app's next submit, as on iOS
    run.service.jobFinished(run.parameters, false);
  }

  private static void send(String event) {
    if (emit != null) emit.accept(CHANNEL, event);
  }

  private static String event(String key, String value) {
    try {
      return new JSONObject().put(key, value).toString();
    } catch (JSONException impossible) {
      throw new IllegalStateException(impossible);
    }
  }

  private static int jobId(String identifier) {
    return 0x6b000000 ^ identifier.hashCode();
  }

  // the identifiers native.app.ios.backgroundTasks lists, from the manifest
  private static String kind(Context context, String identifier) {
    Bundle meta;
    try {
      ApplicationInfo info = context.getPackageManager()
          .getApplicationInfo(context.getPackageName(), PackageManager.GET_META_DATA);
      meta = info.metaData;
    } catch (PackageManager.NameNotFoundException impossible) {
      return null;
    }
    if (meta == null) return null;
    for (String kind : new String[] {"refresh", "processing"}) {
      List<String> identifiers = Arrays.asList(meta.getString("one.backgroundTasks." + kind, "").split(","));
      if (identifiers.contains(identifier)) return kind;
    }
    return null;
  }
}
