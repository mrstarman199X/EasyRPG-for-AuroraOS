/* AuroraOS audio backend.
 *
 * Aurora's C SDK accepts complete PCM WAV files, not streaming callbacks.
 * This adapter decodes in small blocks to a temporary mono WAV on the SD card,
 * then asks the OS audio core to load it into its separate 10 MB audio pool.
 * The conversion therefore does not keep a whole decoded track and a second
 * converted copy in the app's 16 MB heap.
 */
#include "audio.h"

#include <aurora_app.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

#include "audio_decoder.h"
#include "audio_secache.h"
#include "output.h"

namespace {
constexpr uint32_t kPreferredRate = 22050;
constexpr size_t kAudioPoolBudget = 8 * 1024 * 1024;
constexpr size_t kDecodeChunk = 8192;
constexpr size_t kWriteChunk = 4096;

size_t sample_size(AudioDecoderBase::Format format) {
    switch (format) {
    case AudioDecoderBase::Format::S8:
    case AudioDecoderBase::Format::U8: return 1;
    case AudioDecoderBase::Format::S16:
    case AudioDecoderBase::Format::U16: return 2;
    case AudioDecoderBase::Format::S32:
    case AudioDecoderBase::Format::U32:
    case AudioDecoderBase::Format::F32: return 4;
    }
    return 0;
}

int16_t sample_s16(const uint8_t* p, AudioDecoderBase::Format fmt) {
    switch (fmt) {
    case AudioDecoderBase::Format::S8:
        return static_cast<int16_t>(static_cast<int8_t>(*p)) * 256;
    case AudioDecoderBase::Format::U8:
        return static_cast<int16_t>(static_cast<int>(*p) - 128) * 256;
    case AudioDecoderBase::Format::S16: {
        int16_t v; std::memcpy(&v, p, sizeof(v)); return v;
    }
    case AudioDecoderBase::Format::U16: {
        uint16_t v; std::memcpy(&v, p, sizeof(v));
        return static_cast<int16_t>(static_cast<int32_t>(v) - 32768);
    }
    case AudioDecoderBase::Format::S32: {
        int32_t v; std::memcpy(&v, p, sizeof(v));
        return static_cast<int16_t>(v >> 16);
    }
    case AudioDecoderBase::Format::U32: {
        uint32_t v; std::memcpy(&v, p, sizeof(v));
        return static_cast<int16_t>((static_cast<int64_t>(v) -
                                     2147483648LL) >> 16);
    }
    case AudioDecoderBase::Format::F32: {
        float v; std::memcpy(&v, p, sizeof(v));
        v = std::max(-1.0f, std::min(1.0f, v));
        return static_cast<int16_t>(v * 32767.0f);
    }
    }
    return 0;
}

void put16(std::ofstream& f, uint16_t v) {
    const char b[2] = {static_cast<char>(v), static_cast<char>(v >> 8)};
    f.write(b, sizeof(b));
}
void put32(std::ofstream& f, uint32_t v) {
    const char b[4] = {static_cast<char>(v), static_cast<char>(v >> 8),
                       static_cast<char>(v >> 16), static_cast<char>(v >> 24)};
    f.write(b, sizeof(b));
}

void write_wave_header(std::ofstream& f, uint32_t sample_rate,
                       uint32_t data_bytes) {
    f.seekp(0, std::ios::beg);
    f.write("RIFF", 4);
    put32(f, data_bytes + 36);
    f.write("WAVEfmt ", 8);
    put32(f, 16);
    put16(f, 1); // PCM
    put16(f, 1); // mono
    put32(f, sample_rate);
    put32(f, sample_rate * 2);
    put16(f, 2); // block align
    put16(f, 16); // bits per sample
    f.write("data", 4);
    put32(f, data_bytes);
}

bool decode_to_wave(const std::string& path, AudioDecoderBase& decoder,
                    int pitch, size_t& pcm_bytes, uint32_t& wave_rate) {
    int frequency = 0, channels = 0;
    AudioDecoderBase::Format format = AudioDecoderBase::Format::S16;
    decoder.GetFormat(frequency, format, channels);
    const size_t bytes_per_sample = sample_size(format);
    if (frequency <= 0 || channels < 1 || channels > 2 ||
        bytes_per_sample == 0) return false;

    const size_t frame_bytes = bytes_per_sample * static_cast<size_t>(channels);
    const size_t block_bytes = (kDecodeChunk / frame_bytes) * frame_bytes;
    if (block_bytes == 0) return false;

    // The SDK halves sources above 32 kHz while loading. Downsample those
    // ourselves so pitch, track duration and loop speed remain deterministic.
    const uint32_t base_rate = frequency > 32000
        ? kPreferredRate : static_cast<uint32_t>(frequency);
    const int safe_pitch = std::max(50, std::min(200, pitch));
    wave_rate = std::max<uint32_t>(1, std::min<uint32_t>(32000,
        base_rate * static_cast<uint32_t>(safe_pitch) / 100));
    const uint32_t resample_rate = std::max<uint32_t>(1,
        wave_rate * 100 / static_cast<uint32_t>(safe_pitch));

    std::ofstream file(path.c_str(), std::ios::binary | std::ios::trunc);
    if (!file) return false;
    char empty_header[44] = {};
    file.write(empty_header, sizeof(empty_header));

    std::vector<uint8_t> decoded(kDecodeChunk + frame_bytes);
    std::vector<uint8_t> output;
    output.reserve(kWriteChunk);

    size_t carry = 0;
    uint64_t source_index = 0;
    uint64_t output_index = 0;
    uint64_t data_bytes = 0;
    bool have_previous = false;
    int32_t previous = 0;
    int32_t last_sample = 0;
    bool failed = false;

    auto mono_sample = [&](const uint8_t* frame) -> int32_t {
        const int32_t left = sample_s16(frame, format);
        if (channels == 1) return left;
        const int32_t right = sample_s16(frame + bytes_per_sample, format);
        return (left + right) / 2;
    };

    auto flush_output = [&]() -> bool {
        if (output.empty()) return true;
        if (data_bytes + output.size() > kAudioPoolBudget) return false;
        file.write(reinterpret_cast<const char*>(output.data()),
                   static_cast<std::streamsize>(output.size()));
        if (!file) return false;
        data_bytes += output.size();
        output.clear();
        return true;
    };

    auto push_sample = [&](int32_t value) -> bool {
        const int16_t sample = static_cast<int16_t>(
            std::max<int32_t>(-32768, std::min<int32_t>(32767, value)));
        const uint16_t bits = static_cast<uint16_t>(sample);
        output.push_back(static_cast<uint8_t>(bits & 0xff));
        output.push_back(static_cast<uint8_t>(bits >> 8));
        if (output.size() >= kWriteChunk) return flush_output();
        return true;
    };

    for (;;) {
        const int got = decoder.Decode(decoded.data() + carry,
                                       static_cast<int>(block_bytes));
        if (got < 0) { failed = true; break; }
        const size_t available = carry + static_cast<size_t>(got);
        const size_t complete = (available / frame_bytes) * frame_bytes;
        const size_t frames = complete / frame_bytes;

        for (size_t frame = 0; frame < frames; ++frame) {
            const int32_t current = mono_sample(
                decoded.data() + frame * frame_bytes);
            last_sample = current;
            if (!have_previous) {
                previous = current;
                have_previous = true;
                source_index = 0;
                continue;
            }

            const uint64_t right_index = source_index + 1;
            // Emit every output sample whose source position lies in the
            // segment [source_index, right_index).
            while (output_index * static_cast<uint64_t>(frequency) <
                   right_index * resample_rate) {
                const uint64_t position =
                    output_index * static_cast<uint64_t>(frequency);
                const uint64_t base = source_index *
                                      static_cast<uint64_t>(resample_rate);
                const uint64_t fraction = position > base
                    ? position - base : 0;
                const int64_t delta = static_cast<int64_t>(current) -
                                      previous;
                const int32_t interpolated = previous + static_cast<int32_t>(
                    (delta * static_cast<int64_t>(fraction)) /
                    static_cast<int64_t>(resample_rate));
                if (!push_sample(interpolated)) {
                    failed = true;
                    break;
                }
                ++output_index;
            }
            if (failed) break;
            previous = current;
            ++source_index;
        }
        if (failed) break;

        carry = available - complete;
        if (carry) {
            std::memmove(decoded.data(), decoded.data() + complete, carry);
        }
        if (got < static_cast<int>(block_bytes) || decoder.IsFinished()) break;
    }

    const uint64_t total_source_frames = have_previous ? source_index + 1 : 0;
    const uint64_t target_frames =
        (total_source_frames * resample_rate) / static_cast<uint64_t>(frequency);
    while (!failed && output_index < target_frames) {
        if (!push_sample(last_sample)) failed = true;
        ++output_index;
    }
    if (!failed) failed = !flush_output();
    if (failed || data_bytes == 0 ||
        data_bytes > std::numeric_limits<uint32_t>::max() - 36) {
        file.close();
        std::remove(path.c_str());
        return false;
    }

    write_wave_header(file, wave_rate, static_cast<uint32_t>(data_bytes));
    file.close();
    if (!file.good()) {
        std::remove(path.c_str());
        return false;
    }
    pcm_bytes = static_cast<size_t>(data_bytes);
    return true;
}
} // namespace

