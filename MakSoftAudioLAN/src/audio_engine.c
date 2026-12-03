#define WIN32_LEAN_AND_MEAN
#define COBJMACROS

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <avrt.h>

#include "audio_engine.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/*
 * MakSoft Audio LAN v0.5 native C audio engine.
 *
 * Wire: RTP-style 12-byte header + 4 ms / 48 kHz / stereo / packed S24LE.
 * Each datagram is 1164 bytes (under a standard Ethernet MTU).
 *
 * Receive path: timestamp-indexed fixed ring -> WASAPI event-driven render.
 * Packet sequence is diagnostic only; it is deliberately NOT used as a FIFO
 * playback gate because UDP datagrams can arrive out of order.
 */

#define RATE                48000u
#define CHANNELS            2u
#define PACKET_FRAMES       192u
#define PACKET_SAMPLES      (PACKET_FRAMES * CHANNELS)
#define PORT_SYSTEM         39000
#define PORT_MIC            39001
#define RTP_HEADER_BYTES    12u
#define S24_BYTES           3u
#define PAYLOAD_BYTES       (PACKET_SAMPLES * S24_BYTES)
#define PACKET_BYTES        (RTP_HEADER_BYTES + PAYLOAD_BYTES)
#define SLOT_COUNT          256u
#define SLOT_MASK           (SLOT_COUNT - 1u)
#define TARGET_MIN_PACKETS  8u
#define TARGET_MAX_PACKETS  32u
#define REANCHOR_PACKETS    (SLOT_COUNT * 4u)
#define GAP_FILL_LIMIT      (RATE * 2u)
#define RTP_V2              0x80u
#define PT_SYSTEM           96u
#define PT_MIC              97u
#define PLAYBACK_BUFFER_HNS 0

extern const CLSID CLSID_MMDeviceEnumerator;
extern const IID IID_IMMDeviceEnumerator;
extern const IID IID_IAudioClient;
extern const IID IID_IAudioCaptureClient;
extern const IID IID_IAudioRenderClient;

typedef struct PacketSlot {
    volatile LONG64 tag; /* packet index + 1, zero means empty */
    float samples[PACKET_SAMPLES];
} PacketSlot;

typedef struct StreamState {
    PacketSlot slots[SLOT_COUNT];
    volatile LONG64 play_packet;
    volatile LONG64 highest_packet;
    volatile LONG jitter_us;
    volatile LONG target_packets;
    volatile LONG buffer_ms;
    volatile LONG rate_ppm;
    volatile LONG rx_packets;
    volatile LONG late_packets;
    volatile LONG out_of_window;
    volatile LONG duplicates;
    volatile LONG lost_packets;
    volatile LONG source_gaps;
    volatile LONG underruns;
    volatile LONG reordered_packets;
    volatile LONG peak_milli;
    HANDLE packet_event;
} StreamState;

typedef struct CaptureContext {
    int stream;
    unsigned short port;
} CaptureContext;

typedef struct ReceiveContext {
    int stream;
    unsigned short port;
} ReceiveContext;

typedef struct PlaybackContext {
    int stream;
} PlaybackContext;

typedef struct Packetizer {
    SOCKET socket_handle;
    struct sockaddr_in peer;
    uint32_t ssrc;
    uint16_t sequence;
    uint64_t base_device_position;
    uint64_t packet_count;
    uint32_t frames;
    int stream;
    float samples[PACKET_SAMPLES];
} Packetizer;

static volatile LONG g_running = 0;
static volatile LONG g_failed = 0;
static volatile LONG g_volume_system = 100;
static volatile LONG g_volume_mic = 100;
static volatile LONG g_peak_milli = 0;
static char g_peer_ip[64];
static char g_error[160];
static CRITICAL_SECTION g_lock;
static BOOL g_lock_ready = FALSE;
static BOOL g_wsa_started = FALSE;
static WSADATA g_wsa_data;
static HANDLE g_threads[6];
static DWORD g_thread_count = 0;
static StreamState g_stream[2];

static CaptureContext g_capture_system = { 1, PORT_SYSTEM };
static CaptureContext g_capture_mic = { 2, PORT_MIC };
static ReceiveContext g_receive_system = { 1, PORT_SYSTEM };
static ReceiveContext g_receive_mic = { 2, PORT_MIC };
static PlaybackContext g_playback_system = { 1 };
static PlaybackContext g_playback_mic = { 2 };

static BOOL running(void)
{
    return InterlockedCompareExchange(&g_running, 1, 1) == 1;
}

static void set_error(const char *message)
{
    InterlockedExchange(&g_failed, 1);
    if (g_lock_ready) {
        EnterCriticalSection(&g_lock);
        strncpy_s(g_error, sizeof(g_error),
                  message ? message : "Audio engine failure", _TRUNCATE);
        LeaveCriticalSection(&g_lock);
    }
}

static void set_error_hr(const char *operation, HRESULT hr)
{
    char message[160];
    sprintf_s(message, sizeof(message), "%s (HRESULT 0x%08lX)",
              operation, (unsigned long)hr);
    set_error(message);
}

static void set_error_wsa(const char *operation, int error)
{
    char message[160];
    sprintf_s(message, sizeof(message), "%s (Winsock %d)", operation, error);
    set_error(message);
}

