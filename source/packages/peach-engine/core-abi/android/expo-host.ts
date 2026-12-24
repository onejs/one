import { execFileSync } from 'node:child_process'
import { copyFileSync, existsSync, mkdirSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import type { AndroidReleaseSigning } from './package-apk'
import type { readAndroidRuntime } from './runtime'

// use the app's own Expo autolinking graph, including application-owned modules
export function packageExpoHost({
  root,
  inputs,
  runtime,
  abi,
  nativeSources,
  appPath,
  applicationId,
  version,
  versionCode,
  unsigned,
  signing,
}: {
  root: string
  inputs: string
  runtime: ReturnType<typeof readAndroidRuntime>
  abi: string
  nativeSources: string
  appPath: string
  applicationId: string
  version?: string
  versionCode?: number
  unsigned?: boolean
  signing?: AndroidReleaseSigning
}) {
  const project = join(root, 'android')
  const gradle = join(project, 'gradlew')
  if (!existsSync(gradle))
    throw new Error('Generate the Android project with expo prebuild --platform android')
  const java = join(inputs, 'java/dev/peach/core')
  mkdirSync(java, { recursive: true })
  writeFileSync(join(java, 'PeachAppNativeSources.java'), nativeSources)
  writeFileSync(join(java, 'OneReactModules.java'), activity)
  const libraries = [
    runtime.classes,
    ...[...runtime.services.values()].map((service) => service.unlinked),
    ...runtime.archives.filter((file) =>
      /[\/-](react-native-nitro-modules-release|nitro-package-OneAndroidKeyboard-release|native-sources-release|one-android-host-effects)\.aar$/.test(
        file,
      ),
    ),
  ]
  const rules = join(import.meta.dirname, 'peach-host.pro')
  writeFileSync(
    join(inputs, 'module-inputs.json'),
    JSON.stringify({
      libraries,
      rules,
      applicationId,
      version,
      versionCode,
      unsigned,
      signing,
    }),
  )
  const init = join(inputs, 'host.gradle')
  writeFileSync(init, initScript)
  const cores = Number(process.env.TM_EXEC_CPU_CORES ?? '8')
  const processors = '-XX:ActiveProcessorCount=' + cores
  execFileSync(
    gradle,
    [
      '--init-script',
      init,
      '--no-parallel',
      '--max-workers=1',
      '-Dorg.gradle.jvmargs=-Xmx4096m ' + processors,
      '-Pkotlin.daemon.jvmargs=' + processors,
      '-PreactNativeArchitectures=' + abi,
      ':app:stageOneRelease',
    ],
    {
      cwd: project,
      stdio: 'inherit',
      env: { ...process.env, ONE_ANDROID_INPUTS: inputs },
    },
  )
  copyFileSync(join(inputs, 'release/app.apk'), appPath)
  if (signing)
    copyFileSync(join(inputs, 'release/app.aab'), appPath.replace(/\.apk$/, '.aab'))
}

const activity = `package dev.peach.core;

import androidx.annotation.Keep;
import com.facebook.react.PackageList;
import com.facebook.react.ReactPackage;
import com.facebook.react.bridge.NativeModule;
import com.facebook.react.bridge.queue.MessageQueueThread;
import com.facebook.react.defaults.DefaultTurboModuleManagerDelegate;
import com.facebook.react.internal.turbomodule.core.TurboModuleManager;
import com.facebook.react.turbomodule.core.CallInvokerHolderImpl;
import com.facebook.react.turbomodule.core.NativeMethodCallInvokerHolderImpl;
import com.facebook.react.bridge.ReactApplicationContext;
import com.facebook.react.bridge.RuntimeExecutor;
import com.facebook.react.bridge.queue.MessageQueueThreadSpec;
import com.facebook.react.bridge.queue.ReactQueueConfigurationImpl;
import com.facebook.react.bridge.queue.ReactQueueConfigurationSpec;
import com.margelo.nitro.NitroModules;
import expo.modules.ExpoModulesPackage;
import expo.modules.adapters.react.NativeModulesProxy;
import expo.modules.kotlin.jni.MainRuntimeInstaller;
import expo.modules.kotlin.runtime.MainRuntime;
import expo.modules.v2.ExpoModulesV2Host;
import expo.modules.core.interfaces.ReactNativeHostHandler;
import java.util.ArrayList;
import java.util.List;

@Keep
public final class OneReactModules extends PeachReactActivity {
  private native void bind();

  @Override protected void loadNativePackages() {
    super.loadNativePackages();
    bind();
  }

  private MessageQueueThread nativeQueue() {
    ReactApplicationContext context = NitroModules.getApplicationContext();
    ReactQueueConfigurationSpec spec = new ReactQueueConfigurationSpec.Builder()
        .setJSQueueThreadSpec(MessageQueueThreadSpec.mainThreadSpec())
        .setNativeModulesQueueThreadSpec(MessageQueueThreadSpec.newBackgroundThreadSpec("one_native"))
        .build();
    context.initializeMessageQueueThreads(ReactQueueConfigurationImpl.create(spec, error -> {
      throw new RuntimeException(error);
    }));
    return context.getNativeModulesMessageQueueThread();
  }

  private void install(long ptr, RuntimeExecutor executor,
      CallInvokerHolderImpl jsCalls, NativeMethodCallInvokerHolderImpl nativeCalls) {
    ReactApplicationContext context = NitroModules.getApplicationContext();
    List<ReactNativeHostHandler> handlers = new ArrayList<>();
    for (expo.modules.core.interfaces.Package pkg : ExpoModulesPackage.Companion.getPackageList()) {
      handlers.addAll(pkg.createReactNativeHostHandlers(getApplicationContext()));
    }
    for (ReactNativeHostHandler handler : handlers) handler.onWillCreateReactInstance(false);
    List<ReactPackage> packages = new PackageList(getApplication()).getPackages();
    packages.removeIf(pkg -> pkg instanceof ExpoModulesPackage);
    TurboModuleManager manager = new TurboModuleManager(executor, new DefaultTurboModuleManagerDelegate.Builder()
        .setReactApplicationContext(context).setPackages(packages).build(), jsCalls, nativeCalls);
    attachReactRuntime(ptr, executor, jsCalls, manager);
    ExpoModulesPackage expo = new ExpoModulesPackage();
    List<NativeModule> modules = expo.createNativeModules(context);
    attachReactViews(modules, expo.createViewManagers(context));
    for (NativeModule module : modules) {
      if (module instanceof NativeModulesProxy) {
        NativeModulesProxy proxy = (NativeModulesProxy) module;
        MainRuntime runtime = proxy.getKotlinInteropModuleRegistry().getAppContext().getRuntime();
        runtime.setJsiContext(new MainRuntimeInstaller(runtime).install(ptr, executor));
        ExpoModulesV2Host.INSTANCE.install(context);
        proxy.getKotlinInteropModuleRegistry().emitOnCreate();
      }
      module.initialize();
    }
    for (ReactNativeHostHandler handler : handlers) handler.onDidCreateReactInstance(false, context);
  }
}
`

const initScript = `import groovy.xml.XmlParser
import groovy.xml.XmlUtil

def dir = new File(System.getenv('ONE_ANDROID_INPUTS'))
def input = new groovy.json.JsonSlurper().parse(new File(dir, 'module-inputs.json'))
gradle.beforeProject { p ->
  ['com.android.application','com.android.library','com.android.dynamic-feature'].each { plugin ->
    p.pluginManager.withPlugin(plugin) {
      p.extensions.getByName('androidComponents').finalizeDsl { android ->
        def cores = Runtime.runtime.availableProcessors()
        android.defaultConfig.externalNativeBuild.cmake.arguments.addAll([
          "-DCMAKE_JOB_POOLS=one_native=\${cores}".toString(),
          '-DCMAKE_JOB_POOL_COMPILE=one_native',
          '-DCMAKE_JOB_POOL_LINK=one_native'
        ])
      }
    }
  }
  if (p.path != ':app') return
  p.pluginManager.withPlugin('com.facebook.react') {
    p.extensions.getByName('react').debuggableVariants.add('release')
  }
  p.pluginManager.withPlugin('com.android.application') {
    p.extensions.getByName('androidComponents').finalizeDsl { android ->
      def main = android.sourceSets.main
      def xml = new XmlParser(false, false).parse(main.manifest.srcFile)
      def app = xml.application[0]
      def launcher = app.activity.find { activity ->
        activity.'intent-filter'.any { it.action.'@android:name'.contains('android.intent.action.MAIN') &&
          it.category.'@android:name'.contains('android.intent.category.LAUNCHER') }
      }
      if (!launcher) throw new GradleException('Missing launcher activity in ' + main.manifest.srcFile)
      def name = launcher.'@android:name'
      def replace = 'dev.peach.core.OneReactModules'
      launcher.'@android:name' = replace
      launcher.attributes().remove('android:theme')
      app.'activity-alias'.findAll { it.'@android:targetActivity' == name }.each {
        it.'@android:targetActivity' = replace
      }
      def manifest = new File(dir, 'AndroidManifest.xml')
      manifest.setText(XmlUtil.serialize(xml), 'UTF-8')
      main.manifest.srcFile manifest
      android.sourceSets.release {
        java.srcDir new File(dir, 'java')
        jniLibs.srcDir new File(dir, 'lib')
        assets.srcDir new File(dir, 'assets')
      }
      android.defaultConfig.applicationId = input.applicationId
      if (input.version) android.defaultConfig.versionName = input.version
      if (input.versionCode) android.defaultConfig.versionCode = Integer.parseInt(input.versionCode.toString())
      def release = android.buildTypes.release
      release.proguardFile new File(input.rules)
      if (input.unsigned) release.signingConfig = null
      else if (input.signing) {
        release.signingConfig = android.signingConfigs.create('one') {
          storeFile new File(input.signing.keystore)
          storePassword System.getenv(input.signing.storePassword)
          keyAlias input.signing.alias
          keyPassword System.getenv(input.signing.keyPassword)
        }
      } else release.signingConfig = android.signingConfigs.debug
    }
    p.tasks.register('stageOneRelease', Sync) {
      dependsOn ':app:assembleRelease'
      into new File(dir, 'release')
      from(p.layout.buildDirectory.dir('outputs/apk/release')) {
        include '*.apk'
        rename { 'app.apk' }
      }
      if (input.signing) {
        dependsOn ':app:bundleRelease'
        from(p.layout.buildDirectory.dir('outputs/bundle/release')) {
          include '*.aab'
          rename { 'app.aab' }
        }
      }
    }
    p.dependencies {
      implementation p.files(input.libraries)
      implementation p.project(':expo-modules-core')
      implementation p.project(':expo')
      implementation 'androidx.dynamicanimation:dynamicanimation-ktx:1.0.0-alpha03'
      implementation 'androidx.window:window:1.5.1'
      implementation 'androidx.recyclerview:recyclerview:1.4.0'
      implementation 'androidx.viewpager2:viewpager2:1.1.0'
      implementation 'com.google.android.material:material:1.13.0'
      implementation 'androidx.media3:media3-exoplayer:1.9.0'
      implementation 'androidx.media3:media3-ui:1.9.0'
      implementation 'androidx.biometric:biometric:1.1.0'
      implementation "androidx.camera:camera-camera2:1.6.2"
      implementation "androidx.camera:camera-lifecycle:1.6.2"
      implementation "androidx.camera:camera-view:1.6.2"
      implementation "androidx.camera:camera-video:1.6.2"
      implementation "androidx.camera:camera-core:1.6.2"
      implementation "androidx.swiperefreshlayout:swiperefreshlayout:1.1.0"
      implementation "androidx.graphics:graphics-shapes:1.1.0"
      implementation "androidx.browser:browser:1.9.0"
      implementation "com.google.mlkit:barcode-scanning:17.3.0"
    }
  }
}
`