AuroraAudio::AuroraAudio(const Game_ConfigAudio& cfg) : AudioInterface(cfg) {
    if (!snd_available()) {
        Output::Warning("AuroraOS audio is unavailable (the app must be started from the Home Menu).");
    }
}

AuroraAudio::~AuroraAudio() {
    snd_stop_music();
    snd_stop_sounds();
    snd_unload_all();
    if (!bgm_path_.empty()) std::remove(bgm_path_.c_str());
}

int AuroraAudio::LoadWave(const std::string& path, size_t bytes) {
    const int handle = snd_load(path.c_str());
    if (handle >= 0) pool_bytes_ += bytes;
    return handle;
}

void AuroraAudio::ClearPool() {
    snd_stop_music();
    snd_stop_sounds();
    snd_unload_all();
    pool_bytes_ = 0;
    bgm_handle_ = -1;
    se_handles_.clear();
}

bool AuroraAudio::ReloadMusic() {
    if (bgm_path_.empty()) return false;
    const int handle = snd_load(bgm_path_.c_str());
    if (handle < 0) return false;
    bgm_handle_ = handle;
    pool_bytes_ += bgm_bytes_;
    if (bgm_active_) {
        snd_music_volume(bgm_handle_, bgm_paused_ ? 0 : MusicVolume());
        snd_music(bgm_handle_);
    }
    return true;
}