static void reset_stream(StreamState *s)
{
    ZeroMemory(s->slots, sizeof(s->slots));
    for (uint32_t i = 0; i < SLOT_COUNT; ++i)
        InterlockedExchange64(&s->slots[i].tag, 0);

    InterlockedExchange64(&s->play_packet, 0);
    InterlockedExchange64(&s->highest_packet, -1);
    InterlockedExchange(&s->jitter_us, 0);
    InterlockedExchange(&s->target_packets, TARGET_MIN_PACKETS);
    InterlockedExchange(&s->buffer_ms, 0);
    InterlockedExchange(&s->rate_ppm, 0);
    InterlockedExchange(&s->rx_packets, 0);
    InterlockedExchange(&s->late_packets, 0);
    InterlockedExchange(&s->out_of_window, 0);
    InterlockedExchange(&s->duplicates, 0);
    InterlockedExchange(&s->lost_packets, 0);
    InterlockedExchange(&s->source_gaps, 0);
    InterlockedExchange(&s->underruns, 0);
    InterlockedExchange(&s->reordered_packets, 0);
}

static HRESULT get_default_device(EDataFlow flow, ERole role, IMMDevice **device)
{
    IMMDeviceEnumerator *enumerator = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL,
        &IID_IMMDeviceEnumerator, (void **)&enumerator);
    if (SUCCEEDED(hr))
        hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, flow, role, device);
    if (enumerator)
        IMMDeviceEnumerator_Release(enumerator);
    return hr;
}

static void make_float_format(WAVEFORMATEX *f)
{
    ZeroMemory(f, sizeof(*f));
    f->wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    f->nChannels = (WORD)CHANNELS;
    f->nSamplesPerSec = RATE;
    f->wBitsPerSample = 32;
    f->nBlockAlign = CHANNELS * sizeof(float);
    f->nAvgBytesPerSec = RATE * f->nBlockAlign;
}

static void put_be16(unsigned char *p, uint16_t v)
{
    p[0] = (unsigned char)(v >> 8);
    p[1] = (unsigned char)v;
}
static void put_be32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}
static uint16_t get_be16(const unsigned char *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}
static uint32_t get_be32(const unsigned char *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void update_peak(StreamState *s, float l, float r)
{
    float peak = (float)fabs((double)l);
    float other = (float)fabs((double)r);
    LONG milli;
    if (other > peak) peak = other;
    if (peak > 1.0f) peak = 1.0f;
    milli = (LONG)(peak * 1000.0f);

    InterlockedExchange(&s->peak_milli, milli);
    {
        LONG old = InterlockedCompareExchange(&g_peak_milli, 0, 0);
        while (milli > old) {
            LONG seen = InterlockedCompareExchange(&g_peak_milli, milli, old);
            if (seen == old) break;
            old = seen;
        }
    }
}

static int32_t float_to_s24(float x)
{
    double scaled;
    if (x > 1.0f) x = 1.0f;
    if (x < -1.0f) x = -1.0f;
    scaled = (double)x * (x >= 0.0f ? 8388607.0 : 8388608.0);
    return (int32_t)(scaled >= 0.0 ? scaled + 0.5 : scaled - 0.5);
}
static void put_s24le(unsigned char *p, int32_t v)
{
    uint32_t x = (uint32_t)v & 0x00FFFFFFu;
    p[0] = (unsigned char)x;
    p[1] = (unsigned char)(x >> 8);
    p[2] = (unsigned char)(x >> 16);
}
static float get_s24le(const unsigned char *p)
{
    int32_t x = (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) |
                          ((uint32_t)p[2] << 16));
    if (x & 0x00800000)
        x |= (int32_t)0xFF000000;
    return (float)((double)x / 8388608.0);
}

static uint32_t make_ssrc(int stream)
{
    LARGE_INTEGER qpc;
    QueryPerformanceCounter(&qpc);
    return (uint32_t)(qpc.QuadPart ^ (qpc.QuadPart >> 32) ^
        GetTickCount() ^ GetCurrentProcessId() ^ ((uint32_t)stream * 0x9E3779B9u)) | 1u;
}

static BOOL packetizer_open(Packetizer *p, int stream, unsigned short port,
                            const char *peer_ip, uint64_t first_device_position)
{
    int send_buffer = 1024 * 1024;
    ZeroMemory(p, sizeof(*p));
    p->stream = stream;
    p->base_device_position = first_device_position;
    p->ssrc = make_ssrc(stream);
    p->socket_handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (p->socket_handle == INVALID_SOCKET) {
        set_error_wsa("Open audio send socket", WSAGetLastError());
        return FALSE;
    }
    ZeroMemory(&p->peer, sizeof(p->peer));
    p->peer.sin_family = AF_INET;
    p->peer.sin_port = htons(port);
    if (InetPtonA(AF_INET, peer_ip, &p->peer.sin_addr) != 1) {
        set_error("Invalid peer address in audio sender");
        closesocket(p->socket_handle);
        p->socket_handle = INVALID_SOCKET;
        return FALSE;
    }
    setsockopt(p->socket_handle, SOL_SOCKET, SO_SNDBUF,
               (const char *)&send_buffer, sizeof(send_buffer));
    return TRUE;
}

