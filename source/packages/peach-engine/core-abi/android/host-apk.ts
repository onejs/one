import {
  cpSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  realpathSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { dirname, join } from 'node:path'
import { writeAndroidAppShell } from '../../../one-v3/src/build/android/androidAppShell'
import { packageAndroidApk, type AndroidReleaseSigning } from './package-apk'
import type { OneNativeApp } from '@one/bundler/project-options'

// the Java host behind PeachActivity and its React subclasses
export function androidHostJavaSources({
  oneActivity,
  reactActivity,
  plainPush,
  languageModel,
}: {
  oneActivity: boolean
  reactActivity: boolean
  plainPush: boolean
  languageModel: boolean
}) {
  return [
    'PeachActivity.java',
    'PeachContainerRecord.java',
    'PeachAppIcon.java',
    'PeachBrowser.java',
    'PeachClipboard.java',
    'PeachFileSystem.java',
    'PeachFonts.java',
    'PeachMediaPicker.java',
    'PeachMotion.java',
    'PeachScreenCapture.java',
    'PeachSecureStore.java',
    'PeachSpeech.java',
    'PeachSpeechSynthesis.java',
    'PeachAudio.java',
    'PeachAudioService.java',
    languageModel
      ? 'aicore/PeachLanguageModel.java'
      : 'no-aicore/PeachLanguageModel.java',
    'PeachPasskeys.java',
    'PeachNotifications.java',
    plainPush ? 'push/PeachPush.java' : 'nopush/PeachPush.java',
    ...(plainPush ? ['push/PeachPushService.java'] : []),
    ...(oneActivity ? ['PeachOneActivity.java', 'PeachOneViewHost.java'] : []),
    ...(reactActivity ? ['PeachReactActivity.java', 'PeachReactProps.java'] : []),
    'PeachMount.java',
    'PeachEdgeFade.java',
    'PeachComposeView.java',
    'PeachKotlinSourceView.java',
    'PeachVideoPlayer.java',
    'PeachTabs.java',
    'PeachPager.java',
    'PeachSwipeRow.java',
    'PeachBottomSheet.java',
    'PeachDOMPresentation.java',
    'PeachDOMDialog.java',
    'PeachMaterialDialog.java',
    'PeachDOMDateInput.java',
    'PeachDOMPicker.java',
    'PeachDOMSelect.java',
    'PeachPopup.java',
    'PeachEditText.java',
    'PeachKeyboard.java',
    'PeachKeyboardGestureArea.java',
    'PeachImageLoader.java',
    'PeachRefreshLayout.java',
    'PeachMenu.java',
    'PeachHaptics.java',
    'PeachText.java',
    'PeachDrawing.java',
    'PeachVector.java',
    'PeachBackground.java',
    'PeachProgressBar.java',
    'PeachSwitch.java',
    'PeachStackToolbar.java',
    'PeachPredictiveBack.java',
    'PeachStackTransition.java',
    'PeachWebView.java',
    'PeachAccessibility.java',
    'PeachDrawnAccessibility.java',
    'PeachDrawnSurface.java',
    'PeachWorldAccessibility.java',
  ].map((name) => realpathSync(join(import.meta.dirname, name)))
}

// PeachActivity binds the app's Kotlin modules through this class
export const androidAppNativeSources = `package dev.peach.core;

import android.content.Context;
import dev.onejs.one.app.OneAppNativeSourceReply;
import dev.onejs.one.app.OneAppNativeSources;
import java.util.function.BiConsumer;
import org.json.JSONArray;
import org.json.JSONException;

final class PeachAppNativeSources {
  static PeachActivity.NativeSources attach(Context context, BiConsumer<String, String> emit) {
    OneAppNativeSources registry = new OneAppNativeSources(context, emit);
    return new PeachActivity.NativeSources() {
      @Override public void call(String payload, BiConsumer<String, String> reply) {
        try {
          JSONArray args = new JSONArray(payload);
          registry.call(args.getString(0), args.getString(1), args.getString(2), args.getString(3),
              new OneAppNativeSourceReply() {
                @Override public void resolve(String json) { reply.accept(json, null); }
                @Override public void reject(String code, String message) {
                  reply.accept(null, code + ": " + message);
                }
              });
        } catch (JSONException error) {
          reply.accept(null, "E_NATIVE_SOURCE: " + error.getMessage());
        }
      }

      @Override public void close() { registry.close(); }
    };
  }
}
`

// an app without Kotlin modules gets no binding
export const androidNoNativeSources = `package dev.peach.core;
final class PeachAppNativeSources {
  static PeachActivity.NativeSources attach(android.content.Context context,
      java.util.function.BiConsumer<String, String> emit) {
    return null;
  }
}
`

// writes the app shell around a linked host and packages the APK
export async function packageAndroidHost({
  manifest,
  root,
  inputs,
  activity,
  reactActivity,
  nativeSources,
  output,
  unsigned,
  signing,
  java,
  jars,
  archives,
  excludeNativeLibraries,
}: {
  manifest: OneNativeApp
  root: string
  inputs: string
  activity: string
  reactActivity: boolean
  // the PeachAppNativeSources source for a PeachActivity host
  nativeSources?: string
  output: string
  unsigned: boolean
  signing?: AndroidReleaseSigning
  java: string[]
  jars: string[]
  archives: string[]
  excludeNativeLibraries?: string[]
}) {
  mkdirSync(dirname(output), { recursive: true })
  const staging = mkdtempSync(join(dirname(output), '.android-app-'))
  try {
    const sources = [...java]
    if (nativeSources !== undefined) {
      const binding = join(staging, 'PeachAppNativeSources.java')
      writeFileSync(binding, nativeSources)
      sources.push(binding)
    }
    const assets = join(inputs, 'assets')
    if (existsSync(assets)) cpSync(assets, join(staging, 'assets'), { recursive: true })
    const { launcherSource, ...shell } = writeAndroidAppShell(
      manifest,
      root,
      staging,
      activity,
      reactActivity,
    )
    if (launcherSource) sources.push(launcherSource)
    return await packageAndroidApk({
      ...shell,
      output,
      unsigned,
      signing,
      libraries: inputs,
      java: sources,
      jars,
      archives,
      excludeNativeLibraries,
    })
  } finally {
    rmSync(staging, { recursive: true, force: true })
  }
}