int AuroraAudio::MusicVolume() const {
    return std::max(0, std::min(100,
        bgm_volume_ * cfg.music_volume.Get() / 100));
}

void AuroraAudio::BGM_Play(Filesystem_Stream::InputStream stream, int volume,
                           int pitch, int fadein, int balance) {
    if (!snd_available()) return;
    (void)balance; // Aurora's SDK mixes PCM WAV input to mono.
    auto decoder = AudioDecoder::Create(stream);
    if (!decoder || !decoder->Open(std::move(stream))) {
        Output::Warning("AuroraOS could not open this music format.");
        return;
    }
    const std::string type = decoder->GetType();
    const std::string previous_path = bgm_path_;
    const std::string path = std::string(app_dir()) +
        "/easyrpg-bgm-" + std::to_string(++file_serial_) + ".wav";
    size_t bytes = 0;
    uint32_t sample_rate = kPreferredRate;
    if (!decode_to_wave(path, *decoder, pitch, bytes, sample_rate)) {
        Output::Warning("AuroraOS could not decode this track or it exceeds the 8 MB audio budget.");
        return;
    }

    // Keep the previous file intact until the replacement has decoded and
    // loaded successfully, so a failed change cannot break later BGM reloads.
    const bool previous_active = bgm_active_;
    const bool previous_paused = bgm_paused_;
    const std::string previous_type = bgm_type_;
    const size_t previous_bytes = bgm_bytes_;
    ClearPool();
    bgm_path_ = path;
    bgm_bytes_ = bytes;
    bgm_handle_ = LoadWave(bgm_path_, bgm_bytes_);
    if (bgm_handle_ < 0) {
        std::remove(path.c_str());
        bgm_path_ = previous_path;
        bgm_bytes_ = previous_bytes;
        bgm_type_ = previous_type;
        bgm_paused_ = previous_paused;
        bgm_active_ = previous_active;
        if (previous_active && !ReloadMusic()) bgm_active_ = false;
        Output::Warning("AuroraOS could not load the decoded music WAV.");
        return;
    }
    if (!previous_path.empty() && previous_path != path)
        std::remove(previous_path.c_str());

    bgm_type_ = type;
    bgm_volume_ = std::max(0, std::min(100, volume));
    bgm_pitch_ = pitch;
    bgm_balance_ = balance;
    bgm_active_ = true;
    bgm_paused_ = false;
    bgm_start_ms_ = sys_millis();
    bgm_duration_ms_ = static_cast<uint32_t>(
        (bytes / 2) * 1000ULL / std::max<uint32_t>(1, sample_rate));
    if (fadein > 0) {
        fade_start_ms_ = sys_millis();
        fade_duration_ms_ = static_cast<uint32_t>(fadein);
        fade_from_ = 0;
        fade_to_ = bgm_volume_;
        snd_music_volume(bgm_handle_, 0);
    } else {
        fade_duration_ms_ = 0;
        snd_music_volume(bgm_handle_, MusicVolume());
    }
    snd_music(bgm_handle_);
}

void AuroraAudio::BGM_Pause() {
    if (!bgm_active_ || bgm_paused_) return;
    // The SDK has no pause/seek primitive. Muting preserves the loop and does
    // not restart the track, but the song position continues while muted.
    snd_music_volume(bgm_handle_, 0);
    bgm_paused_ = true;
}

void AuroraAudio::BGM_Resume() {
    if (!bgm_active_ || !bgm_paused_) return;
    bgm_paused_ = false;
    snd_music_volume(bgm_handle_, MusicVolume());
}