static void packetizer_send(Packetizer *p)
{
    unsigned char packet[PACKET_BYTES];
    unsigned char payload_type = p->stream == 1 ? PT_SYSTEM : PT_MIC;

    packet[0] = RTP_V2;
    packet[1] = payload_type;
    put_be16(packet + 2, p->sequence++);
    put_be32(packet + 4, (uint32_t)(p->base_device_position +
                                      p->packet_count * PACKET_FRAMES));
    put_be32(packet + 8, p->ssrc);

    for (uint32_t frame = 0; frame < PACKET_FRAMES; ++frame) {
        size_t s = (size_t)frame * CHANNELS;
        size_t b = RTP_HEADER_BYTES + s * S24_BYTES;
        put_s24le(packet + b, float_to_s24(p->samples[s]));
        put_s24le(packet + b + S24_BYTES, float_to_s24(p->samples[s + 1]));
    }

    (void)sendto(p->socket_handle, (const char *)packet, (int)sizeof(packet), 0,
                 (const struct sockaddr *)&p->peer, sizeof(p->peer));
    ++p->packet_count;
    p->frames = 0;
}

static void packetizer_push(Packetizer *p, float l, float r)
{
    size_t sample = (size_t)p->frames * CHANNELS;
    p->samples[sample] = l;
    p->samples[sample + 1] = r;
    ++p->frames;
    update_peak(&g_stream[p->stream - 1], l, r);
    if (p->frames == PACKET_FRAMES)
        packetizer_send(p);
}

/*
 * Capture QPC/device positions are requested on every GetBuffer call. The
 * monotonically increasing device-frame position defines the transmitted media
 * timeline; if a short capture discontinuity occurs, we insert timestamped
 * silence rather than concatenating non-contiguous audio.
 */
/*
 * Advance the media timeline across a capture discontinuity without emitting
 * a burst of silence packets. At most the current partial packet is completed;
 * fully silent packet slots are skipped by advancing the RTP timestamp index.
 */
static void packetizer_skip_gap(Packetizer *p, uint64_t gap_frames)
{
    if (p->frames > 0 && gap_frames > 0) {
        uint32_t need = PACKET_FRAMES - p->frames;
        uint32_t fill = gap_frames < need ? (uint32_t)gap_frames : need;
        memset(p->samples + (size_t)p->frames * CHANNELS, 0,
               (size_t)fill * CHANNELS * sizeof(float));
        p->frames += fill;
        gap_frames -= fill;

        if (p->frames == PACKET_FRAMES)
            packetizer_send(p);
    }

    if (gap_frames >= PACKET_FRAMES) {
        uint64_t skipped_packets = gap_frames / PACKET_FRAMES;
        p->packet_count += skipped_packets;
        gap_frames -= skipped_packets * PACKET_FRAMES;
    }

    if (gap_frames > 0) {
        memset(p->samples, 0, (size_t)gap_frames * CHANNELS * sizeof(float));
        p->frames = (uint32_t)gap_frames;
    }
}

static DWORD WINAPI capture_worker(LPVOID arg)
{
    CaptureContext *ctx = (CaptureContext *)arg;
    HRESULT hr;
    BOOL com_ok = FALSE, packetizer_ok = FALSE, have_position = FALSE;
    IMMDevice *device = NULL;
    IAudioClient *audio = NULL;
    IAudioCaptureClient *capture = NULL;
    WAVEFORMATEX format;
    HANDLE event_handle = NULL, mmcss = NULL;
    DWORD mmcss_task = 0;
    Packetizer packetizer;
    char peer[64];
    uint64_t expected_position = 0;

    EnterCriticalSection(&g_lock);
    strncpy_s(peer, sizeof(peer), g_peer_ip, _TRUNCATE);
    LeaveCriticalSection(&g_lock);

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr)) {
        set_error_hr("CoInitializeEx capture", hr);
        return 1;
    }
    com_ok = TRUE;
    mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &mmcss_task);

    hr = get_default_device(ctx->stream == 1 ? eRender : eCapture,
                            ctx->stream == 1 ? eConsole : eCommunications, &device);
    if (FAILED(hr)) {
        set_error_hr(ctx->stream == 1 ? "Open WASAPI loopback" : "Open microphone", hr);
        goto done;
    }
    hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&audio);
    if (FAILED(hr)) {
        set_error_hr("Activate capture audio client", hr);
        goto done;
    }

    make_float_format(&format);
    event_handle = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!event_handle) {
        set_error("Create capture event failed");
        goto done;
    }

    {
        DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                      AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                      AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        if (ctx->stream == 1) flags |= AUDCLNT_STREAMFLAGS_LOOPBACK;
        hr = IAudioClient_Initialize(audio, AUDCLNT_SHAREMODE_SHARED,
                                     flags, 0, 0, &format, NULL);
    }
    if (FAILED(hr)) {
        set_error_hr("Initialize capture stream", hr);
        goto done;
    }
    hr = IAudioClient_SetEventHandle(audio, event_handle);
    if (FAILED(hr)) {
        set_error_hr("Set capture event handle", hr);
        goto done;
    }
    hr = IAudioClient_GetService(audio, &IID_IAudioCaptureClient, (void **)&capture);
    if (FAILED(hr)) {
        set_error_hr("Get capture service", hr);
        goto done;
    }
    hr = IAudioClient_Start(audio);
    if (FAILED(hr)) {
        set_error_hr("Start capture stream", hr);
        goto done;
    }

    while (running()) {
        DWORD wait = WaitForSingleObject(event_handle, 100);
        if (!running()) break;
        if (wait == WAIT_TIMEOUT) continue;
        if (wait != WAIT_OBJECT_0) break;

        for (;;) {
            BYTE *data = NULL;
            UINT32 frames = 0, original_frames;
            DWORD flags = 0;
            UINT64 device_pos = 0, qpc_pos = 0;
            uint64_t original_pos;

            hr = IAudioCaptureClient_GetBuffer(capture, &data, &frames, &flags,
                                               &device_pos, &qpc_pos);
            if (hr == AUDCLNT_S_BUFFER_EMPTY) break;
            if (FAILED(hr)) {
                set_error_hr("Get capture buffer", hr);
                goto done;
            }
            if (frames == 0) {
                IAudioCaptureClient_ReleaseBuffer(capture, 0);
                break;
            }

            original_frames = frames;
            original_pos = device_pos;

            if (!packetizer_ok) {
                if (!packetizer_open(&packetizer, ctx->stream, ctx->port, peer, device_pos)) {
                    IAudioCaptureClient_ReleaseBuffer(capture, original_frames);
                    goto done;
                }
                packetizer_ok = TRUE;
                expected_position = device_pos;
                have_position = TRUE;
            }

            if (have_position && device_pos > expected_position) {
                uint64_t gap = device_pos - expected_position;
                InterlockedIncrement(&g_stream[ctx->stream - 1].source_gaps);
                packetizer_skip_gap(&packetizer, gap);
            } else if (have_position && device_pos < expected_position) {
                uint64_t overlap = expected_position - device_pos;
                if (overlap >= frames) {
                    IAudioCaptureClient_ReleaseBuffer(capture, original_frames);
                    continue;
                }
                data += (size_t)overlap * format.nBlockAlign;
                device_pos += overlap;
                frames -= (UINT32)overlap;
            }

            if (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY)
                InterlockedIncrement(&g_stream[ctx->stream - 1].source_gaps);

            if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                for (UINT32 i = 0; i < frames && running(); ++i)
                    packetizer_push(&packetizer, 0.0f, 0.0f);
            } else {
                const float *samples = (const float *)data;
                for (UINT32 i = 0; i < frames && running(); ++i) {
                    packetizer_push(&packetizer,
                        samples[(size_t)i * CHANNELS],
                        samples[(size_t)i * CHANNELS + 1]);
                }
            }

            expected_position = original_pos + original_frames;
            have_position = TRUE;
            (void)qpc_pos;

            hr = IAudioCaptureClient_ReleaseBuffer(capture, original_frames);
            if (FAILED(hr)) {
                set_error_hr("Release capture buffer", hr);
                goto done;
            }
        }
    }

