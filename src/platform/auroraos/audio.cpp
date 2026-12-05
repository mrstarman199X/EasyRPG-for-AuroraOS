/* AuroraOS audio backend.
 *
 * Aurora's app API accepts complete PCM WAV files rather than streaming
 * callbacks. EasyRPG decoders therefore render a track/effect to mono PCM,
 * downsample it to 22.05 kHz, and hand the temporary WAV to the OS audio core.
 * The SDK's shared 10 MB audio pool is deliberately budgeted below its hard
 * limit; long music files which do not fit fail cleanly instead of exhausting
 * the app heap.
 */
#include "audio.h"

#include <aurora_app.h>
#include <algorithm>
#include <cmath>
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
constexpr uint32_t kOutputRate = 22050;
constexpr size_t kMaxDecodedBytes = 8 * 1024 * 1024;

void put16(std::ofstream& f, uint16_t v) {
    const char b[2] = {static_cast<char>(v), static_cast<char>(v >> 8)};
    f.write(b, sizeof(b));
}
void put32(std::ofstream& f, uint32_t v) {
    const char b[4] = {static_cast<char>(v), static_cast<char>(v >> 8),
                       static_cast<char>(v >> 16), static_cast<char>(v >> 24)};
    f.write(b, sizeof(b));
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
        return static_cast<int16_t>((static_cast<int64_t>(v) - 2147483648LL) >> 16);
    }
    case AudioDecoderBase::Format::F32: {
        float v; std::memcpy(&v, p, sizeof(v));
        v = std::max(-1.0f, std::min(1.0f, v));
        return static_cast<int16_t>(v * 32767.0f);
    }
    }
    return 0;
}

bool convert_mono_22050(const std::vector<uint8_t>& input, int frequency,
                        AudioDecoderBase::Format format, int channels,
                        std::vector<uint8_t>& output) {
    if (frequency <= 0 || channels < 1 || channels > 2) return false;
    size_t sample_bytes = 0;
    switch (format) {
    case AudioDecoderBase::Format::S8:
    case AudioDecoderBase::Format::U8: sample_bytes = 1; break;
    case AudioDecoderBase::Format::S16:
    case AudioDecoderBase::Format::U16: sample_bytes = 2; break;
    case AudioDecoderBase::Format::S32:
    case AudioDecoderBase::Format::U32:
    case AudioDecoderBase::Format::F32: sample_bytes = 4; break;
    }
    const size_t frame_bytes = sample_bytes * static_cast<size_t>(channels);
    if (!frame_bytes || input.size() < frame_bytes) return false;
    const size_t frames = input.size() / frame_bytes;
    const size_t out_frames = std::max<size_t>(1,
        (frames * kOutputRate) / static_cast<size_t>(frequency));
    if (out_frames > (kMaxDecodedBytes / 2)) return false;
    output.resize(out_frames * 2);

    auto mono_at = [&](size_t frame) -> int32_t {
        const uint8_t* p = input.data() + frame * frame_bytes;
        const int32_t left = sample_s16(p, format);
        if (channels == 1) return left;
        const int32_t right = sample_s16(p + sample_bytes, format);
        return (left + right) / 2;
    };

    for (size_t i = 0; i < out_frames; ++i) {
        const uint64_t pos = (static_cast<uint64_t>(i) * frequency << 16) / kOutputRate;
        const size_t a = std::min(frames - 1, static_cast<size_t>(pos >> 16));
        const size_t b = std::min(frames - 1, a + 1);
        const uint32_t frac = static_cast<uint32_t>(pos & 0xffff);
        const int32_t sa = mono_at(a);
        const int32_t sb = mono_at(b);
        const int32_t mixed = sa + static_cast<int32_t>(
            (static_cast<int64_t>(sb - sa) * frac) >> 16);
        const int16_t out = static_cast<int16_t>(mixed);
        std::memcpy(output.data() + i * 2, &out, sizeof(out));
    }
    return true;
}
}

AuroraAudio::AuroraAudio(const Game_ConfigAudio& cfg) : AudioInterface(cfg) {
    if (!snd_available()) {
        Output::Warning("AuroraOS audio is unavailable (the app must be started from the Home Menu).");
    }
}

AuroraAudio::~AuroraAudio() {
    snd_stop_music();
    snd_stop_sounds();
    snd_unload_all();
}

