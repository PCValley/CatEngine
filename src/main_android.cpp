// Starts the engine on Android, in place of main.cpp. The app's Java part (packaging/android) only hides the system bars.

#include <android/asset_manager.h>
#include <android/log.h>
#include <android_native_app_glue.h>

#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <streambuf>
#include <string>

#include "core/Engine.h"
#include "core/GameInfo.h"
#include "platform/Android.h"

namespace {

// Sends a stream to Android's log, line by line: adb logcat -s CatEngine
class LogBuffer : public std::streambuf {
public:
    explicit LogBuffer(int priority) : priority_(priority) {}

protected:
    int overflow(int c) override {
        if (c == '\n') {
            __android_log_write(priority_, "CatEngine", line_.c_str());
            line_.clear();
        } else if (c != EOF) {
            line_ += static_cast<char>(c);
        }
        return c == EOF ? 0 : c;
    }

private:
    int priority_;
    std::string line_;
};

bool readAsset(AAssetManager* assets, const std::string& name, std::string& out) {
    AAsset* asset = AAssetManager_open(assets, name.c_str(), AASSET_MODE_BUFFER);
    if (!asset) return false;
    const auto size = static_cast<size_t>(AAsset_getLength64(asset));
    const void* data = AAsset_getBuffer(asset);
    if (data) out.assign(static_cast<const char*>(data), size);
    AAsset_close(asset);
    return data != nullptr;
}

// The engine reads the game folder with ordinary file calls, which can't see inside the app's package. This copies it
// to the app's own storage, once for each version. files.txt, made by tools/package-android.sh, starts with an ID for
// the game folder's contents, then lists its files.
bool unpackGame(AAssetManager* assets, const std::filesystem::path& target) {
    std::string list;
    if (!readAsset(assets, "files.txt", list)) return false;
    const std::filesystem::path stamp = target / ".unpacked";
    std::istringstream lines(list);
    std::string id, have;
    std::getline(lines, id);
    std::getline(std::ifstream(stamp) >> std::ws, have);
    if (have == id) return true;

    std::error_code ec;
    std::filesystem::remove_all(target, ec);
    std::string file, body;
    while (std::getline(lines, file)) {
        if (file.empty()) continue;
        const std::filesystem::path path = target / file;
        std::filesystem::create_directories(path.parent_path(), ec);
        std::ofstream out(path, std::ios::binary);
        if (!readAsset(assets, "game/" + file, body) || !out.write(body.data(), static_cast<std::streamsize>(body.size()))) {
            std::cerr << "could not unpack " << file << "\n";
            return false;
        }
    }
    // Written last, so a copy that was cut short is made again.
    std::ofstream(stamp) << id << "\n";
    return true;
}

}  // namespace

void android_main(android_app* app) {
    LogBuffer info(ANDROID_LOG_INFO), errors(ANDROID_LOG_ERROR);
    std::streambuf* oldOut = std::cout.rdbuf(&info);
    std::streambuf* oldErr = std::cerr.rdbuf(&errors);
    pv::setAndroidApp(app);
    try {
        const std::filesystem::path data = app->activity->internalDataPath;
        if (!unpackGame(app->activity->assetManager, data / "game")) std::cerr << "the game folder is missing\n";
        pv::EngineOptions options;
        options.gameDir = (data / "game").string();
        options.saveFolder = data.string();  // an absolute folder: settings here, and saves in saves/
        pv::Engine engine(options);
        engine.run();
    } catch (const std::exception& e) {
        std::cerr << pv::gameInfo().name << " stopped: " << e.what() << "\n";
    }

    // Close the app if the game ended by itself, then wait for Android to say it is gone.
    if (!app->destroyRequested) ANativeActivity_finish(app->activity);
    while (!app->destroyRequested) {
        android_poll_source* source = nullptr;
        if (ALooper_pollOnce(-1, nullptr, nullptr, reinterpret_cast<void**>(&source)) >= 0 && source) {
            source->process(app, source);
        }
    }
    pv::setAndroidApp(nullptr);
    app->activity->vm->DetachCurrentThread();
    std::cout.rdbuf(oldOut);
    std::cerr.rdbuf(oldErr);
}
