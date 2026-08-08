#pragma once

#include <memory>
#include <string>

namespace timer_tool {

class AudioPlayer {
public:
    AudioPlayer();
    ~AudioPlayer();

    AudioPlayer(const AudioPlayer&) = delete;
    AudioPlayer& operator=(const AudioPlayer&) = delete;

    [[nodiscard]] bool isAvailable() const;
    [[nodiscard]] bool play(const std::string& path, bool shouldLoop);
    void stop();
    void setVolume(int volume);
    [[nodiscard]] const std::string& lastError() const;

private:
    struct Implementation;
    std::unique_ptr<Implementation> implementation_;
};

} // namespace timer_tool
