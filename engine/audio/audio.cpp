#include "audio/audio.h"

#include <algorithm>
#include <cmath>

#include "core/event_bus.h"
#include "core/file_watcher.h"
#include "core/files.h"
#include "core/log.h"
#include "core/profiler.h"
#include "core/resource_report.h"
#include "core/settings.h"
#include "platform/engine.h"
#include "platform/engine_events.h"
#include "script/lua_vm.h"

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

namespace px {

namespace {
constexpr int RATE = 48000;
constexpr int MAX_VOICES = 48;
const SDL_AudioSpec MIX_SPEC{SDL_AUDIO_F32, 2, RATE};
}  // namespace

bool Audio::init(Engine& engine) {
    const Settings& s = engine.settings;
    masterVolume = (float)s.getNumber("audio.master", masterVolume);
    sfxVolume = (float)s.getNumber("audio.sfx", sfxVolume);
    musicVolume = (float)s.getNumber("audio.music", musicVolume);
    jobs_ = &engine.jobs;
    events_ = &engine.events;
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &MIX_SPEC, callback, this);
    if (!stream_) {
        Log::warn("No audio device: {}", SDL_GetError());
        return false;
    }
    SDL_ResumeAudioStreamDevice(stream_);
    loadSounds();
    return true;
}

void Audio::saveSettings(Settings& s) {
    s.set("audio.master", (double)masterVolume);
    s.set("audio.sfx", (double)sfxVolume);
    s.set("audio.music", (double)musicVolume);
}

void Audio::watchFiles(FileWatcher& watcher) {
    watcher.watch("sound definitions", definitionFiles(), [this, &watcher](auto&) {
        loadSounds();
        watchFiles(watcher);
    });
    watcher.watch("sounds", soundFiles(), [this](const std::vector<std::string>& changed) { reloadFiles(changed); });
}

Audio::~Audio() {
    if (jobs_) jobs_->wait(decoding_);  // the jobs write into this object
}

void Audio::shutdown() {
    jobs_->wait(decoding_);
    decoded_.clear();
    if (stream_) SDL_DestroyAudioStream(stream_);
    stream_ = nullptr;
    std::lock_guard lock(mutex_);
    voices_.clear();
    sounds_.clear();
    samples_.clear();
}

std::shared_ptr<Sample> Audio::loadFile(const std::string& rel) {
    auto bytes = Files::read(rel);
    if (!bytes) {
        Log::warn("Sound not found: {}", rel);
        return nullptr;
    }
    SDL_AudioSpec spec{};
    Uint8* raw = nullptr;
    Uint32 rawLen = 0;
    short* vorbis = nullptr;
    bool ogg = rel.size() > 4 && rel.compare(rel.size() - 4, 4, ".ogg") == 0;
    if (ogg) {
        int channels = 0, rate = 0;
        int frames = stb_vorbis_decode_memory(reinterpret_cast<const unsigned char*>(bytes->data()), (int)bytes->size(),
                                              &channels, &rate, &vorbis);
        if (frames <= 0) {
            Log::warn("Cannot decode {}", rel);
            return nullptr;
        }
        spec = {SDL_AUDIO_S16, channels, rate};
        raw = reinterpret_cast<Uint8*>(vorbis);
        rawLen = (Uint32)(frames * channels * sizeof(short));
    } else {
        SDL_IOStream* io = SDL_IOFromConstMem(bytes->data(), bytes->size());
        if (!SDL_LoadWAV_IO(io, true, &spec, &raw, &rawLen)) {
            Log::warn("Cannot decode {}: {}", rel, SDL_GetError());
            return nullptr;
        }
    }
    Uint8* converted = nullptr;
    int convertedLen = 0;
    bool ok = SDL_ConvertAudioSamples(&spec, raw, (int)rawLen, &MIX_SPEC, &converted, &convertedLen);
    if (ogg) free(vorbis);
    else SDL_free(raw);
    if (!ok) {
        Log::warn("Cannot convert {}: {}", rel, SDL_GetError());
        return nullptr;
    }
    auto s = std::make_shared<Sample>();
    s->data.assign(reinterpret_cast<float*>(converted), reinterpret_cast<float*>(converted) + convertedLen / sizeof(float));
    SDL_free(converted);
    return s;
}

