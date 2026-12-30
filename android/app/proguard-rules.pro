# JNI entry points are looked up by name at runtime from
# libepk2extract.so (Java_org_openlgtv_epk2extract_NativeBridge_*),
# and the log callback is invoked from native code via
# GetMethodID("onLog", "(Ljava/lang/String;)V"). R8 must therefore
# never rename or remove either class.
-keep class org.openlgtv.epk2extract.NativeBridge { *; }
-keep interface org.openlgtv.epk2extract.NativeBridge$LogSink { *; }
