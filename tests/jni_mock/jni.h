/*
 * Minimal mock <jni.h> for host-side testing of the Android JNI bridge
 * (android/app/src/main/cpp/jni/epk_jni.c) without an Android SDK.
 *
 * Declares exactly the JNI surface the bridge uses, with the same
 * types and calling conventions as the real header (JNIEnv is a
 * pointer to the function table; entries are called as
 * (*env)->Entry(env, ...)). The function-table slot order differs
 * from the real jni.h, which is fine because both the bridge and the
 * mock implementation (jni_mock.c) are compiled against this header.
 * The bridge itself uses only symbolic names and compiles unchanged
 * against the real jni.h from the NDK.
 */
#ifndef EPK_TEST_MOCK_JNI_H
#define EPK_TEST_MOCK_JNI_H

#include <stdint.h>

typedef int32_t jint;
typedef unsigned char jboolean;
typedef void *jobject;
typedef void *jclass;
typedef void *jstring;
typedef void *jmethodID;

typedef struct JavaVM JavaVM;
typedef const struct JNINativeInterface *JNIEnv;

#define JNI_VERSION_1_6 0x00010006
#define JNIEXPORT
#define JNICALL

struct JNINativeInterface {
	void *reserved1, *reserved2, *reserved3;
	void *reserved4, *reserved5, *reserved6;
	void *reserved7, *reserved8, *reserved9, *reserved10;
	void *reserved11, *reserved12;
	const char *(*GetStringUTFChars)(JNIEnv *, jstring, jboolean *);
	void (*ReleaseStringUTFChars)(JNIEnv *, jstring, const char *);
	jstring (*NewStringUTF)(JNIEnv *, const char *);
	jclass (*GetObjectClass)(JNIEnv *, jobject);
	jmethodID (*GetMethodID)(JNIEnv *, jclass, const char *, const char *);
	void (*CallVoidMethod)(JNIEnv *, jobject, jmethodID, ...);
	jobject (*NewGlobalRef)(JNIEnv *, jobject);
	void (*DeleteGlobalRef)(JNIEnv *, jobject);
	void (*DeleteLocalRef)(JNIEnv *, jobject);
	jboolean (*ExceptionCheck)(JNIEnv *);
	void (*ExceptionClear)(JNIEnv *);
};

#endif /* EPK_TEST_MOCK_JNI_H */
