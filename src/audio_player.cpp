#include "audio_player.hpp"

#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

#include <algorithm>

namespace timer_tool {

struct AudioPlayer::Implementation {
    ma_engine engine{};
    ma_sound sound{};
    bool isEngineInitialized{};
    bool isSoundInitialized{};
    float volume{0.8F};
    std::string lastError;
};

AudioPlayer::AudioPlayer() : implementation_(std::make_unique<Implementation>()) {
    const auto result = ma_engine_init(nullptr, &implementation_->engine);
    implementation_->isEngineInitialized = result == MA_SUCCESS;
    if (!implementation_->isEngineInitialized) {
        implementation_->lastError = ma_result_description(result);
    }
}

AudioPlayer::~AudioPlayer() {
    stop();
    if (implementation_->isEngineInitialized) {
        ma_engine_uninit(&implementation_->engine);
    }
}

bool AudioPlayer::isAvailable() const {
    return implementation_->isEngineInitialized;
}

bool AudioPlayer::play(const std::string& path, bool shouldLoop) {
    stop();
    implementation_->lastError.clear();
    if (path.empty()) {
        return true;
    }
    if (!implementation_->isEngineInitialized) {
        implementation_->lastError = "The audio output device is unavailable.";
        return false;
    }

    const auto result = ma_sound_init_from_file(&implementation_->engine, path.c_str(), MA_SOUND_FLAG_STREAM, nullptr,
                                                nullptr, &implementation_->sound);
    if (result != MA_SUCCESS) {
        implementation_->lastError = ma_result_description(result);
        return false;
    }

    implementation_->isSoundInitialized = true;
    ma_sound_set_volume(&implementation_->sound, implementation_->volume);
    ma_sound_set_looping(&implementation_->sound, shouldLoop ? MA_TRUE : MA_FALSE);
    const auto startResult = ma_sound_start(&implementation_->sound);
    if (startResult != MA_SUCCESS) {
        implementation_->lastError = ma_result_description(startResult);
        stop();
        return false;
    }
    return true;
}

void AudioPlayer::stop() {
    if (!implementation_->isSoundInitialized) {
        return;
    }
    ma_sound_stop(&implementation_->sound);
    ma_sound_uninit(&implementation_->sound);
    implementation_->isSoundInitialized = false;
}

void AudioPlayer::setVolume(int volume) {
    implementation_->volume = static_cast<float>(std::clamp(volume, 0, 100)) / 100.0F;
    if (implementation_->isSoundInitialized) {
        ma_sound_set_volume(&implementation_->sound, implementation_->volume);
    }
}

const std::string& AudioPlayer::lastError() const {
    return implementation_->lastError;
}

} // namespace timer_tool
