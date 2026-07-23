#include "vm.h"
#include "../jni_bridge.h"

#include <android/log.h>
#define LOG_TAG "LumenNative"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

void ConsoleOutput::vmPrint(const std::string& str) {
    LOGI("%s", str.c_str());
    vmOutput += str;

    JNIEnv* env = getJniEnvForCurrentThread();
    if (env == nullptr || g_activityGlobalRef == nullptr) {
        return;
    }
    jclass cls = env->GetObjectClass(g_activityGlobalRef);
    jmethodID mid = env->GetMethodID(cls, "onVmPrint", "(Ljava/lang/String;)V");
    jstring jLine = env->NewStringUTF(vmOutput.c_str());
    env->CallVoidMethod(g_activityGlobalRef, mid, jLine);
    env->DeleteLocalRef(jLine);
    env->DeleteLocalRef(cls);
}

void ConsoleOutput::clear() {
    vmOutput.clear();
}

std::string ConsoleOutput::get() {
    return vmOutput;
}

std::optional<std::string> requestStringInputBlocking(const std::string& prompt);

inline void logVariant(const Variant& v) {
    std::visit([](const auto& val) {
        using T = std::decay_t<decltype(val)>;
        if constexpr (std::is_same_v<T, long>) {
            consoleOut.vmPrint(std::to_string(val));
        } else if constexpr (std::is_same_v<T, double>) {
            consoleOut.vmPrint(std::to_string(val));
        } else if constexpr (std::is_same_v<T, std::string>) {
            consoleOut.vmPrint(val.c_str());
        }
    }, v.data);
}

std::unordered_map<int, NativeFn> funcMap = {
    {0x01, [](std::vector<Variant>& stack, std::vector<Variant>& variables) {
        auto arg0 = stack.back(); stack.pop_back();
        logVariant(arg0);
        consoleOut.vmPrint("\n");
    }},
    {0x02, [](std::vector<Variant>& stack, std::vector<Variant>& variables) {
        auto arg0 = stack.back(); stack.pop_back();
        logVariant(arg0);
    }},
    {0x03, [](std::vector<Variant>& stack, std::vector<Variant>& variables) {
        auto varIndex = getInt(stack.back()); stack.pop_back();
        std::optional<std::string> inputResult = requestStringInputBlocking("Enter integer");
        auto input = inputResult.has_value() ? inputResult.value() : "";
        int64_t result = 0;
        try {
            result = std::stoll(input);
        } catch(...) {
            std::cout << "Invalid value!" << std::endl;
        }
        variables[varIndex].type = TAG_INT;
        variables[varIndex].data = result;
    }},
    {0x04, [](std::vector<Variant>& stack, std::vector<Variant>& variables) {
        auto varIndex = getInt(stack.back()); stack.pop_back();
        std::optional<std::string> result = requestStringInputBlocking("Enter string");
        auto input = result.has_value() ? result.value() : "";
        variables[varIndex].type = TAG_STRING;
        variables[varIndex].data = input;
    }},
    {0x05, [](std::vector<Variant>& stack, std::vector<Variant>& variables) {
        // str2int
        auto varIndex = getInt(stack.back()); stack.pop_back();
        auto value = stack.back(); stack.pop_back();

        int num = 0;
        std::string str = "0";
        if(value.type == TAG_STRING) str = std::get<std::string>(value.data);

        try {
            num = std::stoi(str);
        } catch (const std::invalid_argument& e) {
            num = 0;
        } catch (const std::out_of_range& e) {
            num = 0;
        }

        variables[varIndex].type = TAG_INT;
        variables[varIndex].data = num;
    }},
    {0x06, [](std::vector<Variant>& stack, std::vector<Variant>& variables) {
        // int2str
        auto varIndex = getInt(stack.back()); stack.pop_back();
        auto value = stack.back(); stack.pop_back();

        int num = 0;
        if(value.type == TAG_INT) num = getInt(value);

        std::string str = std::to_string(num);
        variables[varIndex].type = TAG_STRING;
        variables[varIndex].data = str;
    }},
    {0x07, [](std::vector<Variant>& stack, std::vector<Variant>& variables) {
        // str2float
        auto varIndex = getInt(stack.back()); stack.pop_back();
        auto value = stack.back(); stack.pop_back();

        double num = 0.0;
        std::string str = "0";
        if(value.type == TAG_STRING) str = std::get<std::string>(value.data);

        try {
            num = std::stod(str);
        } catch (const std::invalid_argument& e) {
            num = 0.0;
        } catch (const std::out_of_range& e) {
            num = 0.0;
        }

        variables[varIndex].type = TAG_FLOAT;
        variables[varIndex].data = num;
    }},
    {0x08, [](std::vector<Variant>& stack, std::vector<Variant>& variables) {
        // float2str
        auto varIndex = getInt(stack.back()); stack.pop_back();
        auto value = stack.back(); stack.pop_back();

        double num = 0.0;
        if(value.type == TAG_FLOAT) num = std::get<double>(value.data);
        else if(value.type == TAG_INT) num = static_cast<double>(getInt(value)); // accept int too, same leniency as int2str only handling its own type

        std::string str = std::to_string(num);
        variables[varIndex].type = TAG_STRING;
        variables[varIndex].data = str;
    }}
};