done:
    if (audio) IAudioClient_Stop(audio);
    if (packetizer_ok && packetizer.socket_handle != INVALID_SOCKET)
        closesocket(packetizer.socket_handle);
    if (event_handle) CloseHandle(event_handle);
    if (capture) IAudioCaptureClient_Release(capture);
    if (audio) IAudioClient_Release(audio);
    if (device) IMMDevice_Release(device);
    if (mmcss) AvRevertMmThreadCharacteristics(mmcss);
    if (com_ok) CoUninitialize();
    return 0;
}

static BOOL buffer_push(StreamState *s, uint64_t index, const float *samples)
{
    LONG64 play = InterlockedCompareExchange64(&s->play_packet, 0, 0);
    LONG64 high;
    PacketSlot *slot;
    LONG64 tag;

    if (index < (uint64_t)play) {
        InterlockedIncrement(&s->late_packets);
        return FALSE;
    }
    if (index >= (uint64_t)play + SLOT_COUNT) {
        InterlockedIncrement(&s->out_of_window);
        return FALSE;
    }

    slot = &s->slots[(uint32_t)index & SLOT_MASK];
    tag = InterlockedCompareExchange64(&slot->tag, 0, 0);
    if (tag == (LONG64)index + 1) {
        InterlockedIncrement(&s->duplicates);
        return FALSE;
    }

    /* Invalidate the old generation before replacing the sample block. */
    InterlockedExchange64(&slot->tag, 0);
    MemoryBarrier();
    memcpy(slot->samples, samples, sizeof(slot->samples));
    MemoryBarrier();
    InterlockedExchange64(&slot->tag, (LONG64)index + 1);

    high = InterlockedCompareExchange64(&s->highest_packet, 0, 0);
    while ((LONG64)index > high) {
        LONG64 seen = InterlockedCompareExchange64(&s->highest_packet, (LONG64)index, high);
        if (seen == high) break;
        high = seen;
    }
    InterlockedIncrement(&s->rx_packets);
    SetEvent(s->packet_event);
    return TRUE;
}

static BOOL buffer_read_frame(StreamState *s, uint64_t frame, float *l, float *r)
{
    uint64_t packet_index = frame / PACKET_FRAMES;
    uint32_t frame_offset = (uint32_t)(frame % PACKET_FRAMES);
    PacketSlot *slot = &s->slots[(uint32_t)packet_index & SLOT_MASK];
    LONG64 tag = (LONG64)packet_index + 1;

    if (InterlockedCompareExchange64(&slot->tag, 0, 0) != tag)
        return FALSE;
    *l = slot->samples[frame_offset * CHANNELS];
    *r = slot->samples[frame_offset * CHANNELS + 1];
    MemoryBarrier();
    return InterlockedCompareExchange64(&slot->tag, 0, 0) == tag;
}

