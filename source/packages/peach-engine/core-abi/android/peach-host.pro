# R8 rules for the Peach Android host. JNI and Nitro reach peach and nitro classes by name, so
# they stay whole, and nothing is renamed because native code looks members up by name.
-dontobfuscate
# device-provided window extensions and optional effect views are absent at build time
-ignorewarnings
-keepattributes *Annotation*,Signature,InnerClasses,EnclosingMethod,Exceptions
-keep class dev.peach.** { *; }
-keep class com.margelo.** { *; }
-keepclasseswithmembernames,includedescriptorclasses class * { native <methods>; }
