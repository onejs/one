import {
  cpSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  realpathSync,
  writeFileSync,
} from 'node:fs'
import { basename, dirname, join } from 'node:path'
import { removeRetrying } from '@one/bundler/host-files'
import {
  androidPushConfig,
  writeAndroidAppShell,
} from '../../../one-v3/src/build/android/androidAppShell'
import { androidControlFonts } from './control-sources'
import { packageAndroidApk, type AndroidReleaseSigning } from './package-apk'
import type { OneNativeApp } from '@one/bundler/project-options'

// optional host features an app links only when its release reaches them
export type AndroidLinked = ReturnType<typeof androidHostBindings> &
  ReturnType<typeof androidConfiguredServices>

export const androidHostBindings = (react: boolean, omitted: ReadonlySet<string>) => ({
  billing: !react && !omitted.has('OnePurchases'),
  review: !react && !omitted.has('OneStoreReview'),
  camera: !omitted.has('media'),
  video: !omitted.has('video'),
  compose: !omitted.has('compose'),
})

// the Google services a plain host links for an app that configures them. the
// runtime ships each one's host classes compiled linked and unlinked, and an
// app's build resolves the library through gradle
export const androidLinkedServices: {
  name: 'push' | 'languageModel' | 'maps' | 'integrity'
  library: string
  linked: string[]
  unlinked: string[]
  classes: RegExp
}[] = [
  {
    name: 'push',
    library: 'com.google.firebase:firebase-messaging:25.0.1',
    linked: ['push/PeachPush.java', 'push/PeachPushService.java'],
    unlinked: ['nopush/PeachPush.java'],
    classes: /^PeachPush(?:Service)?\b/,
  },
  {
    name: 'languageModel',
    library: 'com.google.mlkit:genai-prompt:1.0.0-beta4',
    linked: ['aicore/PeachLanguageModel.java'],
    unlinked: ['no-aicore/PeachLanguageModel.java'],
    classes: /^PeachLanguageModel\b/,
  },
  {
    name: 'maps',
    library: 'com.google.android.gms:play-services-maps:19.0.0',
    linked: ['maps/PeachMap.java'],
    unlinked: ['no-maps/PeachMap.java'],
    classes: /^PeachMap\b/,
  },
  {
    name: 'integrity',
    library: 'com.google.android.play:integrity:1.6.0',
    linked: ['integrity/PeachIntegrity.java'],
    unlinked: ['no-integrity/PeachIntegrity.java'],
    classes: /^PeachIntegrity\b/,
  },
]

export const androidConfiguredServices = (app: OneNativeApp) => ({
  push: Boolean(androidPushConfig(app)),
  languageModel: app.android?.languageModel === true,
  maps: Boolean(app.android?.googleMapsApiKey),
  integrity: Boolean(app.android?.cloudProjectNumber),
})

// the runtime archives only each optional feature needs, named without their order prefix;
// an archive stays when any feature that needs it is linked
const optionalArchives: [keyof AndroidLinked, RegExp][] = [
  ['billing', /^billing-\d/],
  ['review', /^review-\d/],
  // CameraX, its recorder's media3 muxer, and the ML Kit barcode scanner the camera's code scanning runs
  [
    'camera',
    /^(?:camera-|media3-(?:common|container|muxer)-|barcode-scanning-|play-services-mlkit-barcode-scanning-|vision-common-|vision-interfaces-|common-\d)/,
  ],
  ['video', /^media3-/],
]

export function androidLinkedArchives(archives: string[], linked: AndroidLinked) {
  return archives.filter((file) => {
    const name = basename(file).replace(/^\d+-/, '')
    const owners = optionalArchives.filter(([, pattern]) => pattern.test(name))
    return !owners.length || owners.some(([feature]) => linked[feature])
  })
}

