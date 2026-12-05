/* AuroraOS audio backend for EasyRPG Player. */
#ifndef EP_PLATFORM_AURORAOS_AUDIO_H
#define EP_PLATFORM_AURORAOS_AUDIO_H

#include_next "audio.h"
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "audio_decoder_base.h"

class AuroraAudio final : public AudioInterface {
public:
    explicit AuroraAudio(const Game_ConfigAudio& cfg);
    ~AuroraAudio() override;

    void BGM_Play(Filesystem_Stream::InputStream stream, int volume,
                  int pitch, int fadein, int balance) override;
    void BGM_Pause() override;
    void BGM_Resume() override;
    void BGM_Stop() override;
    bool BGM_PlayedOnce() const override;
    bool BGM_IsPlaying() const override;
    int BGM_GetTicks() const override;
    void BGM_Fade(int fade) override;
    void BGM_Volume(int volume) override;
    void BGM_Pitch(int pitch) override;
    void BGM_Balance(int balance) override;
    std::string BGM_GetType() const override;
    void SE_Play(std::unique_ptr<AudioSeCache> se, int volume,
                 int pitch, int balance) override;
    void SE_Stop() override;
    void Update() override;
    void vGetConfig(Game_ConfigAudio& cfg) const override;

private:
    bool WriteWave(const std::string& path, const std::vector<uint8_t>& pcm,
                   uint32_t sample_rate) const;
    bool DecodeToPcm(Filesystem_Stream::InputStream stream, int pitch,
                     std::vector<uint8_t>& pcm, uint32_t& sample_rate,
                     std::string& type);
    bool DecodeSeToPcm(std::unique_ptr<AudioSeCache>& se, int pitch,
                       std::vector<uint8_t>& pcm, uint32_t& sample_rate);
    void ClearPool();
    bool ReloadMusic();
    int LoadWave(const std::string& path, size_t bytes);
    int MusicVolume() const;
    static constexpr size_t kPoolBudget = 8 * 1024 * 1024;
    size_t bgm_bytes_ = 0;
    static constexpr size_t kMaxSeHandles = 48;

    std::string bgm_path_;
    std::string bgm_type_;
    int bgm_handle_ = -1;
    int bgm_volume_ = 100;
    int bgm_pitch_ = 100;
    int bgm_balance_ = 50;
    bool bgm_active_ = false;
    bool bgm_paused_ = false;
    uint32_t bgm_start_ms_ = 0;
    uint32_t bgm_duration_ms_ = 0;
    uint32_t fade_start_ms_ = 0;
    uint32_t fade_duration_ms_ = 0;
    int fade_from_ = 100;
    int fade_to_ = 100;
    size_t pool_bytes_ = 0;
    unsigned file_serial_ = 0;
    std::map<std::string, int> se_handles_;
};

#endif