static DWORD WINAPI receive_worker(LPVOID arg)
{
    ReceiveContext *ctx = (ReceiveContext *)arg;
    StreamState *s = &g_stream[ctx->stream - 1];
    SOCKET sock;
    struct sockaddr_in local;
    struct in_addr expected_peer;
    char peer[64];
    unsigned char packet[PACKET_BYTES + 1];
    LARGE_INTEGER qpc_freq, qpc_base;
    uint32_t base_ts = 0;
    BOOL have_base = FALSE, have_transit = FALSE, have_sequence = FALSE;
    uint16_t newest_sequence = 0;
    double prev_transit = 0.0, jitter_frames = 0.0;
    int rcvbuf = 1024 * 1024, timeout = 200;

    EnterCriticalSection(&g_lock);
    strncpy_s(peer, sizeof(peer), g_peer_ip, _TRUNCATE);
    LeaveCriticalSection(&g_lock);

    if (InetPtonA(AF_INET, peer, &expected_peer) != 1) {
        set_error("Invalid peer address on receiver");
        return 1;
    }

    sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCKET) {
        set_error_wsa("Open audio receive socket", WSAGetLastError());
        return 1;
    }
    setsockopt(sock, SOL_SOCKET, SO_RCVBUF, (const char *)&rcvbuf, sizeof(rcvbuf));
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout, sizeof(timeout));

    ZeroMemory(&local, sizeof(local));
    local.sin_family = AF_INET;
    local.sin_port = htons(ctx->port);
    local.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(sock, (const struct sockaddr *)&local, sizeof(local)) == SOCKET_ERROR) {
        set_error_wsa("Bind audio receive port", WSAGetLastError());
        closesocket(sock);
        return 1;
    }

    QueryPerformanceFrequency(&qpc_freq);
    QueryPerformanceCounter(&qpc_base);

    while (running()) {
        struct sockaddr_in sender;
        int sender_len = sizeof(sender);
        int got = recvfrom(sock, (char *)packet, (int)sizeof(packet), 0,
                           (struct sockaddr *)&sender, &sender_len);
        LARGE_INTEGER arrival;

        if (got == SOCKET_ERROR) {
            int error = WSAGetLastError();
            if (!running()) break;
            if (error == WSAETIMEDOUT || error == WSAEWOULDBLOCK) continue;
            set_error_wsa("Receive audio packet", error);
            continue;
        }
        if (sender.sin_addr.s_addr != expected_peer.s_addr || got != (int)PACKET_BYTES)
            continue;
        if ((packet[0] & 0xC0u) != RTP_V2 ||
            packet[1] != (ctx->stream == 1 ? PT_SYSTEM : PT_MIC))
            continue;

        {
            uint16_t seq = get_be16(packet + 2);
            uint32_t timestamp = get_be32(packet + 4);
            int32_t delta;
            uint64_t index;
            float samples[PACKET_SAMPLES];

            if (!have_base) {
                base_ts = timestamp;
                have_base = TRUE;
            }

            delta = (int32_t)(timestamp - base_ts);
            if (delta < 0 || (delta % (int32_t)PACKET_FRAMES) != 0)
                continue;
            index = (uint32_t)delta / PACKET_FRAMES;

            /* Reset the local media epoch only after a large source-clock jump. */
            {
                LONG64 play = InterlockedCompareExchange64(&s->play_packet, 0, 0);
                if (index > (uint64_t)play + REANCHOR_PACKETS) {
                    for (uint32_t i = 0; i < SLOT_COUNT; ++i)
                        InterlockedExchange64(&s->slots[i].tag, 0);
                    base_ts = timestamp;
                    index = 0;
                    InterlockedExchange64(&s->play_packet, 0);
                    InterlockedExchange64(&s->highest_packet, -1);
                    InterlockedIncrement(&s->source_gaps);
                    have_transit = FALSE;
                    jitter_frames = 0.0;
                }
            }

            for (size_t i = 0; i < PACKET_SAMPLES; ++i)
                samples[i] = get_s24le(packet + RTP_HEADER_BYTES + i * S24_BYTES);

            QueryPerformanceCounter(&arrival);
            {
                double arrival_frames = (double)(arrival.QuadPart - qpc_base.QuadPart) *
                    (double)RATE / (double)qpc_freq.QuadPart;
                double media_frames = (double)(int32_t)(timestamp - base_ts);
                double transit = arrival_frames - media_frames;
                if (have_transit)
                    jitter_frames += (fabs(transit - prev_transit) - jitter_frames) / 16.0;
                prev_transit = transit;
                have_transit = TRUE;

                {
                    LONG jitter_us = (LONG)(jitter_frames * 1000000.0 / RATE);
                    LONG target = (LONG)TARGET_MIN_PACKETS + (jitter_us + 1999) / 2000;
                    if (target < (LONG)TARGET_MIN_PACKETS) target = TARGET_MIN_PACKETS;
                    if (target > (LONG)TARGET_MAX_PACKETS) target = TARGET_MAX_PACKETS;
                    InterlockedExchange(&s->jitter_us, jitter_us);
                    InterlockedExchange(&s->target_packets, target);
                }
            }

            if (!have_sequence) {
                newest_sequence = seq;
                have_sequence = TRUE;
            } else {
                uint16_t forward_delta = (uint16_t)(seq - newest_sequence);
                if (forward_delta != 0 && forward_delta < 0x8000u) {
                    newest_sequence = seq;
                } else if (forward_delta >= 0x8000u) {
                    /*
                     * Record reordering, but still admit the packet to the
                     * timestamp-indexed ring if its playout deadline is ahead.
                     */
                    InterlockedIncrement(&s->reordered_packets);
                }
            }

            (void)buffer_push(s, index, samples);
        }
    }

    closesocket(sock);
    return 0;
}