bool AuroraAudio::WriteWave(const std::string& path,
                            const std::vector<uint8_t>& pcm,
                            uint32_t sample_rate) const {
    if (pcm.empty() || pcm.size() > kPoolBudget ||
        pcm.size() > std::numeric_limits<uint32_t>::max() - 36) return false;
    std::ofstream f(path.c_str(), std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write("RIFF", 4); put32(f, static_cast<uint32_t>(36 + pcm.size()));
    f.write("WAVEfmt ", 8); put32(f, 16); put16(f, 1); put16(f, 1);
    put32(f, sample_rate); put32(f, sample_rate * 2); put16(f, 2); put16(f, 16);
    f.write("data", 4); put32(f, static_cast<uint32_t>(pcm.size()));
    f.write(reinterpret_cast<const char*>(pcm.data()),
            static_cast<std::streamsize>(pcm.size()));
    f.close();
    return f.good();
}

bool AuroraAudio::DecodeToPcm(Filesystem_Stream::InputStream stream, int pitch,
                              std::vector<uint8_t>& pcm, uint32_t& sample_rate,
                              std::string& type) {
    auto decoder = AudioDecoder::Create(stream);
    if (!decoder || !decoder->Open(std::move(stream))) return false;
    int frequency = 0, channels = 0;
    AudioDecoderBase::Format format = AudioDecoderBase::Format::S16;
    decoder->GetFormat(frequency, format, channels);
    type = decoder->GetType();
    auto raw = decoder->DecodeAll();
    if (raw.empty() || raw.size() > kMaxDecodedBytes) return false;
    if (!convert_mono_22050(raw, frequency, format, channels, pcm)) return false;
    const int safe_pitch = std::max(50, std::min(200, pitch));
    sample_rate = static_cast<uint32_t>(kOutputRate * safe_pitch / 100);
    return pcm.size() <= kPoolBudget;
}

bool AuroraAudio::DecodeSeToPcm(std::unique_ptr<AudioSeCache>& se, int pitch,
                                std::vector<uint8_t>& pcm, uint32_t& sample_rate) {
    if (!se) return false;
    auto decoder = se->CreateSeDecoder();
    if (!decoder) return false;
    int frequency = 0, channels = 0;
    AudioDecoderBase::Format format = AudioDecoderBase::Format::S16;
    decoder->GetFormat(frequency, format, channels);
    auto raw = decoder->DecodeAll();
    if (raw.empty() || raw.size() > kMaxDecodedBytes) return false;
    if (!convert_mono_22050(raw, frequency, format, channels, pcm)) return false;
    const int safe_pitch = std::max(50, std::min(200, pitch));
    sample_rate = static_cast<uint32_t>(kOutputRate * safe_pitch / 100);
    return pcm.size() <= kPoolBudget;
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
    std::vector<uint8_t> pcm;
    uint32_t sample_rate = kOutputRate;
    std::string type;
    if (!DecodeToPcm(std::move(stream), pitch, pcm, sample_rate, type)) {
        Output::Warning("AuroraOS could not decode or fit this music track in its PCM pool.");
        return;
    }
    ClearPool();
    bgm_path_ = std::string(app_dir()) + "/easyrpg-bgm.wav";
    if (!WriteWave(bgm_path_, pcm, sample_rate)) {
        Output::Warning("AuroraOS could not write the decoded music track.");
        bgm_path_.clear();
        bgm_active_ = false;
        return;
    }
    bgm_bytes_ = pcm.size();
    bgm_handle_ = LoadWave(bgm_path_, pcm.size());
    if (bgm_handle_ < 0) {
        Output::Warning("AuroraOS could not load the music track (audio pool full or unsupported WAV).");
        bgm_active_ = false;
        return;
    }
    bgm_type_ = type;
    bgm_volume_ = std::max(0, std::min(100, volume));
    bgm_pitch_ = pitch;
    bgm_balance_ = balance;
    bgm_active_ = true;
    bgm_paused_ = false;
    bgm_start_ms_ = sys_millis();
    bgm_duration_ms_ = static_cast<uint32_t>(
        (pcm.size() / 2) * 1000ULL / std::max<uint32_t>(1, sample_rate));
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
        std::vector<uint8_t> pcm;
        uint32_t sample_rate = kOutputRate;
        if (!DecodeSeToPcm(se, pitch, pcm, sample_rate)) {
            Output::Warning("AuroraOS could not decode sound effect {}.", name);
            return;
        }
        if (se_handles_.size() >= kMaxSeHandles ||
            pool_bytes_ + pcm.size() > kPoolBudget) {
            ClearPool();
            if (bgm_active_ && !ReloadMusic()) {
                bgm_active_ = false;
                Output::Warning("AuroraOS could not restore music after clearing the sound pool.");
            }
        }
        const std::string path = std::string(app_dir()) +
            "/easyrpg-se-" + std::to_string(++file_serial_) + ".wav";
        if (!WriteWave(path, pcm, sample_rate)) return;
        handle = LoadWave(path, pcm.size());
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