void AuroraAudio::BGM_Stop() {
    snd_stop_music();
    bgm_active_ = false;
    bgm_paused_ = false;
    fade_duration_ms_ = 0;
}

bool AuroraAudio::BGM_PlayedOnce() const {
    return bgm_active_ && bgm_duration_ms_ > 0 &&
        static_cast<uint32_t>(sys_millis() - bgm_start_ms_) >= bgm_duration_ms_;
}

bool AuroraAudio::BGM_IsPlaying() const { return bgm_active_; }

int AuroraAudio::BGM_GetTicks() const {
    if (!bgm_active_) return 0;
    return static_cast<int>((sys_millis() - bgm_start_ms_) / 1000);
}

void AuroraAudio::BGM_Fade(int fade) {
    if (!bgm_active_) return;
    fade_start_ms_ = sys_millis();
    fade_duration_ms_ = static_cast<uint32_t>(std::max(0, fade));
    fade_from_ = bgm_volume_;
    fade_to_ = 0;
    if (!fade_duration_ms_) BGM_Stop();
}

void AuroraAudio::BGM_Volume(int volume) {
    bgm_volume_ = std::max(0, std::min(100, volume));
    if (bgm_active_ && !bgm_paused_ && !fade_duration_ms_)
        snd_music_volume(bgm_handle_, MusicVolume());
}

void AuroraAudio::BGM_Pitch(int pitch) {
    // Pitch is fixed when the SDK loads the decoded WAV; changing it mid-track
    // would require decoding and reloading the whole file.
    bgm_pitch_ = pitch;
}

void AuroraAudio::BGM_Balance(int balance) { bgm_balance_ = balance; }

std::string AuroraAudio::BGM_GetType() const { return bgm_type_; }

void AuroraAudio::SE_Play(std::unique_ptr<AudioSeCache> se, int volume,
                          int pitch, int balance) {
    (void)balance; // Aurora's PCM player mixes to mono.
    if (!se || !snd_available()) return;
    const std::string name(se->GetName());
    auto it = se_handles_.find(name);
    int handle = -1;
    if (it != se_handles_.end()) {
        handle = it->second;
    } else {
        auto decoder = se->CreateSeDecoder();
        if (!decoder) return;
        const std::string path = std::string(app_dir()) +
            "/easyrpg-se-" + std::to_string(++file_serial_) + ".wav";
        size_t bytes = 0;
        uint32_t sample_rate = kPreferredRate;
        if (!decode_to_wave(path, *decoder, pitch, bytes, sample_rate)) {
            Output::Warning("AuroraOS could not decode sound effect {}.", name);
            return;
        }
        if (se_handles_.size() >= kMaxSeHandles ||
            pool_bytes_ + bytes > kAudioPoolBudget) {
            const bool restore_music = bgm_active_;
            ClearPool();
            if (restore_music && !ReloadMusic()) {
                bgm_active_ = false;
                Output::Warning("AuroraOS could not restore music after clearing the sound pool.");
            }
        }
        if (pool_bytes_ + bytes > kAudioPoolBudget) {
            std::remove(path.c_str());
            Output::Warning("AuroraOS sound effect does not fit alongside the current music.");
            return;
        }
        handle = LoadWave(path, bytes);
        std::remove(path.c_str());
        if (handle < 0) {
            Output::Warning("AuroraOS sound-effect pool is full.");
            return;
        }
        se_handles_[name] = handle;
    }
    const int scaled = std::max(0, std::min(100,
        volume * cfg.sound_volume.Get() / 100));
    snd_play_volume(handle, scaled);
}

void AuroraAudio::SE_Stop() { snd_stop_sounds(); }

void AuroraAudio::Update() {
    if (!bgm_active_ || bgm_paused_ || !fade_duration_ms_) return;
    const uint32_t elapsed = sys_millis() - fade_start_ms_;
    if (elapsed >= fade_duration_ms_) {
        bgm_volume_ = fade_to_;
        fade_duration_ms_ = 0;
        if (bgm_volume_ == 0) {
            BGM_Stop();
        } else {
            snd_music_volume(bgm_handle_, MusicVolume());
        }
        return;
    }
    const float t = static_cast<float>(elapsed) / fade_duration_ms_;
    const int v = static_cast<int>(fade_from_ +
        (fade_to_ - fade_from_) * t);
    snd_music_volume(bgm_handle_,
        std::max(0, std::min(100, v * cfg.music_volume.Get() / 100)));
}

void AuroraAudio::vGetConfig(Game_ConfigAudio& cfg) const {
    cfg.music_volume.SetOptionVisible(true);
    cfg.sound_volume.SetOptionVisible(true);
    cfg.fluidsynth_midi.SetOptionVisible(false);
    cfg.wildmidi_midi.SetOptionVisible(false);
    cfg.native_midi.SetOptionVisible(false);
    cfg.soundfont.SetOptionVisible(false);
}
