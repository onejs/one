import { mkdtemp, readdir, rm, writeFile } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { androidSdkLocation } from '../androidSdk'
import { command } from './transport'
import type { NativeApp } from './transport'

// Keep the entire sequence on the device. A separate adb input process per
// sample loses the original down time and adds a round trip to every move.
const source = `
import android.os.Build;
import android.os.Looper;
import android.os.SystemClock;
import android.view.InputDevice;
import android.view.InputEvent;
import android.view.MotionEvent;
import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.lang.reflect.Method;

public class OneTestInput {
  public static void main(String[] args) {
    try {
      play();
    } catch (Exception error) {
      error.printStackTrace(System.err);
      System.exit(1);
    }
  }

  private static void play() throws Exception {
    Looper.prepare();
    // Instrumentation targets the caller's own UID. Use the shell input
    // service for the foreground app, as adb shell input does.
    Class<?> manager = Class.forName(Build.VERSION.SDK_INT >= 34
        ? "android.hardware.input.InputManagerGlobal" : "android.hardware.input.InputManager");
    Object input = manager.getMethod("getInstance").invoke(null);
    Method inject = manager.getMethod("injectInputEvent", InputEvent.class, int.class);
    BufferedReader reader = new BufferedReader(new InputStreamReader(System.in));
    long start = 0, down = 0;
    String line;
    while ((line = reader.readLine()) != null) {
      String[] fields = line.split(" ");
      int action = Integer.parseInt(fields[0]);
      long offset = Long.parseLong(fields[1]);
      float x = Float.parseFloat(fields[2]), y = Float.parseFloat(fields[3]);
      if (start == 0) start = SystemClock.uptimeMillis();
      long time = start + offset;
      SystemClock.sleep(Math.max(0, time - SystemClock.uptimeMillis()));
      if (action == MotionEvent.ACTION_DOWN) down = time;
      MotionEvent event = MotionEvent.obtain(down, time, action, x, y, 0);
      event.setSource(InputDevice.SOURCE_TOUCHSCREEN);
      try {
        // INJECT_INPUT_EVENT_MODE_WAIT_FOR_FINISH
        if (!Boolean.TRUE.equals(inject.invoke(input, event, 2)))
          throw new IllegalStateException("Android rejected the touch event");
      } finally {
        event.recycle();
      }
    }
  }
}
`

async function sdkFile(folder: string, file: string) {
  const root = join(androidSdkLocation(), folder)
  const versions = await readdir(root).catch(() => [])
  for (const version of versions.sort((a, b) =>
    b.localeCompare(a, 'en', { numeric: true }),
  )) {
    const path = join(root, version, file)
    if (await Bun.file(path).exists()) return path
  }
  throw new Error(`Android gestures require Android SDK ${folder} in ${root}`)
}

async function install(adb: string, device: string, remote: string) {
  const platform = await sdkFile('platforms', 'android.jar')
  const d8 = await sdkFile('build-tools', 'lib/d8.jar')
  const dir = await mkdtemp(join(tmpdir(), 'one-test-input-'))
  try {
    const java = join(dir, 'OneTestInput.java')
    await writeFile(java, source)
    await command('javac', ['--release', '8', '-classpath', platform, java])
    await command('java', [
      '-cp',
      d8,
      'com.android.tools.r8.D8',
      '--output',
      dir,
      join(dir, 'OneTestInput.class'),
    ])
    await command(adb, ['-s', device, 'push', join(dir, 'classes.dex'), remote])
  } finally {
    await rm(dir, { recursive: true, force: true })
  }
}

const actions = { down: 0, up: 1, move: 2, cancel: 3 }

export function androidInput(adb: string, device: string, remote: string) {
  let ready: Promise<void> | undefined
  let density: Promise<number> | undefined
  const args = ['-s', device, 'shell']
  // UIAutomator bounds and injected events use physical pixels, while the
  // test API uses viewport points. Read the effective density once per open.
  function scale() {
    return (density ??= command(adb, [...args, 'wm', 'density']).then((output) => {
      const dpi =
        /Override density: (\d+)/.exec(output) ?? /Physical density: (\d+)/.exec(output)
      const value = Number(dpi?.[1]) / 160
      if (!(value > 0)) throw new Error('Could not read the Android display density')
      return value
    }))
  }

  const interactions: NativeApp['interactions'] = {
    async viewportBounds({ x, y, width, height }) {
      const factor = await scale()
      return {
        x: x / factor,
        y: y / factor,
        width: width / factor,
        height: height / factor,
      }
    },
    async slide(from, to, durationMs) {
      const factor = await scale()
      const pixels = [from.x, from.y, to.x, to.y].map((value) =>
        String(Math.round(value * factor)),
      )
      await command(
        adb,
        [...args, 'input', 'swipe', ...pixels, String(Math.round(durationMs))],
        undefined,
        undefined,
        30_000 + Math.ceil(durationMs),
      )
    },
    async touch(samples) {
      const factor = await scale()
      ready ??= install(adb, device, remote)
      await ready
      const lines = samples.map(({ phase, atMs, x, y }) =>
        [actions[phase], Math.round(atMs), x * factor, y * factor].join(' '),
      )
      await command(
        adb,
        ['-s', device, 'shell', `CLASSPATH=${remote} app_process / OneTestInput`],
        lines.join('\n') + '\n',
        undefined,
        30_000 + Math.ceil(samples.at(-1)!.atMs),
      )
    },
  }
  return {
    interactions,
    async close() {
      if (ready) await command(adb, ['-s', device, 'shell', 'rm', '-f', remote])
    },
  }
}