// the Java host behind PeachActivity and its React subclasses
export function androidHostJavaSources({
  oneActivity,
  reactActivity,
  linked,
}: {
  oneActivity: boolean
  reactActivity: boolean
  linked: AndroidLinked
}) {
  return [
    reactActivity ? 'react/PeachActivityBase.java' : 'plain/PeachActivityBase.java',
    'PeachActivity.java',
    'PeachApplicationFactory.java',
    'PeachHost.java',
    'PeachContainerRecord.java',
    'PeachAppIcon.java',
    'PeachBrowser.java',
    'PeachBackgroundTasks.java',
    'PeachCalendar.java',
    'PeachDeviceAttestation.java',
    'PeachPhotoLibrary.java',
    'PeachPictureInPicture.java',
    'PeachClipboard.java',
    'PeachBattery.java',
    'PeachNetwork.java',
    'PeachDevice.java',
    'PeachDisplay.java',
    'PeachDisplayLink.java',
    'PeachShare.java',
    'PeachContacts.java',
    'PeachFileSystem.java',
    'PeachFonts.java',
    'PeachMediaPicker.java',
    'PeachMotion.java',
    'PeachPrint.java',
    'PeachQuickActions.java',
    'PeachImageManipulator.java',
    'PeachLocation.java',
    'PeachScreenCapture.java',
    'PeachScreenOrientation.java',
    'PeachSecureStore.java',
    'PeachShareTarget.java',
    'PeachWidgets.java',
    'PeachSpeech.java',
    'PeachSpeechSynthesis.java',
    'PeachAudio.java',
    'PeachMicrophone.java',
    'PeachForegroundService.java',
    'PeachPasskeys.java',
    'PeachNotifications.java',
    ...(oneActivity ? ['PeachOneActivity.java', 'PeachOneViewHost.java'] : []),
    ...(reactActivity
      ? ['PeachReactActivity.java', 'PeachReactProps.java', 'PeachReactViews.java']
      : []),
    'PeachMount.java',
    'PeachContentClip.java',
    'PeachScrollContent.java',
    'PeachJava.java',
    'PeachSubclass.java',
    'PeachEdgeFade.java',
    'PeachComposeView.java',
    'PeachKotlinSourceView.java',
    ...(linked.video ? ['PeachVideoPlayer.java'] : []),
    'PeachTabs.java',
    'PeachReports.java',
    'PeachPager.java',
    'PeachSwipeRow.java',
    'PeachBottomSheet.java',
    'PeachDOMPresentation.java',
    'PeachDOMDialog.java',
    'PeachMaterialDialog.java',
    'PeachDOMDateInput.java',
    'PeachDOMPicker.java',
    'PeachDOMCheckable.java',
    'PeachDOMRangeInput.java',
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
    'PeachTestInput.java',
    'PeachStackToolbar.java',
    'PeachStack.java',
    'PeachWebView.java',
    'PeachAccessibility.java',
    'PeachDrawnAccessibility.java',
    'PeachDrawnSurface.java',
    'PeachTextureView.java',
    'PeachFrameLoop.java',
    'PeachScrollSteps.java',
    'PeachSkinRipple.java',
    'PeachWindowRate.java',
    'PeachWorldAccessibility.java',
    ...androidLinkedServices.flatMap((service) =>
      linked[service.name] ? service.linked : service.unlinked,
    ),
  ].map((name) => realpathSync(join(import.meta.dirname, name)))
}

