#pragma once
#include <jni.h>

extern jobject g_activityGlobalRef;
JNIEnv* getJniEnvForCurrentThread();