static DWORD WINAPI playback_worker(LPVOID arg)
{
    PlaybackContext *ctx = (PlaybackContext *)arg;
    StreamState *s = &g_stream[ctx->stream - 1];
    HRESULT hr;
    BOOL com_ok = FALSE;
    IMMDevice *device = NULL;
    IAudioClient *audio = NULL;
    IAudioRenderClient *render = NULL;
    WAVEFORMATEX format;
    HANDLE event_handle = NULL, mmcss = NULL;
    DWORD mmcss_task = 0;
    UINT32 buffer_frames = 0;
    LARGE_INTEGER qpc_freq, last_qpc;
    double cursor = 0.0, integral = 0.0, correction_ppm = 0.0;
    float previous_l = 0.0f, previous_r = 0.0f;
    int fade_out = 0, fade_in = 0;
    uint64_t last_missing = UINT64_MAX;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr)) {
        set_error_hr("Initialize COM for playback", hr);
        return 1;
    }
    com_ok = TRUE;
    mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &mmcss_task);

    hr = get_default_device(eRender, eConsole, &device);
    if (FAILED(hr)) {
        set_error_hr("Open default playback endpoint", hr);
        goto done;
    }
    hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&audio);
    if (FAILED(hr)) {
        set_error_hr("Activate playback endpoint", hr);
        goto done;
    }

    make_float_format(&format);
    event_handle = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!event_handle) {
        set_error("Create playback event failed");
        goto done;
    }

    hr = IAudioClient_Initialize(audio, AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
        AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
        AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
        PLAYBACK_BUFFER_HNS, 0, &format, NULL);
    if (FAILED(hr)) {
        set_error_hr("Initialize playback stream", hr);
        goto done;
    }
    hr = IAudioClient_SetEventHandle(audio, event_handle);
    if (FAILED(hr)) {
        set_error_hr("Set playback event", hr);
        goto done;
    }
    hr = IAudioClient_GetBufferSize(audio, &buffer_frames);
    if (FAILED(hr)) {
        set_error_hr("Get playback buffer size", hr);
        goto done;
    }
    hr = IAudioClient_GetService(audio, &IID_IAudioRenderClient, (void **)&render);
    if (FAILED(hr)) {
        set_error_hr("Get render service", hr);
        goto done;
    }

    /* Wait for a target pre-roll, signalled by receive_worker (not busy polling). */
    while (running() && !InterlockedCompareExchange(&g_failed, 1, 1)) {
        LONG64 high = InterlockedCompareExchange64(&s->highest_packet, 0, 0);
        LONG target = InterlockedCompareExchange(&s->target_packets, 0, 0);
        if (high + 1 >= target) break;
        WaitForSingleObject(s->packet_event, 100);
    }
    if (!running() || InterlockedCompareExchange(&g_failed, 1, 1))
        goto done;

    QueryPerformanceFrequency(&qpc_freq);
    QueryPerformanceCounter(&last_qpc);

    hr = IAudioClient_Start(audio);
    if (FAILED(hr)) {
        set_error_hr("Start playback engine", hr);
        goto done;
    }

    while (running()) {
        DWORD wait = WaitForSingleObject(event_handle, 100);
        UINT32 padding = 0, available = 0;
        BYTE *output = NULL;
        float *out;
        LARGE_INTEGER now;
        double dt, fill, error;
        LONG64 high;
        uint64_t packet_index;
        LONG target;
        LONG volume;

        if (!running()) break;
        if (wait == WAIT_TIMEOUT) continue;
        if (wait != WAIT_OBJECT_0) break;

        hr = IAudioClient_GetCurrentPadding(audio, &padding);
        if (FAILED(hr)) break;
        available = padding < buffer_frames ? buffer_frames - padding : 0;
        if (!available) continue;

        hr = IAudioRenderClient_GetBuffer(render, available, &output);
        if (FAILED(hr)) break;
        out = (float *)output;

        QueryPerformanceCounter(&now);
        dt = (double)(now.QuadPart - last_qpc.QuadPart) / (double)qpc_freq.QuadPart;
        if (dt < 0.0 || dt > 0.5) dt = 0.0;
        last_qpc = now;

        high = InterlockedCompareExchange64(&s->highest_packet, 0, 0);
        packet_index = (uint64_t)(cursor / PACKET_FRAMES);
        target = InterlockedCompareExchange(&s->target_packets, 0, 0);
        fill = (high >= 0 && (uint64_t)high >= packet_index)
            ? (double)((uint64_t)high - packet_index + 1u) : 0.0;
        error = fill - (double)target;

        /* Very low-gain PI sample-rate trim, bounded to +/-500 ppm. */
        integral += error * dt * 12.0;
        if (integral > 250.0) integral = 250.0;
        if (integral < -250.0) integral = -250.0;
        correction_ppm = 100.0 * error + integral;
        if (correction_ppm > 500.0) correction_ppm = 500.0;
        if (correction_ppm < -500.0) correction_ppm = -500.0;

        volume = ctx->stream == 1
            ? InterlockedCompareExchange(&g_volume_system, 0, 0)
            : InterlockedCompareExchange(&g_volume_mic, 0, 0);

        for (UINT32 frame = 0; frame < available; ++frame) {
            uint64_t source_frame = (uint64_t)cursor;
            double fraction = cursor - (double)source_frame;
            float l0 = 0.0f, r0 = 0.0f, l1 = 0.0f, r1 = 0.0f;
            BOOL present = buffer_read_frame(s, source_frame, &l0, &r0);

            if (present) {
                BOOL next_present = buffer_read_frame(s, source_frame + 1u, &l1, &r1);
                float l = next_present ? l0 + (l1 - l0) * (float)fraction : l0;
                float r = next_present ? r0 + (r1 - r0) * (float)fraction : r0;
                float gain = 1.0f;
                if (fade_in > 0) {
                    gain = 1.0f - (float)fade_in / (float)PACKET_FRAMES;
                    --fade_in;
                }
                l *= gain * ((float)volume / 100.0f);
                r *= gain * ((float)volume / 100.0f);
                out[(size_t)frame * 2] = l;
                out[(size_t)frame * 2 + 1] = r;
                previous_l = l0;
                previous_r = r0;
                fade_out = (int)PACKET_FRAMES;
                last_missing = UINT64_MAX;
                update_peak(s, l, r);
            } else {
                uint64_t missing = source_frame / PACKET_FRAMES;
                float gain = 0.0f;
                if (missing != last_missing) {
                    last_missing = missing;
                    InterlockedIncrement(&s->lost_packets);
                    InterlockedIncrement(&s->underruns);
                    fade_out = (int)PACKET_FRAMES;
                }
                if (fade_out > 0) {
                    gain = (float)fade_out / (float)PACKET_FRAMES;
                    --fade_out;
                }
                out[(size_t)frame * 2] = previous_l * gain * ((float)volume / 100.0f);
                out[(size_t)frame * 2 + 1] = previous_r * gain * ((float)volume / 100.0f);
                fade_in = (int)PACKET_FRAMES;
            }

            cursor += 1.0 + correction_ppm / 1000000.0;
        }

        packet_index = (uint64_t)(cursor / PACKET_FRAMES);
        InterlockedExchange64(&s->play_packet, (LONG64)packet_index);
        high = InterlockedCompareExchange64(&s->highest_packet, 0, 0);
        if (high >= 0 && (uint64_t)high >= packet_index)
            InterlockedExchange(&s->buffer_ms, (LONG)(((uint64_t)high - packet_index + 1u) * 4u));
        else
            InterlockedExchange(&s->buffer_ms, 0);
        InterlockedExchange(&s->rate_ppm, (LONG)correction_ppm);

        hr = IAudioRenderClient_ReleaseBuffer(render, available, 0);
        if (FAILED(hr)) break;
    }

