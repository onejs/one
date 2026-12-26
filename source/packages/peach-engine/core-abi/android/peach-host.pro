# R8 rules for the Peach Android host. JNI and Nitro reach peach and nitro classes by name, so
# they stay whole, and nothing is renamed because native code looks members up by name.
-dontobfuscate
# device-provided window extensions and optional effect views are absent at build time
-ignorewarnings
-keepattributes *Annotation*,Signature,InnerClasses,EnclosingMethod,Exceptions
# optional views stay only when the app's binding constructs them
-keep class !dev.peach.core.PeachCameraView*,!dev.peach.core.PeachVideoPlayer*,!dev.peach.core.PeachComposeView,dev.peach.** { *; }
-if class dev.peach.core.PeachCameraView
-keep class dev.peach.core.PeachCameraView* { *; }
-if class dev.peach.core.PeachVideoPlayer
-keep class dev.peach.core.PeachVideoPlayer* { *; }
-keep class com.margelo.** { *; }
-keepclasseswithmembernames,includedescriptorclasses class * { native <methods>; }