bool Audio::loadSounds() {
    LuaVM vm;
    lua_State* L = vm.L();
    vm.runString("__sounds = {} function sound(t) table.insert(__sounds, t) end", "=sound prelude");
    defFiles_ = Files::list("sounds", ".lua");
    bool ok = true;
    for (const std::string& f : defFiles_) ok &= vm.runFile(f);

    std::map<std::string, Sound, std::less<>> next;
    lua_getglobal(L, "__sounds");
    int n = (int)lua_rawlen(L, -1);
    for (int i = 1; i <= n; ++i) {
        lua_rawgeti(L, -1, i);
        int t = lua_gettop(L);
        std::string id = lua::str(L, t, "id");
        Sound d;
        d.volume = (float)lua::num(L, t, "volume", 1);
        d.music = lua::boolean(L, t, "music", false);
        std::vector<double> pitch = lua::numbers(L, t, "pitch");
        if (pitch.size() == 2) d.pitchMin = (float)pitch[0], d.pitchMax = (float)pitch[1];
        for (const std::string& f : lua::strings(L, t, "files")) d.files.push_back("sounds/" + f);
        if (!id.empty()) next[id] = std::move(d);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);

    // Files not decoded yet, in parallel (a failed one is tried again on the next reload).
    std::vector<std::string> fresh;
    for (auto& [id, d] : next)
        for (const std::string& f : d.files)
            if (!samples_.count(f) && std::find(fresh.begin(), fresh.end(), f) == fresh.end()) fresh.push_back(f);
    std::vector<std::shared_ptr<Sample>> decoded(fresh.size());
    {
        PROFILE("decode sounds");
        jobs_->parallelFor((int)fresh.size(), [&](int i) { decoded[i] = loadFile(fresh[i]); });
    }
    for (size_t i = 0; i < fresh.size(); ++i)
        if (decoded[i]) samples_[fresh[i]] = std::move(decoded[i]);
    // Forget files no sound uses any more.
    std::erase_if(samples_, [&](const auto& kv) {
        for (auto& [id, d] : next)
            if (std::find(d.files.begin(), d.files.end(), kv.first) != d.files.end()) return false;
        return true;
    });
    for (auto& [id, d] : next) resolveVariants(d);
    std::lock_guard lock(mutex_);
    sounds_.assign(std::move(next));  // in place: handles stay; voices keep their samples through shared_ptr
    Log::info("Sounds: {} loaded, {} file(s) decoded", sounds_.size(), fresh.size());
    return ok;
}

// Variants keep the order of `files`; a file that failed to decode is left out.
void Audio::resolveVariants(Sound& sound) const {
    sound.variants.clear();
    for (const std::string& f : sound.files)
        if (auto it = samples_.find(f); it != samples_.end()) sound.variants.push_back(it->second);
}

void Audio::reloadFiles(const std::vector<std::string>& changed) {
    for (const std::string& rel : changed)
        jobs_->submit(
            [this, rel] {
                std::shared_ptr<Sample> sample = loadFile(rel);
                std::lock_guard lock(decodedMutex_);
                decoded_.emplace_back(rel, std::move(sample));
            },
            &decoding_);
}

void Audio::update() {
    if (!decoding_.done()) return;  // the whole batch at once
    std::vector<std::pair<std::string, std::shared_ptr<Sample>>> done;
    {
        std::lock_guard lock(decodedMutex_);
        done.swap(decoded_);
    }
    if (done.empty()) return;
    int replaced = 0;
    // A file that fails to decode (still being written?) keeps its old sound.
    for (auto& [rel, sample] : done)
        if (sample) samples_[rel] = std::move(sample), ++replaced;
    {
        std::lock_guard lock(mutex_);
        sounds_.forEach([&](const std::string&, Sound& d) { resolveVariants(d); });
    }
    Log::info("Sounds: {} file(s) decoded in the background", replaced);
    events_->emit(ResourcesReloaded{"sounds", replaced});
}

void Audio::report(ResourceReport& out) const {
    size_t cpu = 0;
    for (auto& [path, sample] : samples_) cpu += sample->data.size() * sizeof(float);
    std::lock_guard lock(mutex_);
    out.add("Звуки", (int)sounds_.size(), cpu);
    out.loading += decoding_.pending();
}

std::vector<std::string> Audio::soundFiles() const {
    std::vector<std::string> out;
    std::lock_guard lock(mutex_);
    sounds_.forEach([&](const std::string&, const Sound& d) { out.insert(out.end(), d.files.begin(), d.files.end()); });
    return out;
}