done:
    if (audio) IAudioClient_Stop(audio);
    if (event_handle) CloseHandle(event_handle);
    if (render) IAudioRenderClient_Release(render);
    if (audio) IAudioClient_Release(audio);
    if (device) IMMDevice_Release(device);
    if (mmcss) AvRevertMmThreadCharacteristics(mmcss);
    if (com_ok) CoUninitialize();
    return 0;
}

static BOOL add_thread(LPTHREAD_START_ROUTINE fn, void *context)
{
    HANDLE handle;
    if (g_thread_count >= ARRAYSIZE(g_threads)) return FALSE;
    handle = CreateThread(NULL, 0, fn, context, 0, NULL);
    if (!handle) return FALSE;
    g_threads[g_thread_count++] = handle;
    return TRUE;
}

int maksoft_audio_start(const MakSoftAudioConfig *config)
{
    struct in_addr parsed;
    BOOL any_route;

    if (!config) return 0;
    if (running()) maksoft_audio_stop();

    if (!g_lock_ready) {
        InitializeCriticalSection(&g_lock);
        g_lock_ready = TRUE;
    }

    EnterCriticalSection(&g_lock);
    strncpy_s(g_peer_ip, sizeof(g_peer_ip), config->peer_ip, _TRUNCATE);
    g_error[0] = '\0';
    LeaveCriticalSection(&g_lock);

    if (InetPtonA(AF_INET, config->peer_ip, &parsed) != 1) {
        set_error("Enter a valid peer IPv4 address");
        return 0;
    }

    InterlockedExchange(&g_volume_system, config->system_volume_percent);
    InterlockedExchange(&g_volume_mic, config->microphone_volume_percent);
    reset_stream(&g_stream[0]);
    reset_stream(&g_stream[1]);

    any_route = config->send_system || config->send_microphone ||
                config->receive_system || config->receive_microphone;
    InterlockedExchange(&g_failed, 0);
    InterlockedExchange(&g_peak_milli, 0);

    if (!any_route) {
        InterlockedExchange(&g_running, 1);
        return 1;
    }

    if (WSAStartup(MAKEWORD(2, 2), &g_wsa_data) != 0) {
        set_error("Winsock startup failed");
        return 0;
    }
    g_wsa_started = TRUE;

    g_stream[0].packet_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_stream[1].packet_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!g_stream[0].packet_event || !g_stream[1].packet_event) {
        set_error("Create jitter buffer event failed");
        goto fail;
    }

    InterlockedExchange(&g_running, 1);

    if (config->send_system && !add_thread(capture_worker, &g_capture_system)) goto thread_fail;
    if (config->send_microphone && !add_thread(capture_worker, &g_capture_mic)) goto thread_fail;

    if (config->receive_system) {
        if (!add_thread(receive_worker, &g_receive_system) ||
            !add_thread(playback_worker, &g_playback_system))
            goto thread_fail;
    }
    if (config->receive_microphone) {
        if (!add_thread(receive_worker, &g_receive_mic) ||
            !add_thread(playback_worker, &g_playback_mic))
            goto thread_fail;
    }
    return 1;

thread_fail:
    set_error("Unable to create all audio worker threads");