function linkedBindings({ billing, review, camera, video, compose }: AndroidLinked) {
  return `  static PeachActivity.Purchases purchases(PeachActivity activity, java.util.function.BooleanSupplier active,
      java.util.function.BiConsumer<String, String> emit) {
    ${
      billing
        ? `dev.onejs.store.OnePurchases store = new dev.onejs.store.OnePurchases(activity, active, emit);
    return new PeachActivity.Purchases() {
      public void call(String method, org.json.JSONObject options, java.util.function.BiConsumer<String, String> reply) {
        store.call(method, options, reply);
      }
      public void resume() { store.resume(); }
      public void close() { store.close(); }
    };`
        : 'throw new IllegalStateException("Purchases is not linked");'
    }
  }

  static void requestReview(PeachActivity activity, java.util.function.BiConsumer<String, String> reply) {
    ${
      review
        ? `com.google.android.play.core.review.ReviewManager manager =
        com.google.android.play.core.review.ReviewManagerFactory.create(activity);
    manager.requestReviewFlow().addOnCompleteListener(request -> {
      if (!request.isSuccessful()) {
        reply.accept(null, "E_STORE_REVIEW: StoreReview.requestReview: " + request.getException());
      } else if (activity.isFinishing() || activity.isDestroyed()) {
        reply.accept(null, "E_STORE_REVIEW: StoreReview.requestReview: activity closed");
      } else {
        manager.launchReviewFlow(activity, request.getResult()).addOnCompleteListener(flow -> {
          if (flow.isSuccessful()) reply.accept("null", null);
          else reply.accept(null, "E_STORE_REVIEW: StoreReview.requestReview: " + flow.getException());
        });
      }
    });`
        : 'throw new IllegalStateException("StoreReview is not linked");'
    }
  }

  static PeachMount.CameraView camera(PeachActivity activity, android.content.Context context, long node,
      java.util.function.BiConsumer<String, String> events) {
    ${
      camera
        ? `PeachCameraView camera = new PeachCameraView(activity, context, node, events);
    return new PeachMount.CameraView(context) {
      {
        addView(camera, new android.widget.FrameLayout.LayoutParams(
            android.widget.FrameLayout.LayoutParams.MATCH_PARENT, android.widget.FrameLayout.LayoutParams.MATCH_PARENT));
      }

      @Override void configure(PeachMount.CameraProps props) {
        camera.configure(props.active, props.facing, props.codeTypes, props.flash, props.torch, props.zoom,
            props.fps, props.hdr, props.stabilization, props.frameChannel);
      }
      @Override void applyZoom(double zoom) { camera.applyZoom(zoom); }
      @Override void takePicture(int requestId, double quality, boolean base64) {
        camera.takePicture(requestId, quality, base64);
      }
      @Override void showPreview(boolean shown) { camera.showPreview(shown); }
      @Override void startRecording(int requestId, boolean audio) { camera.startRecording(requestId, audio); }
      @Override void stopRecording(int requestId) { camera.stopRecording(requestId); }
      @Override void close() { camera.close(); }
      @Override void dispose() { camera.dispose(); }
    };`
        : 'throw new IllegalStateException("Camera is not linked");'
    }
  }

  static PeachMount.ComposeView compose(android.content.Context context, Runnable takeNativeTouch,
      PeachImageLoader images, java.util.function.BiConsumer<String, String> events) {
    ${
      compose
        ? 'return new PeachComposeView(context, takeNativeTouch, images, events);'
        : 'throw new IllegalStateException("Compose controls are not linked");'
    }
  }

  static PeachMount.VideoView video(android.content.Context context, Runnable takeNativeTouch,
      java.util.function.BooleanSupplier canStartTouch, java.util.function.BiConsumer<String, String> events) {
    ${
      video
        ? 'return new PeachVideoPlayer(context, takeNativeTouch, canStartTouch, events);'
        : 'throw new IllegalStateException("Video is not linked");'
    }
  }`
}

// PeachActivity binds the app's Kotlin modules through this class
export const androidAppNativeSources = (linked: AndroidLinked) => `package dev.peach.core;

import dev.onejs.one.app.OneAppNativeSourceReply;
import dev.onejs.one.app.OneAppNativeSources;
import java.util.function.BiConsumer;
import org.json.JSONArray;
import org.json.JSONException;

final class PeachAppNativeSources {
${linkedBindings(linked)}
  static PeachActivity.NativeSources attach(PeachActivity activity, BiConsumer<String, String> emit) {
    OneAppNativeSources registry = new OneAppNativeSources(activity, emit);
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
export const androidNoNativeSources = (linked: AndroidLinked) => `package dev.peach.core;
final class PeachAppNativeSources {
${linkedBindings(linked)}
  static PeachActivity.NativeSources attach(PeachActivity activity,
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
  linked,
  nativeSources,
  output,
  unsigned,
  signing,
  java,
  jars,
  archives,
  excludeNativeLibraries,
  devHost,
  nativeSymbols,
}: {
  manifest: OneNativeApp
  root: string
  inputs: string
  activity: string
  reactActivity: boolean
  linked: AndroidLinked
  // the PeachAppNativeSources source for a PeachActivity host
  nativeSources?: string
  output: string
  unsigned: boolean
  signing?: AndroidReleaseSigning
  java: string[]
  jars: string[]
  archives: string[]
  excludeNativeLibraries?: string[]
  // the host a development app loads its bundle from
  devHost?: string
  nativeSymbols?: string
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
      !unsigned && !signing,
      devHost,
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
      excludeOneResources: linked.compose ? [] : androidControlFonts,
      development: devHost !== undefined,
      nativeSymbols,
    })
  } finally {
    await removeRetrying(staging, { recursive: true, force: true })
  }
}
