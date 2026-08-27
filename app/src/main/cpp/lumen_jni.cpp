#include <string>
#include <vector>

#include <jni.h>
#include <mutex>
#include <condition_variable>
#include <optional>

#include <android/log.h>
#define LOG_TAG "LumenNative"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

#include "vm.h"
#include "compiler.h"
#include "disassembler.h"
#include "programfile.h"
#include "vectorinputstream.h"

static BinaryProgram binaryProgram;
static bool isCompiled = false;
static std::string debugData;

std::atomic<bool> g_stopRequested{false};

extern "C" {

JNIEXPORT void JNICALL
Java_com_spikest3r_lumenruntime_LumenBridge_nativeRequestStop(JNIEnv*, jobject) {
    g_stopRequested.store(true, std::memory_order_relaxed);
}

JNIEXPORT void JNICALL
Java_com_spikest3r_lumenruntime_LumenBridge_setCompileFlagFalse(JNIEnv*, jobject) {
    isCompiled = false;
}

JNIEXPORT jstring JNICALL
Java_com_spikest3r_lumenruntime_LumenBridge_disassemble(
        JNIEnv *env,
        jobject /* this */) {

    auto disassembly = isCompiled ? disassemble(
            binaryProgram.bytecode,
            binaryProgram.stringPool,
            binaryProgram.constPool,
            debugData
        ) : "There is nothing to disassemble";
    auto result = env->NewStringUTF(disassembly.c_str());
    return result;
}

JNIEXPORT bool JNICALL
Java_com_spikest3r_lumenruntime_LumenBridge_importBytecode(
        JNIEnv *env,
        jobject /* this */,
        jbyteArray bytecode) {

    jsize len = env->GetArrayLength(bytecode);
    jbyte *bytes = env->GetByteArrayElements(bytecode, nullptr);

    std::vector<uint8_t> program(reinterpret_cast<uint8_t *>(bytes),
                                  reinterpret_cast<uint8_t *>(bytes) + len);

    env->ReleaseByteArrayElements(bytecode, bytes, JNI_ABORT);
    LOGI("Loaded %zu bytes of Lumen bytecode", program.size());

    try {
        VectorInputStream stream(program);
        if(!binaryProgram.load(stream)) {
            return false;
        }
    } catch (const std::exception &e) {
        LOGE("Lumen error: %s", e.what());
        return false;
    }

    isCompiled = true;
    return true;
}

JNIEXPORT jstring JNICALL
Java_com_spikest3r_lumenruntime_LumenBridge_compileSource(
        JNIEnv *env,
        jobject /* this */,
        jstring source) {

    consoleOut.clear();

    const char *src = env->GetStringUTFChars(source, nullptr);

    CompilerData compilerData;
    int status = compileFromText(src, &compilerData, debugData);

    if(status != 0) {
        consoleOut.vmPrint("Compilation failed!");
        isCompiled = false;
    } else {
        binaryProgram.bytecode = std::move(compilerData.bytecode);
        binaryProgram.stringPool = std::move(compilerData.stringPool);
        binaryProgram.constPool = std::move(compilerData.constPool);
        binaryProgram.variableCount = compilerData.variableCount;

        consoleOut.vmPrint("Compilation succeeded!");
        isCompiled = true;
    }

    env->ReleaseStringUTFChars(source, src);

    auto result = env->NewStringUTF(consoleOut.get().c_str());

    return result;
}

JNIEXPORT bool JNICALL
Java_com_spikest3r_lumenruntime_LumenBridge_isCompiled(
        JNIEnv *env,
        jobject /* this */) {
    return isCompiled;
}

JNIEXPORT jstring JNICALL
Java_com_spikest3r_lumenruntime_LumenBridge_runProgram(
        JNIEnv *env,
        jobject /* this */) {

    consoleOut.clear();

    VMProgramData progData;
    constructProgData(&progData, &binaryProgram);

    run(&progData);

    auto result = env->NewStringUTF(consoleOut.get().c_str());

    return result;
}

} // extern "C"