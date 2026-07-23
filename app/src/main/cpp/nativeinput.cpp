#include <jni.h>
#include <mutex>
#include <condition_variable>
#include <string>
#include <optional>

#include "jni_bridge.h"

jobject g_activityGlobalRef = nullptr;

namespace {
    std::mutex g_inputMutex;
    std::condition_variable g_inputCv;
    bool g_inputReady = false;
    std::optional<std::string> g_inputResult;
    JavaVM* g_javaVm = nullptr;
}

extern "C" JNIEXPORT void JNICALL
Java_com_spikest3r_lumenruntime_MainActivity_nativeSetActivityRef(
        JNIEnv* env, jobject thiz) {
    if (g_activityGlobalRef != nullptr) {
        env->DeleteGlobalRef(g_activityGlobalRef);
    }
    g_activityGlobalRef = env->NewGlobalRef(thiz);
}

JNIEnv* getJniEnvForCurrentThread() {
    JNIEnv* env = nullptr;
    jint status = g_javaVm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if (g_javaVm->AttachCurrentThread(&env, nullptr) != JNI_OK) {
            return nullptr;
        }
    } else if (status != JNI_OK) {
        return nullptr;
    }
    return env;
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* /*reserved*/) {
    g_javaVm = vm;
    return JNI_VERSION_1_6;
}

std::optional<std::string> requestStringInputBlocking(const std::string& prompt) {
    JNIEnv* env = getJniEnvForCurrentThread();

    if (env == nullptr || g_activityGlobalRef == nullptr) {
        return std::nullopt;
    }

    {
        std::lock_guard<std::mutex> lock(g_inputMutex);
        g_inputReady = false;
        g_inputResult.reset();
    }

    jclass cls = env->GetObjectClass(g_activityGlobalRef);
    jmethodID mid = env->GetMethodID(cls, "requestStringInput", "(Ljava/lang/String;)V");
    jstring jPrompt = env->NewStringUTF(prompt.c_str());
    env->CallVoidMethod(g_activityGlobalRef, mid, jPrompt);
    env->DeleteLocalRef(jPrompt);
    env->DeleteLocalRef(cls);

    std::unique_lock<std::mutex> lock(g_inputMutex);
    g_inputCv.wait(lock, [] { return g_inputReady; });

    return g_inputResult;
}

extern "C" JNIEXPORT void JNICALL
Java_com_spikest3r_lumenruntime_MainActivity_nativeOnStringInputResult(
        JNIEnv* env, jobject /*thiz*/, jstring value) {
    std::optional<std::string> result;

    if (value != nullptr) {
        const char* chars = env->GetStringUTFChars(value, nullptr);
        result = std::string(chars);
        env->ReleaseStringUTFChars(value, chars);
    }

    {
        std::lock_guard<std::mutex> lock(g_inputMutex);
        g_inputResult = std::move(result);
        g_inputReady = true;
    }

    g_inputCv.notify_one();
}