#include "vm.h"
#include "../jni_bridge.h"

#include <android/log.h>
#define LOG_TAG "LumenNative"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

#include <set>
#include <random>
#include "httplib.h"

std::set<std::string> capabilitySet = {
    "random", "HTTP"
};

int fileHandleId = 0;
std::unordered_map<int, std::fstream*> fileHandles;

static std::mt19937 rngEngine(std::random_device{}());

std::string toUpper(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), ::toupper);
    return s;
}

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
    {0x01, [](VMExecutionData* execData) {
        auto arg0 = execData->stack.back(); execData->stack.pop_back();
        logVariant(arg0);
        consoleOut.vmPrint("\n");
    }},
    {0x02, [](VMExecutionData* execData) {
        auto arg0 = execData->stack.back(); execData->stack.pop_back();
        logVariant(arg0);
    }},
    {0x03, [](VMExecutionData* execData) {
        auto varIndex = getInt(execData->stack.back()); execData->stack.pop_back();
        std::optional<std::string> inputResult = requestStringInputBlocking("Enter integer");
        std::string input;
        if(inputResult.has_value()) {
            input = inputResult.value();
        } else {
            execData->halt = true; // user pressed cancel in modal, halt vm
            return;
        }
        int64_t result = 0;
        try {
            result = std::stoll(input);
        } catch(...) {
            std::cout << "Invalid value!" << std::endl;
        }
        execData->variables[varIndex].type = TAG_INT;
        execData->variables[varIndex].data = result;
    }},
    {0x04, [](VMExecutionData* execData) {
        auto varIndex = getInt(execData->stack.back()); execData->stack.pop_back();
        std::optional<std::string> inputResult = requestStringInputBlocking("Enter string");
        std::string input;
        if(inputResult.has_value()) {
            input = inputResult.value();
        } else {
            execData->halt = true; // user pressed cancel in modal, halt vm
            return;
        }
        execData->variables[varIndex].type = TAG_STRING;
        execData->variables[varIndex].data = input;
    }},
    {0x05, [](VMExecutionData* execData) {
        // str2int
        auto varIndex = getInt(execData->stack.back()); execData->stack.pop_back();
        auto value = execData->stack.back(); execData->stack.pop_back();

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

        execData->variables[varIndex].type = TAG_INT;
        execData->variables[varIndex].data = num;
    }},
    {0x06, [](VMExecutionData* execData) {
        // int2str
        auto varIndex = getInt(execData->stack.back()); execData->stack.pop_back();
        auto value = execData->stack.back(); execData->stack.pop_back();

        int num = 0;
        if(value.type == TAG_INT) num = getInt(value);

        std::string str = std::to_string(num);
        execData->variables[varIndex].type = TAG_STRING;
        execData->variables[varIndex].data = str;
    }},
    {0x07, [](VMExecutionData* execData) {
        // str2float
        auto varIndex = getInt(execData->stack.back()); execData->stack.pop_back();
        auto value = execData->stack.back(); execData->stack.pop_back();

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

        execData->variables[varIndex].type = TAG_FLOAT;
        execData->variables[varIndex].data = num;
    }},
    {0x08, [](VMExecutionData* execData) {
        // float2str
        auto varIndex = getInt(execData->stack.back()); execData->stack.pop_back();
        auto value = execData->stack.back(); execData->stack.pop_back();

        double num = 0.0;
        if(value.type == TAG_FLOAT) num = std::get<double>(value.data);
        else if(value.type == TAG_INT) num = static_cast<double>(getInt(value)); // accept int too, same leniency as int2str only handling its own type

        std::string str = std::to_string(num);
        execData->variables[varIndex].type = TAG_STRING;
        execData->variables[varIndex].data = str;
    }},
       // stdlib impl
    {0xA0, [](VMExecutionData* execData) {
        // assertCapability
        auto value = execData->stack.back(); execData->stack.pop_back();
        if(value.type != TAG_STRING) {
            consoleOut.vmPrint("assertCapability failed: invalid value type");
            return;
        }
        auto str = std::get<std::string>(value.data);
        auto it = capabilitySet.find(str);
        if(it == capabilitySet.end()) {
            std::stringstream ss;
            ss << "assertCapability failed: capability " << str << " is not present";
            consoleOut.vmPrint(ss.str());
            return;
        }

        // capability present, proceed with execution
    }},
    {0xA1, [](VMExecutionData* execData) {
        // openFile
        auto handleVarIndex = getInt(execData->stack.back()); execData->stack.pop_back();

        auto value = execData->stack.back(); execData->stack.pop_back();

        auto filename = std::get<std::string>(value.data);

        auto stream = new std::fstream(filename, std::ios::in | std::ios::out | std::ios::trunc);
        if(!stream->is_open()) {
            throw std::runtime_error("openFile failed: unable to open file " + filename);
        }

        fileHandles[fileHandleId] = stream;

        execData->variables[handleVarIndex].type = TAG_INT;
        execData->variables[handleVarIndex].data = fileHandleId++;
    }},
    {0xA2, [](VMExecutionData* execData) {
        // writeFile
        auto handle = getInt(execData->stack.back()); execData->stack.pop_back();

        auto value = execData->stack.back(); execData->stack.pop_back();

        auto valueToWrite = std::get<std::string>(value.data);

        auto it = fileHandles.find(handle);
        if(it != fileHandles.end()) {
            auto f = it->second;
            *f << valueToWrite;
        } else {
            throw std::runtime_error("writeFile failed: invalid file handle");
        }
    }},
    {0xA3, [](VMExecutionData* execData) {
        // readFile
        auto handle = getInt(execData->stack.back()); execData->stack.pop_back();
        auto varIndex = getInt(execData->stack.back()); execData->stack.pop_back();

        auto it = fileHandles.find(handle);
        if(it != fileHandles.end()) {
            auto f = it->second;
            std::string contents((std::istreambuf_iterator<char>(*f)), std::istreambuf_iterator<char>());

            execData->variables[varIndex].type = TAG_STRING;
            execData->variables[varIndex].data = contents;
        } else {
            throw std::runtime_error("readFile failed: invalid file handle");
        }
    }},
    {0xA4, [](VMExecutionData* execData) {
        // closeFile
        auto handle = getInt(execData->stack.back()); execData->stack.pop_back();

        auto it = fileHandles.find(handle);
        if(it != fileHandles.end()) {
            auto f = it->second;
            f->close();
            fileHandles.erase(it);
        } else {
            throw std::runtime_error("writeFile failed: invalid file handle");
        }
    }},
    {0xA5, [](VMExecutionData* execData) {
        // randomSeed
        auto seed = getInt(execData->stack.back()); execData->stack.pop_back();

        rngEngine.seed(seed);
    }},
    {0xA6, [](VMExecutionData* execData) {
        // random
        auto varIndex = getInt(execData->stack.back()); execData->stack.pop_back();

        static std::uniform_real_distribution<double> dist(0.0, 1.0);
        float val = dist(rngEngine);

        execData->variables[varIndex].type = TAG_FLOAT;
        execData->variables[varIndex].data = val;
    }},
    {0xA7, [](VMExecutionData* execData) {
        // randomRange
        auto varIndex = getInt(execData->stack.back()); execData->stack.pop_back();
        auto max = getInt(execData->stack.back()); execData->stack.pop_back();
        auto min = getInt(execData->stack.back()); execData->stack.pop_back();

        std::uniform_int_distribution<int64_t> dist(min, max); // inclusive on both ends
        int64_t val = dist(rngEngine);

        execData->variables[varIndex].type = TAG_INT;
        execData->variables[varIndex].data = val;
    }},
    {0xA8, [](VMExecutionData* execData) {
        // httpRequest
        auto outVarIndex = getInt(execData->stack.back()); execData->stack.pop_back();
        auto statusVarIndex = getInt(execData->stack.back()); execData->stack.pop_back();
        auto body = std::get<std::string>(execData->stack.back().data); execData->stack.pop_back();
        auto headerStr = std::get<std::string>(execData->stack.back().data); execData->stack.pop_back();
        auto url = std::get<std::string>(execData->stack.back().data); execData->stack.pop_back();
        auto method = std::get<std::string>(execData->stack.back().data); execData->stack.pop_back();

        int outStatus;
        std::string outResponse;

        std::string host, path;
        if (!splitUrl(url, host, path)) {
            throw std::runtime_error("httpGet failed: invalid url");
        }

        httplib::Client cli(host);
        cli.set_connection_timeout(5, 0);
        cli.set_read_timeout(10, 0);
        cli.set_follow_location(true);

        httplib::Headers headers = parseHeaders(headerStr);
        std::string m = toUpper(method);

        httplib::Result res;
        if (m == "GET") {
            res = cli.Get(path, headers);
        } else if (m == "POST") {
            res = cli.Post(path, headers, body, "application/octet-stream");
        } else if (m == "PUT") {
            res = cli.Put(path, headers, body, "application/octet-stream");
        } else if (m == "DELETE") {
            res = cli.Delete(path, headers);
        } else {
            throw std::runtime_error("unsupported method: " + method);
        }

        if (res) {
            outStatus = res->status;
            outResponse = res->body;
        } else {
            outStatus = -1;
            outResponse = "request failed: " + httplib::to_string(res.error());
        }

        execData->variables[outVarIndex].type = TAG_STRING;
        execData->variables[outVarIndex].data = outResponse;

        execData->variables[statusVarIndex].type = TAG_INT;
        execData->variables[statusVarIndex].data = outStatus;
    }},
    {0xA9, [](VMExecutionData* execData) {
        // strlen
        auto varIndex = getInt(execData->stack.back()); execData->stack.pop_back();
        auto value = execData->stack.back(); execData->stack.pop_back();

        auto str = std::get<std::string>(value.data);

        execData->variables[varIndex].type = TAG_INT;
        execData->variables[varIndex].data = static_cast<int64_t>(str.size());
    }},
    {0xAA, [](VMExecutionData* execData) {
        // substr(s, start, len, &out)
        auto varIndex = getInt(execData->stack.back()); execData->stack.pop_back();
        auto lenArg = getInt(execData->stack.back()); execData->stack.pop_back();
        auto startArg = getInt(execData->stack.back()); execData->stack.pop_back();
        auto value = execData->stack.back(); execData->stack.pop_back();

        auto str = std::get<std::string>(value.data);

        std::string result;
        if (startArg >= 0 && static_cast<size_t>(startArg) < str.size()) {
            result = str.substr(startArg, lenArg);
        }

        execData->variables[varIndex].type = TAG_STRING;
        execData->variables[varIndex].data = result;
    }},
    {0xAB, [](VMExecutionData* execData) {
        // strfind(s, needle, &index)
        auto varIndex = getInt(execData->stack.back()); execData->stack.pop_back();
        auto needleVal = execData->stack.back(); execData->stack.pop_back();
        auto strVal = execData->stack.back(); execData->stack.pop_back();

        auto str = std::get<std::string>(strVal.data);
        auto needle = std::get<std::string>(needleVal.data);

        auto pos = str.find(needle);
        int64_t result = (pos == std::string::npos) ? -1 : static_cast<int64_t>(pos);

        execData->variables[varIndex].type = TAG_INT;
        execData->variables[varIndex].data = result;
    }},
    {0xAC, [](VMExecutionData* execData) {
        // toUpper(s, &out) / toLower(s, &out) via a flag arg (0=lower, 1=upper)
        auto varIndex = getInt(execData->stack.back()); execData->stack.pop_back();
        auto upperFlag = getInt(execData->stack.back()); execData->stack.pop_back();
        auto value = execData->stack.back(); execData->stack.pop_back();

        auto str = std::get<std::string>(value.data);

        if (upperFlag) {
            std::transform(str.begin(), str.end(), str.begin(), ::toupper);
        } else {
            std::transform(str.begin(), str.end(), str.begin(), ::tolower);
        }

        execData->variables[varIndex].type = TAG_STRING;
        execData->variables[varIndex].data = str;
    }},
    {0xAD, [](VMExecutionData* execData) {
        // trim(s, &out)
        auto varIndex = getInt(execData->stack.back()); execData->stack.pop_back();
        auto value = execData->stack.back(); execData->stack.pop_back();

        auto str = std::get<std::string>(value.data);

        const char* ws = " \t\n\r\f\v";
        size_t start = str.find_first_not_of(ws);
        size_t end = str.find_last_not_of(ws);

        std::string result = (start == std::string::npos) ? "" : str.substr(start, end - start + 1);

        execData->variables[varIndex].type = TAG_STRING;
        execData->variables[varIndex].data = result;
    }},
    {0xD0, [](VMExecutionData* execData) {
        // getDeviceInfo &info
        auto varIndex = getInt(execData->stack.back()); execData->stack.pop_back();

        JNIEnv* env = getJniEnvForCurrentThread();
        jclass cls = env->GetObjectClass(g_activityGlobalRef);
        jmethodID mid = env->GetMethodID(cls, "deviceInfo", "()Ljava/lang/String;");
        jstring result = (jstring)env->CallObjectMethod(g_activityGlobalRef, mid);
        const char* cstr = env->GetStringUTFChars(result, nullptr);
        std::string deviceInfo(cstr);
        env->ReleaseStringUTFChars(result, cstr);
        env->DeleteLocalRef(result);
        env->DeleteLocalRef(cls);

        execData->variables[varIndex].type = TAG_STRING;
        execData->variables[varIndex].data = deviceInfo;
    }},
    {0xD1, [](VMExecutionData* execData) {
        // toast message
        auto string = std::get<std::string>(execData->stack.back().data); execData->stack.pop_back();

        JNIEnv* env = getJniEnvForCurrentThread();
        jclass cls = env->GetObjectClass(g_activityGlobalRef);
        jmethodID mid = env->GetMethodID(cls, "toast", "(Ljava/lang/String;)V");
        jstring jstr = env->NewStringUTF(string.c_str());
        env->CallVoidMethod(g_activityGlobalRef, mid, jstr);
        env->DeleteLocalRef(jstr);
        env->DeleteLocalRef(cls);
    }},
    {0xD2, [](VMExecutionData* execData) {
        // getBatteryInfo &level
        auto varIndex = getInt(execData->stack.back()); execData->stack.pop_back();

        JNIEnv* env = getJniEnvForCurrentThread();
        jclass cls = env->GetObjectClass(g_activityGlobalRef);
        jmethodID mid = env->GetMethodID(cls, "batteryLevel", "()I");
        jint result = env->CallIntMethod(g_activityGlobalRef, mid);
        env->DeleteLocalRef(cls);

        execData->variables[varIndex].type = TAG_INT;
        execData->variables[varIndex].data = (int64_t)result;
    }},
    {0xD3, [](VMExecutionData* execData) {
        // vibrate millis
        auto millis = getInt(execData->stack.back()); execData->stack.pop_back();

        JNIEnv* env = getJniEnvForCurrentThread();
        jclass cls = env->GetObjectClass(g_activityGlobalRef);
        jmethodID mid = env->GetMethodID(cls, "vibrate", "(J)V");
        env->CallVoidMethod(g_activityGlobalRef, mid, (jlong)millis);
        env->DeleteLocalRef(cls);
    }},
};