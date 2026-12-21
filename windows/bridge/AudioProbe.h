#pragma once
#include "AudioFeed.h"
#include "flutter_common.h"
#include "task_runner.h"
#include <atomic>
#include <memory>
#include <thread>

namespace easylink {
// Owned by FlutterWebRTC, destroyed before the plugin's TaskRunnerWindows.
// Enumerating and checking the driver must not initialize or block WebRTC.
class AudioProbe final {
public:
    ~AudioProbe() {
        *alive_ = false;
        if (worker_.joinable()) worker_.join();
    }

    void Query(TaskRunner* runner, std::unique_ptr<MethodResultProxy> result) {
        if (!runner || busy_.exchange(true)) {
            result->Success(EncodableValue(std::string(runner ? "busy" : "unavailable")));
            return;
        }
        if (worker_.joinable()) worker_.join();
        std::shared_ptr<MethodResultProxy> reply(std::move(result));
        worker_ = std::thread([this, runner, reply, alive = alive_] {
            const auto status = AudioFeed::Status();
            if (*alive) runner->EnqueueTask([alive, reply, status] {
                if (*alive) reply->Success(EncodableValue(status));
            });
            busy_ = false;
        });
    }

private:
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>(true);
    std::atomic<bool> busy_{false};
    std::thread worker_;
};
} // namespace easylink
