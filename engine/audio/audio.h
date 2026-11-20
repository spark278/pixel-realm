#pragma once
#include <SDL3/SDL.h>

#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/job_system.h"
#include "core/resource_table.h"
#include "platform/subsystem.h"

namespace px {

class EventBus;

// Decoded sound file: interleaved stereo float at 48 kHz.
struct Sample {
    std::vector<float> data;
    size_t frames() const { return data.size() / 2; }
};

// A sound from sounds/*.lua: its files (paths under data/) and their decoded variants.
struct Sound {
    std::vector<std::shared_ptr<Sample>> variants;
    float volume = 1, pitchMin = 1, pitchMax = 1;
    bool music = false;
    std::vector<std::string> files;
};
using SoundHandle = Handle<Sound>;

// Software mixer on top of one SDL audio stream (stereo float, 48 kHz).
// Sounds are described in data/sounds/*.lua:
//   sound{ id = "chop", files = {"chop_1.wav", "chop_2.wav"}, volume = 0.8, pitch = {0.9, 1.1} }
// A random file and pitch from the ranges is chosen on every play, so repeats don't sound robotic.
// Volumes are kept in the settings file (audio.master/sfx/music). Without an audio device (or with
// AppConfig::audio off) the subsystem stays inactive and every play is silently ignored.
// Sound files are decoded in parallel on the engine's JobSystem and kept per file, so a reload decodes
// only files it has not seen. A changed sound file is decoded in the background and replaced in
// update() (then ResourcesReloaded{"sounds"} goes out); a changed sounds/*.lua is re-read right away.
// Sounds live in stable slots like sprites: soundHandle("coin") once, play(handle) without a string lookup.
class Audio : public Subsystem {
public:
    const char* name() const override { return "audio"; }
    bool init(Engine& engine) override;
    void shutdown() override;
    void watchFiles(FileWatcher& watcher) override;
    void reload() override { loadSounds(); }
    void update() override;  // swaps in sound files decoded in the background
    void saveSettings(Settings& settings) override;
    void report(ResourceReport& out) const override;
    ~Audio() override;

    bool loadSounds();  // (re)reads every sounds/*.lua and decodes the files not decoded yet
    // Decodes the changed files in the background; update() puts them in once all are done.
    void reloadFiles(const std::vector<std::string>& changed);
    std::vector<std::string> definitionFiles() const { return defFiles_; }
    std::vector<std::string> soundFiles() const;

    // Made when the id is unknown, so it starts working when a reload defines the sound.
    SoundHandle soundHandle(std::string_view id);
    // pan: -1 left .. 1 right
    void play(SoundHandle sound, float volume = 1.f, float pan = 0.f);
    void play(std::string_view id, float volume = 1.f, float pan = 0.f);
    void playMusic(SoundHandle sound, float volume = 0.6f);
    void playMusic(std::string_view id, float volume = 0.6f);
    void stopMusic();

    float masterVolume = 0.8f;
    float sfxVolume = 1.f;
    float musicVolume = 1.f;
    std::vector<std::string> soundIds() const;  // defined sounds, in id order

private:
    struct Voice {
        std::shared_ptr<Sample> sample;
        double pos = 0, step = 1;
        float left = 1, right = 1;
        bool loop = false, music = false;
    };

    static void SDLCALL callback(void* self, SDL_AudioStream* stream, int additional, int total);
    void mix(float* out, int frames);
    static std::shared_ptr<Sample> loadFile(const std::string& rel);  // any thread
    void playLocked(SoundHandle h, float volume, float pan);
    void resolveVariants(Sound& sound) const;  // from samples_

    SDL_AudioStream* stream_ = nullptr;
    JobSystem* jobs_ = nullptr;
    EventBus* events_ = nullptr;
    mutable std::mutex mutex_;  // sounds_ and voices_: play() and the audio callback
    ResourceTable<Sound> sounds_;
    std::map<std::string, std::shared_ptr<Sample>> samples_;  // decoded files by path; main thread
    JobGroup decoding_;
    std::mutex decodedMutex_;
    std::vector<std::pair<std::string, std::shared_ptr<Sample>>> decoded_;  // finished, not applied yet
    std::vector<Voice> voices_;
    std::vector<float> mixBuffer_;
    std::vector<std::string> defFiles_;
    uint32_t rng_ = 12345;
};

}  // namespace px