std::vector<std::string> Audio::soundIds() const {
    std::vector<std::string> out;
    std::lock_guard lock(mutex_);
    sounds_.forEach([&](const std::string& id, const Sound&) { out.push_back(id); });
    return out;
}

SoundHandle Audio::soundHandle(std::string_view id) {
    std::lock_guard lock(mutex_);
    return sounds_.handle(id);
}

void Audio::play(std::string_view id, float volume, float pan) {
    if (!stream_ || id.empty()) return;
    std::lock_guard lock(mutex_);
    SoundHandle h = sounds_.find(id);
    if (!sounds_.loaded(h)) {
        Log::warn("Unknown sound '{}'", id);
        return;
    }
    playLocked(h, volume, pan);
}

void Audio::play(SoundHandle h, float volume, float pan) {
    if (!stream_) return;
    std::lock_guard lock(mutex_);
    if (!sounds_.loaded(h)) {
        Log::warn("Unknown sound '{}'", sounds_.id(h));
        return;
    }
    playLocked(h, volume, pan);
}

void Audio::playLocked(SoundHandle h, float volume, float pan) {
    const Sound& d = sounds_.get(h);
    if (d.variants.empty() || voices_.size() >= MAX_VOICES) return;
    rng_ = rng_ * 1664525u + 1013904223u;
    float r = (rng_ >> 8) / float(1 << 24);
    Voice v;
    v.sample = d.variants[(rng_ >> 4) % d.variants.size()];
    v.step = d.pitchMin + (d.pitchMax - d.pitchMin) * r;
    pan = std::clamp(pan, -1.f, 1.f);
    float vol = volume * d.volume;
    v.left = vol * std::min(1.f, 1 - pan);
    v.right = vol * std::min(1.f, 1 + pan);
    voices_.push_back(std::move(v));
}

void Audio::playMusic(std::string_view id, float volume) {
    SoundHandle h;
    {
        std::lock_guard lock(mutex_);
        h = sounds_.find(id);
    }
    playMusic(h, volume);
}

void Audio::playMusic(SoundHandle h, float volume) {
    stopMusic();
    std::lock_guard lock(mutex_);
    if (!sounds_.loaded(h) || sounds_.get(h).variants.empty()) return;
    const Sound& d = sounds_.get(h);
    Voice v;
    v.sample = d.variants.front();
    v.left = v.right = volume * d.volume;
    v.loop = v.music = true;
    voices_.push_back(std::move(v));
}

void Audio::stopMusic() {
    std::lock_guard lock(mutex_);
    std::erase_if(voices_, [](const Voice& v) { return v.music; });
}

void SDLCALL Audio::callback(void* self, SDL_AudioStream* stream, int additional, int) {
    auto* a = static_cast<Audio*>(self);
    int frames = additional / (int)(sizeof(float) * 2);
    if (frames <= 0) return;
    a->mixBuffer_.assign((size_t)frames * 2, 0.f);
    a->mix(a->mixBuffer_.data(), frames);
    SDL_PutAudioStreamData(stream, a->mixBuffer_.data(), frames * (int)sizeof(float) * 2);
}

void Audio::mix(float* out, int frames) {
    std::lock_guard lock(mutex_);
    for (Voice& v : voices_) {
        const std::vector<float>& d = v.sample->data;
        size_t total = v.sample->frames();
        float gain = masterVolume * (v.music ? musicVolume : sfxVolume);
        if (total < 2) {
            v.loop = false;
            v.pos = (double)total;
            continue;
        }
        for (int f = 0; f < frames; ++f) {
            if (v.pos + 1 >= total) {
                if (!v.loop) break;
                v.pos = 0;
            }
            // Linear interpolation lets voices play at any pitch.
            size_t i = (size_t)v.pos;
            float t = (float)(v.pos - i);
            float l = d[i * 2] + (d[i * 2 + 2] - d[i * 2]) * t;
            float r = d[i * 2 + 1] + (d[i * 2 + 3] - d[i * 2 + 1]) * t;
            out[f * 2] += l * v.left * gain;
            out[f * 2 + 1] += r * v.right * gain;
            v.pos += v.step;
        }
    }
    std::erase_if(voices_, [](const Voice& v) { return !v.loop && v.pos + 1 >= v.sample->frames(); });
    for (int i = 0; i < frames * 2; ++i) out[i] = std::tanh(out[i]);  // soft clip instead of harsh distortion
}

}  // namespace px
