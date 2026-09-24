#include "vm.h"
#include "../jni_bridge.h"

#include <android/log.h>
#define LOG_TAG "LumenNative"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

#include <set>
#include <random>
#include "httplib.h"
#include "helpers.h"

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
        auto& stack = execData->stack;
        auto arg0 = stack.back(); stack.pop_back();
        logVariant(arg0);
        consoleOut.vmPrint("\n");
    }},
    {0x02, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
        auto arg0 = stack.back(); stack.pop_back();
        logVariant(arg0);
    }},
    {0x03, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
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
            consoleOut.vmPrint("Invalid value!\n");
        }
        stack.push_back({TAG_INT, result});
    }},
    {0x04, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
        std::optional<std::string> inputResult = requestStringInputBlocking("Enter string");
        std::string input;
        if(inputResult.has_value()) {
            input = inputResult.value();
        } else {
            execData->halt = true; // user pressed cancel in modal, halt vm
            return;
        }
        stack.push_back({TAG_STRING, input});
    }},
    {0x05, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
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

        stack.push_back({TAG_INT, static_cast<int64_t>(num)});
    }},
    {0x06, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
        auto value = stack.back(); stack.pop_back();

        int num = 0;
        if(value.type == TAG_INT) num = getInt(value);

        std::string str = std::to_string(num);
        stack.push_back({TAG_STRING, str});
    }},
    {0x07, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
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

        stack.push_back({TAG_FLOAT, num});
    }},
    {0x08, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
        auto value = stack.back(); stack.pop_back();

        double num = 0.0;
        if(value.type == TAG_FLOAT) num = std::get<double>(value.data);
        else if(value.type == TAG_INT) num = static_cast<double>(getInt(value));

        std::string str = std::to_string(num);
        stack.push_back({TAG_STRING, str});
    }},
    {0xA0, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
        auto value = stack.back(); stack.pop_back();
        if(value.type != TAG_STRING) {
            consoleOut.vmPrint("assertCapability failed: invalid value type\n");
            return;
        }
        auto str = std::get<std::string>(value.data);
        auto it = capabilitySet.find(str);
        if(it == capabilitySet.end()) {
            std::stringstream ss;
            ss << "assertCapability failed: capability " << str << " is not present\n";
            consoleOut.vmPrint(ss.str());
            return;
        }
    }},
    {0xA1, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
        auto value = stack.back(); stack.pop_back();

        auto filename = std::get<std::string>(value.data);

        auto stream = new std::fstream(filename, std::ios::in | std::ios::out | std::ios::trunc);
        if(!stream->is_open()) {
            delete stream;
            throw std::runtime_error("openFile failed: unable to open file " + filename);
        }

        fileHandles[fileHandleId] = stream;

        stack.push_back({TAG_INT, static_cast<int64_t>(fileHandleId++)});
    }},
    {0xA2, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
        auto handle = getInt(stack.back()); stack.pop_back();
        auto value = stack.back(); stack.pop_back();

        auto valueToWrite = std::get<std::string>(value.data);

        auto it = fileHandles.find(handle);
        if(it != fileHandles.end()) {
            auto f = it->second;
            *f << valueToWrite;
            f->flush();
        } else {
            throw std::runtime_error("writeFile failed: invalid file handle");
        }
    }},
    {0xA3, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
        auto handle = getInt(stack.back()); stack.pop_back();

        auto it = fileHandles.find(handle);
        if(it != fileHandles.end()) {
            auto f = it->second;
            f->flush();
            f->clear();
            f->seekg(0, std::ios::beg);
            std::string contents((std::istreambuf_iterator<char>(*f)), std::istreambuf_iterator<char>());
            f->clear();

            stack.push_back({TAG_STRING, contents});
        } else {
            throw std::runtime_error("readFile failed: invalid file handle");
        }
    }},
    {0xA4, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
        auto handle = getInt(stack.back()); stack.pop_back();

        auto it = fileHandles.find(handle);
        if(it != fileHandles.end()) {
            auto f = it->second;
            f->close();
            delete f;
            fileHandles.erase(it);
        } else {
            throw std::runtime_error("closeFile failed: invalid file handle");
        }
    }},
    {0xA5, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
        auto seed = getInt(stack.back()); stack.pop_back();
        rngEngine.seed(seed);
    }},
    {0xA6, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
        static std::uniform_real_distribution<double> dist(0.0, 1.0);
        double val = dist(rngEngine);
        stack.push_back({TAG_FLOAT, val});
    }},
    {0xA7, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
        auto max = getInt(stack.back()); stack.pop_back();
        auto min = getInt(stack.back()); stack.pop_back();

        std::uniform_int_distribution<int64_t> dist(min, max); 
        int64_t val = dist(rngEngine);

        stack.push_back({TAG_INT, val});
    }},
        {0xA8, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
        auto bodyOutVarIndex = getInt(stack.back()); stack.pop_back();
        auto body = std::get<std::string>(stack.back().data); stack.pop_back();
        auto headerStr = std::get<std::string>(stack.back().data); stack.pop_back();
        auto url = std::get<std::string>(stack.back().data); stack.pop_back();
        auto method = std::get<std::string>(stack.back().data); stack.pop_back();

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

        std::string contentType = "application/octet-stream";
        for (auto it = headers.begin(); it != headers.end(); ) {
            if (toUpper(it->first) == "CONTENT-TYPE") {
                contentType = it->second;
                it = headers.erase(it);
            } else {
                ++it;
            }
        }

        httplib::Result res;
        if (m == "GET") {
            res = cli.Get(path, headers);
        } else if (m == "POST") {
            res = cli.Post(path, headers, body, contentType);
        } else if (m == "PUT") {
            res = cli.Put(path, headers, body, contentType);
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

        writeVariable(execData, bodyOutVarIndex, TAG_STRING, outResponse);
        stack.push_back({TAG_INT, static_cast<int64_t>(outStatus)});
    }},
    {0xA9, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
        auto value = stack.back(); stack.pop_back();

        auto str = std::get<std::string>(value.data);
        stack.push_back({TAG_INT, static_cast<int64_t>(str.size())});
    }},
    {0xAA, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
        auto lenArg = getInt(stack.back()); stack.pop_back();
        auto startArg = getInt(stack.back()); stack.pop_back();
        auto value = stack.back(); stack.pop_back();

        auto str = std::get<std::string>(value.data);

        std::string result;
        if (startArg >= 0 && static_cast<size_t>(startArg) < str.size()) {
            result = str.substr(startArg, lenArg);
        }

        stack.push_back({TAG_STRING, result});
    }},
    {0xAB, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
        auto needleVal = stack.back(); stack.pop_back();
        auto strVal = stack.back(); stack.pop_back();

        auto str = std::get<std::string>(strVal.data);
        auto needle = std::get<std::string>(needleVal.data);

        auto pos = str.find(needle);
        int64_t result = (pos == std::string::npos) ? -1 : static_cast<int64_t>(pos);

        stack.push_back({TAG_INT, result});
    }},
    {0xAC, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
        auto upperFlag = getInt(stack.back()); stack.pop_back();
        auto value = stack.back(); stack.pop_back();

        auto str = std::get<std::string>(value.data);

        if (upperFlag) {
            std::transform(str.begin(), str.end(), str.begin(), ::toupper);
        } else {
            std::transform(str.begin(), str.end(), str.begin(), ::tolower);
        }

        stack.push_back({TAG_STRING, str});
    }},
    {0xAD, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
        auto value = stack.back(); stack.pop_back();

        auto str = std::get<std::string>(value.data);

        const char* ws = " \t\n\r\f\v";
        size_t start = str.find_first_not_of(ws);
        size_t end = str.find_last_not_of(ws);

        std::string result = (start == std::string::npos) ? "" : str.substr(start, end - start + 1);

        stack.push_back({TAG_STRING, result});
    }},
    {0xD0, [](VMExecutionData* execData) {
        auto& stack = execData->stack;

        JNIEnv* env = getJniEnvForCurrentThread();
        jclass cls = env->GetObjectClass(g_activityGlobalRef);
        jmethodID mid = env->GetMethodID(cls, "deviceInfo", "()Ljava/lang/String;");
        jstring result = (jstring)env->CallObjectMethod(g_activityGlobalRef, mid);
        const char* cstr = env->GetStringUTFChars(result, nullptr);
        std::string deviceInfo(cstr);
        env->ReleaseStringUTFChars(result, cstr);
        env->DeleteLocalRef(result);
        env->DeleteLocalRef(cls);

        stack.push_back({TAG_STRING, deviceInfo});
    }},
    {0xD1, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
        auto value = stack.back(); stack.pop_back();
        auto string = std::get<std::string>(value.data);

        JNIEnv* env = getJniEnvForCurrentThread();
        jclass cls = env->GetObjectClass(g_activityGlobalRef);
        jmethodID mid = env->GetMethodID(cls, "toast", "(Ljava/lang/String;)V");
        jstring jstr = env->NewStringUTF(string.c_str());
        env->CallVoidMethod(g_activityGlobalRef, mid, jstr);
        env->DeleteLocalRef(jstr);
        env->DeleteLocalRef(cls);
    }},
    {0xD2, [](VMExecutionData* execData) {
        auto& stack = execData->stack;

        JNIEnv* env = getJniEnvForCurrentThread();
        jclass cls = env->GetObjectClass(g_activityGlobalRef);
        jmethodID mid = env->GetMethodID(cls, "batteryLevel", "()I");
        jint result = env->CallIntMethod(g_activityGlobalRef, mid);
        env->DeleteLocalRef(cls);

        stack.push_back({TAG_INT, static_cast<int64_t>(result)});
    }},
    {0xD3, [](VMExecutionData* execData) {
        auto& stack = execData->stack;
        auto millisVal = stack.back(); stack.pop_back();
        auto millis = getInt(millisVal);

        JNIEnv* env = getJniEnvForCurrentThread();
        jclass cls = env->GetObjectClass(g_activityGlobalRef);
        jmethodID mid = env->GetMethodID(cls, "vibrate", "(J)V");
        env->CallVoidMethod(g_activityGlobalRef, mid, (jlong)millis);
        env->DeleteLocalRef(cls);
    }},
};