fail:
    InterlockedExchange(&g_running, 0);
    if (g_stream[0].packet_event) SetEvent(g_stream[0].packet_event);
    if (g_stream[1].packet_event) SetEvent(g_stream[1].packet_event);
    if (g_thread_count) {
        WaitForMultipleObjects(g_thread_count, g_threads, TRUE, 6000);
        for (DWORD i = 0; i < g_thread_count; ++i) {
            if (g_threads[i]) CloseHandle(g_threads[i]);
            g_threads[i] = NULL;
        }
        g_thread_count = 0;
    }
    if (g_stream[0].packet_event) {
        CloseHandle(g_stream[0].packet_event);
        g_stream[0].packet_event = NULL;
    }
    if (g_stream[1].packet_event) {
        CloseHandle(g_stream[1].packet_event);
        g_stream[1].packet_event = NULL;
    }
    if (g_wsa_started) {
        WSACleanup();
        g_wsa_started = FALSE;
    }
    return 0;
}

void maksoft_audio_stop(void)
{
    InterlockedExchange(&g_running, 0);
    if (g_stream[0].packet_event) SetEvent(g_stream[0].packet_event);
    if (g_stream[1].packet_event) SetEvent(g_stream[1].packet_event);

    if (g_thread_count) {
        WaitForMultipleObjects(g_thread_count, g_threads, TRUE, 6000);
        for (DWORD i = 0; i < g_thread_count; ++i) {
            if (g_threads[i]) CloseHandle(g_threads[i]);
            g_threads[i] = NULL;
        }
        g_thread_count = 0;
    }

    if (g_stream[0].packet_event) {
        CloseHandle(g_stream[0].packet_event);
        g_stream[0].packet_event = NULL;
    }
    if (g_stream[1].packet_event) {
        CloseHandle(g_stream[1].packet_event);
        g_stream[1].packet_event = NULL;
    }
    if (g_wsa_started) {
        WSACleanup();
        g_wsa_started = FALSE;
    }
}

void maksoft_audio_set_volumes(int system_volume_percent, int microphone_volume_percent)
{
    if (system_volume_percent < 0) system_volume_percent = 0;
    if (system_volume_percent > 200) system_volume_percent = 200;
    if (microphone_volume_percent < 0) microphone_volume_percent = 0;
    if (microphone_volume_percent > 200) microphone_volume_percent = 200;
    InterlockedExchange(&g_volume_system, system_volume_percent);
    InterlockedExchange(&g_volume_mic, microphone_volume_percent);
}

void maksoft_audio_get_stats(MakSoftAudioStats *stats)
{
    if (!stats) return;
    ZeroMemory(stats, sizeof(*stats));

    stats->running = running();
    stats->failed = InterlockedCompareExchange(&g_failed, 0, 0);

    stats->system_rx_packets = (uint64_t)InterlockedCompareExchange(&g_stream[0].rx_packets, 0, 0);
    stats->microphone_rx_packets = (uint64_t)InterlockedCompareExchange(&g_stream[1].rx_packets, 0, 0);
    stats->system_lost_packets = (uint64_t)InterlockedCompareExchange(&g_stream[0].lost_packets, 0, 0);
    stats->microphone_lost_packets = (uint64_t)InterlockedCompareExchange(&g_stream[1].lost_packets, 0, 0);
    stats->system_late_packets = (uint64_t)InterlockedCompareExchange(&g_stream[0].late_packets, 0, 0);
    stats->microphone_late_packets = (uint64_t)InterlockedCompareExchange(&g_stream[1].late_packets, 0, 0);
    stats->system_source_gap_packets = (uint64_t)InterlockedCompareExchange(&g_stream[0].source_gaps, 0, 0);
    stats->microphone_source_gap_packets = (uint64_t)InterlockedCompareExchange(&g_stream[1].source_gaps, 0, 0);
    stats->system_underruns = (uint64_t)InterlockedCompareExchange(&g_stream[0].underruns, 0, 0);
    stats->microphone_underruns = (uint64_t)InterlockedCompareExchange(&g_stream[1].underruns, 0, 0);
    stats->system_reordered_packets = (uint64_t)InterlockedCompareExchange(&g_stream[0].reordered_packets, 0, 0);
    stats->microphone_reordered_packets = (uint64_t)InterlockedCompareExchange(&g_stream[1].reordered_packets, 0, 0);

    stats->system_jitter_ms = (double)InterlockedCompareExchange(&g_stream[0].jitter_us, 0, 0) / 1000.0;
    stats->microphone_jitter_ms = (double)InterlockedCompareExchange(&g_stream[1].jitter_us, 0, 0) / 1000.0;
    stats->system_buffer_ms = (double)InterlockedCompareExchange(&g_stream[0].buffer_ms, 0, 0);
    stats->microphone_buffer_ms = (double)InterlockedCompareExchange(&g_stream[1].buffer_ms, 0, 0);
    stats->system_rate_ppm = (double)InterlockedCompareExchange(&g_stream[0].rate_ppm, 0, 0);
    stats->microphone_rate_ppm = (double)InterlockedCompareExchange(&g_stream[1].rate_ppm, 0, 0);
    stats->wave_level = InterlockedCompareExchange(&g_peak_milli, 0, 0);

    if (g_lock_ready) {
        EnterCriticalSection(&g_lock);
        strncpy_s(stats->error, sizeof(stats->error), g_error, _TRUNCATE);
        LeaveCriticalSection(&g_lock);
    }
}
