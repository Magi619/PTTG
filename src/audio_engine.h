#ifndef MAKSOFT_AUDIO_ENGINE_H
#define MAKSOFT_AUDIO_ENGINE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct MakSoftAudioConfig {
    char peer_ip[64];
    int send_system;
    int send_microphone;
    int receive_system;
    int receive_microphone;
    int system_volume_percent;
    int microphone_volume_percent;
} MakSoftAudioConfig;

typedef struct MakSoftAudioStats {
    int running;
    int failed;
    char error[160];

    uint64_t system_rx_packets;
    uint64_t microphone_rx_packets;
    uint64_t system_lost_packets;
    uint64_t microphone_lost_packets;
    uint64_t system_late_packets;
    uint64_t microphone_late_packets;
    uint64_t system_source_gap_packets;
    uint64_t microphone_source_gap_packets;

    double system_jitter_ms;
    double microphone_jitter_ms;
    double system_buffer_ms;
    double microphone_buffer_ms;
    double system_rate_ppm;
    double microphone_rate_ppm;
    int wave_level;
    uint64_t system_underruns;
    uint64_t microphone_underruns;
    uint64_t system_reordered_packets;
    uint64_t microphone_reordered_packets;
} MakSoftAudioStats;

int maksoft_audio_start(const MakSoftAudioConfig *config);
void maksoft_audio_stop(void);
void maksoft_audio_set_volumes(int system_volume_percent,
                               int microphone_volume_percent);
void maksoft_audio_get_stats(MakSoftAudioStats *stats);

#ifdef __cplusplus
}
#endif

#endif
