#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define UNICODE
#define _UNICODE

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <avrt.h>
#include "audio_engine.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define APP_TITLE L"MakSoft Audio LAN"
#define APP_VERSION L"0.5.0"
#define PORT_SYSTEM 39000
#define PORT_MIC 39001
#define PORT_DISCOVERY 39002
#define RATE 48000
#define CHANNELS 2
#define FRAMES 240                 /* 5 ms at 48 kHz */
#define SAMPLES (FRAMES * CHANNELS)
#define MAGIC 0x4D53414C
#define QUEUE_CAPACITY 32
#define PREBUFFER_PACKETS 16
#define PLAYBACK_BUFFER_HNS 800000LL /* 80 ms */
#define WM_APP_PEER_FOUND (WM_APP + 10)
#define WM_APP_TRAY (WM_APP + 11)
#define TIMER_UI 1
#define TRAY_ID 1

#define IDC_PEER 1001
#define IDC_CONNECT 1002
#define IDC_RESCAN 1003
#define IDC_SEND_SYSTEM 1010
#define IDC_SEND_MIC 1011
#define IDC_RECV_SYSTEM 1012
#define IDC_RECV_MIC 1013
#define IDC_PRESET_RECEIVE 1020
#define IDC_PRESET_SEND 1021
#define IDC_PRESET_FULL 1022
#define IDC_AUTOCONNECT 1030
#define IDC_STARTUP 1031
#define IDC_STATUS 1040
#define IDC_HIDE 1041
#define IDC_VOL_SYSTEM 1050
#define IDC_VOL_MIC 1051
#define IDC_VOL_SYSTEM_LABEL 1052
#define IDC_VOL_MIC_LABEL 1053
#define ID_TRAY_SHOW 2001
#define ID_TRAY_EXIT 2002

/* COM GUID storage required by this native C translation unit. */
const CLSID CLSID_MMDeviceEnumerator = {
    0xbcde0395, 0xe52f, 0x467c, {0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e}
};
const IID IID_IMMDeviceEnumerator = {
    0xa95664d2, 0x9614, 0x4f35, {0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6}
};
const IID IID_IAudioClient = {
    0x1cb9ad4c, 0xdbfa, 0x4c32, {0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2}
};
const IID IID_IAudioCaptureClient = {
    0xc8adbd64, 0xe71e, 0x48a0, {0xa4, 0xde, 0x18, 0x5c, 0x39, 0x5c, 0xd3, 0x17}
};
const IID IID_IAudioRenderClient = {
    0xf294acfc, 0x3146, 0x4483, {0xa7, 0xbf, 0xad, 0xdc, 0xa7, 0xc2, 0x60, 0xe2}
};

typedef struct PacketHeader {
    uint32_t magic;
    uint32_t sequence;
    uint16_t frames;
    uint16_t channels;
    uint32_t sample_rate;
    uint16_t stream;
    uint16_t version;
} PacketHeader;

typedef struct AudioPacket {
    PacketHeader header;
    int16_t samples[SAMPLES];
} AudioPacket;

typedef struct PacketQueue {
    AudioPacket packets[QUEUE_CAPACITY];
    LONG head;
    LONG count;
    CRITICAL_SECTION lock;
} PacketQueue;

static HINSTANCE g_instance;
static HWND g_window;
static HWND g_wave_window;
static HWND g_status;
static HWND g_diag_status;
static HWND g_peer_edit;
static HWND g_system_slider;
static HWND g_mic_slider;
static HWND g_system_volume_label;
static HWND g_mic_volume_label;
static HFONT g_font;
static HFONT g_font_bold;
static HFONT g_diag_font;
static HBRUSH g_background;
static HBRUSH g_control_background;
static NOTIFYICONDATAW g_tray;
static BOOL g_tray_added = FALSE;
static BOOL g_quitting = FALSE;

static volatile LONG g_app_running = 1;
static volatile LONG g_engine_running = 0;
static volatile LONG g_engine_started = 0;
static volatile LONG g_wave_level = 0;
static volatile LONG g_send_system = 0;
static volatile LONG g_send_mic = 0;
static volatile LONG g_recv_system = 0;
static volatile LONG g_recv_mic = 0;
static volatile LONG g_system_volume = 100;
static volatile LONG g_mic_volume = 100;

static HANDLE g_discovery_thread;
static HANDLE g_audio_threads[6];
static DWORD g_audio_thread_count;
static SOCKET g_discovery_socket = INVALID_SOCKET;

static CRITICAL_SECTION g_peer_lock;
static char g_peer_ip[64] = "";
static BOOL g_peer_available = FALSE;
static PacketQueue g_queues[2];
static const wchar_t *g_startup_value_name = L"MakSoftAudioLAN";

static BOOL app_running(void)
{
    return InterlockedCompareExchange(&g_app_running, 1, 1) == 1;
}
static BOOL engine_running(void)
{
    return app_running() &&
           InterlockedCompareExchange(&g_engine_running, 1, 1) == 1;
}
static BOOL flag_value(volatile LONG *flag)
{
    return InterlockedCompareExchange(flag, 1, 1) == 1;
}

static void set_status(const wchar_t *message)
{
    if (g_status)
        SetWindowTextW(g_status, message);
}

static void set_status_peer(const char *peer, const wchar_t *prefix)
{
    wchar_t wide_ip[64];
    wchar_t message[256];
    MultiByteToWideChar(CP_UTF8, 0, peer, -1, wide_ip, ARRAYSIZE(wide_ip));
    wsprintfW(message, L"%s %s", prefix, wide_ip);
    set_status(message);
}

static BOOL get_peer_copy(char *buffer, size_t capacity)
{
    BOOL valid;
    EnterCriticalSection(&g_peer_lock);
    valid = g_peer_available && g_peer_ip[0] != '\0';
    if (valid)
        strncpy_s(buffer, capacity, g_peer_ip, _TRUNCATE);
    else if (capacity > 0)
        buffer[0] = '\0';
    LeaveCriticalSection(&g_peer_lock);
    return valid;
}

static BOOL set_peer_ip(const char *ip)
{
    struct in_addr parsed;
    if (!ip || InetPtonA(AF_INET, ip, &parsed) != 1)
        return FALSE;
    EnterCriticalSection(&g_peer_lock);
    strncpy_s(g_peer_ip, sizeof(g_peer_ip), ip, _TRUNCATE);
    g_peer_available = TRUE;
    LeaveCriticalSection(&g_peer_lock);
    return TRUE;
}

static void queue_init(PacketQueue *queue)
{
    ZeroMemory(queue, sizeof(*queue));
    InitializeCriticalSection(&queue->lock);
}

static void queue_destroy(PacketQueue *queue)
{
    DeleteCriticalSection(&queue->lock);
}

static void queue_clear(PacketQueue *queue)
{
    EnterCriticalSection(&queue->lock);
    queue->head = 0;
    queue->count = 0;
    LeaveCriticalSection(&queue->lock);
}

static LONG queue_count(PacketQueue *queue)
{
    LONG count;
    EnterCriticalSection(&queue->lock);
    count = queue->count;
    LeaveCriticalSection(&queue->lock);
    return count;
}

static void queue_push(PacketQueue *queue, const AudioPacket *packet)
{
    LONG index;
    EnterCriticalSection(&queue->lock);

    /* Bound queued latency. If the consumer falls behind, discard the oldest. */
    if (queue->count >= QUEUE_CAPACITY) {
        queue->head = (queue->head + 1) % QUEUE_CAPACITY;
        --queue->count;
    }

    index = (queue->head + queue->count) % QUEUE_CAPACITY;
    memcpy(&queue->packets[index], packet, sizeof(*packet));
    ++queue->count;
    LeaveCriticalSection(&queue->lock);
}

static BOOL queue_pop(PacketQueue *queue, AudioPacket *packet)
{
    BOOL available = FALSE;
    EnterCriticalSection(&queue->lock);
    if (queue->count > 0) {
        memcpy(packet, &queue->packets[queue->head], sizeof(*packet));
        queue->head = (queue->head + 1) % QUEUE_CAPACITY;
        --queue->count;
        available = TRUE;
    }
    LeaveCriticalSection(&queue->lock);
    return available;
}

static void make_float_format(WAVEFORMATEX *format)
{
    ZeroMemory(format, sizeof(*format));
    format->wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    format->nChannels = CHANNELS;
    format->nSamplesPerSec = RATE;
    format->wBitsPerSample = 32;
    format->nBlockAlign = CHANNELS * sizeof(float);
    format->nAvgBytesPerSec = RATE * format->nBlockAlign;
    format->cbSize = 0;
}

static HRESULT get_default_device(EDataFlow flow, ERole role, IMMDevice **out)
{
    IMMDeviceEnumerator *enumerator = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL,
                                  &IID_IMMDeviceEnumerator, (void **)&enumerator);
    if (SUCCEEDED(hr))
        hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, flow, role, out);
    if (enumerator)
        IMMDeviceEnumerator_Release(enumerator);
    return hr;
}

static int16_t float_to_pcm16(float value)
{
    if (value > 1.0f) value = 1.0f;
    if (value < -1.0f) value = -1.0f;
    if (value >= 0.0f)
        return (int16_t)(value * 32767.0f + 0.5f);
    return (int16_t)(value * 32768.0f - 0.5f);
}

static float pcm16_to_float(int16_t value, LONG volume)
{
    float output = ((float)value / 32768.0f) * ((float)volume / 100.0f);
    if (output > 1.0f) output = 1.0f;
    if (output < -1.0f) output = -1.0f;
    return output;
}


static void fill_render_buffer(float *out_samples, UINT32 frame_count,
                               PacketQueue *queue, AudioPacket *current_packet,
                               UINT32 *current_offset, BOOL *have_packet,
                               LONG volume)
{
    UINT32 written = 0;

    while (written < frame_count) {
        if (!*have_packet || *current_offset >= FRAMES) {
            *have_packet = queue_pop(queue, current_packet);
            *current_offset = 0;
            if (!*have_packet)
                break;
        }

        {
            UINT32 remaining_packet = FRAMES - *current_offset;
            UINT32 remaining_output = frame_count - written;
            UINT32 count = remaining_packet < remaining_output
                ? remaining_packet : remaining_output;

            for (UINT32 frame = 0; frame < count; ++frame) {
                size_t base = (size_t)(*current_offset + frame) * CHANNELS;
                size_t target = (size_t)(written + frame) * CHANNELS;
                out_samples[target] = pcm16_to_float(current_packet->samples[base], volume);
                out_samples[target + 1] = pcm16_to_float(current_packet->samples[base + 1], volume);
            }

            written += count;
            *current_offset += count;
        }
    }

    if (written < frame_count) {
        memset(out_samples + (size_t)written * CHANNELS, 0,
               (size_t)(frame_count - written) * CHANNELS * sizeof(float));
    }
}

static void update_wave_from_float(const float *samples, size_t count)
{
    float peak = 0.0f;
    size_t index;
    for (index = 0; index < count; ++index) {
        float value = (float)fabs(samples[index]);
        if (value > peak)
            peak = value;
    }
    if (peak > 1.0f) peak = 1.0f;
    InterlockedExchange(&g_wave_level, (LONG)(peak * 1000.0f));
}

static void update_wave_from_pcm(const int16_t *samples, size_t count)
{
    float peak = 0.0f;
    size_t index;
    for (index = 0; index < count; ++index) {
        float value = (float)fabs((double)samples[index] / 32768.0);
        if (value > peak)
            peak = value;
    }
    if (peak > 1.0f) peak = 1.0f;
    InterlockedExchange(&g_wave_level, (LONG)(peak * 1000.0f));
}

/* Captures either Windows system playback (loopback) or the default microphone. */
static DWORD WINAPI capture_thread(LPVOID argument)
{
    int stream = (int)(INT_PTR)argument;
    HRESULT hr;
    BOOL com_initialized = FALSE;
    IMMDevice *device = NULL;
    IAudioClient *client = NULL;
    IAudioCaptureClient *capture = NULL;
    WAVEFORMATEX format;
    HANDLE event_handle = NULL;
    HANDLE mmcss = NULL;
    DWORD mmcss_task = 0;
    SOCKET socket_handle = INVALID_SOCKET;
    struct sockaddr_in destination;
    char peer_ip[64];

    if (!get_peer_copy(peer_ip, sizeof(peer_ip)))
        return 1;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr))
        return 1;
    com_initialized = TRUE;
    mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &mmcss_task);

    hr = get_default_device(stream == 1 ? eRender : eCapture,
                            stream == 1 ? eConsole : eCommunications, &device);
    if (FAILED(hr))
        goto cleanup;

    hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL,
                            NULL, (void **)&client);
    if (FAILED(hr))
        goto cleanup;

    make_float_format(&format);
    event_handle = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!event_handle)
        goto cleanup;

    {
        DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                      AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                      AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        if (stream == 1)
            flags |= AUDCLNT_STREAMFLAGS_LOOPBACK;
        hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, flags,
                                     0, 0, &format, NULL);
    }
    if (FAILED(hr))
        goto cleanup;

    hr = IAudioClient_SetEventHandle(client, event_handle);
    if (FAILED(hr))
        goto cleanup;
    hr = IAudioClient_GetService(client, &IID_IAudioCaptureClient,
                                 (void **)&capture);
    if (FAILED(hr))
        goto cleanup;

    socket_handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (socket_handle == INVALID_SOCKET)
        goto cleanup;

    ZeroMemory(&destination, sizeof(destination));
    destination.sin_family = AF_INET;
    destination.sin_port = htons(stream == 1 ? PORT_SYSTEM : PORT_MIC);
    if (InetPtonA(AF_INET, peer_ip, &destination.sin_addr) != 1)
        goto cleanup;

    hr = IAudioClient_Start(client);
    if (FAILED(hr))
        goto cleanup;

    {
        uint32_t sequence = 0;
        float input_samples[SAMPLES];
        size_t used = 0;

        while (engine_running()) {
            DWORD wait_result = WaitForSingleObject(event_handle, 100);
            if (!engine_running())
                break;
            if (wait_result == WAIT_TIMEOUT)
                continue;
            if (wait_result != WAIT_OBJECT_0)
                break;

            for (;;) {
                BYTE *data = NULL;
                UINT32 frames = 0;
                DWORD buffer_flags = 0;

                hr = IAudioCaptureClient_GetBuffer(
                    capture, &data, &frames, &buffer_flags, NULL, NULL);
                if (hr == AUDCLNT_S_BUFFER_EMPTY)
                    break;
                if (FAILED(hr))
                    goto cleanup;

                if (frames == 0) {
                    IAudioCaptureClient_ReleaseBuffer(capture, 0);
                    break;
                }

                for (UINT32 frame = 0; frame < frames; ++frame) {
                    float left = 0.0f, right = 0.0f;
                    if (!(buffer_flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
                        const float *input = (const float *)data + frame * CHANNELS;
                        left = input[0];
                        right = input[1];
                    }

                    input_samples[used++] = left;
                    input_samples[used++] = right;

                    if (used == SAMPLES) {
                        AudioPacket packet;
                        packet.header.magic = MAGIC;
                        packet.header.sequence = sequence++;
                        packet.header.frames = FRAMES;
                        packet.header.channels = CHANNELS;
                        packet.header.sample_rate = RATE;
                        packet.header.stream = (uint16_t)stream;
                        packet.header.version = 4;

                        for (size_t sample = 0; sample < SAMPLES; ++sample)
                            packet.samples[sample] = float_to_pcm16(input_samples[sample]);

                        update_wave_from_float(input_samples, SAMPLES);
                        (void)sendto(socket_handle, (const char *)&packet,
                                     (int)sizeof(packet), 0,
                                     (const struct sockaddr *)&destination,
                                     sizeof(destination));
                        used = 0;
                    }
                }

                hr = IAudioCaptureClient_ReleaseBuffer(capture, frames);
                if (FAILED(hr))
                    goto cleanup;
            }
        }
    }

cleanup:
    if (client)
        IAudioClient_Stop(client);
    if (socket_handle != INVALID_SOCKET)
        closesocket(socket_handle);
    if (event_handle)
        CloseHandle(event_handle);
    if (capture)
        IAudioCaptureClient_Release(capture);
    if (client)
        IAudioClient_Release(client);
    if (device)
        IMMDevice_Release(device);
    if (mmcss)
        AvRevertMmThreadCharacteristics(mmcss);
    if (com_initialized)
        CoUninitialize();
    return 0;
}

/* Network receive is separated from audio rendering to absorb LAN jitter. */
static DWORD WINAPI receive_thread(LPVOID argument)
{
    int stream = (int)(INT_PTR)argument;
    SOCKET socket_handle = INVALID_SOCKET;
    struct sockaddr_in local_address;
    int timeout_ms = 100;
    char peer_ip[64];
    struct in_addr expected_peer;
    uint32_t last_sequence = 0;
    BOOL have_sequence = FALSE;
    AudioPacket packet;

    if (!get_peer_copy(peer_ip, sizeof(peer_ip)) ||
        InetPtonA(AF_INET, peer_ip, &expected_peer) != 1)
        return 1;

    socket_handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (socket_handle == INVALID_SOCKET)
        return 1;

    setsockopt(socket_handle, SOL_SOCKET, SO_RCVTIMEO,
               (const char *)&timeout_ms, sizeof(timeout_ms));

    ZeroMemory(&local_address, sizeof(local_address));
    local_address.sin_family = AF_INET;
    local_address.sin_port = htons(stream == 1 ? PORT_SYSTEM : PORT_MIC);
    local_address.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(socket_handle, (const struct sockaddr *)&local_address,
             sizeof(local_address)) == SOCKET_ERROR) {
        closesocket(socket_handle);
        return 1;
    }

    while (engine_running()) {
        struct sockaddr_in sender;
        int sender_length = sizeof(sender);
        int received = recvfrom(socket_handle, (char *)&packet,
                                (int)sizeof(packet), 0,
                                (struct sockaddr *)&sender, &sender_length);
        if (received == SOCKET_ERROR) {
            int error = WSAGetLastError();
            if (!engine_running())
                break;
            if (error == WSAETIMEDOUT || error == WSAEWOULDBLOCK)
                continue;
            continue;
        }

        if (sender.sin_addr.s_addr != expected_peer.s_addr ||
            received != (int)sizeof(packet))
            continue;

        if (packet.header.magic != MAGIC ||
            packet.header.stream != stream ||
            packet.header.channels != CHANNELS ||
            packet.header.sample_rate != RATE ||
            packet.header.frames != FRAMES ||
            packet.header.version != 4)
            continue;

        if (have_sequence && (int32_t)(packet.header.sequence - last_sequence) <= 0)
            continue;

        last_sequence = packet.header.sequence;
        have_sequence = TRUE;
        queue_push(&g_queues[stream - 1], &packet);
    }

    closesocket(socket_handle);
    return 0;
}

/* WASAPI event-driven render loop; network arrival never drives the audio clock. */
static DWORD WINAPI playback_thread(LPVOID argument)
{
    int stream = (int)(INT_PTR)argument;
    HRESULT hr;
    BOOL com_initialized = FALSE;
    IMMDevice *device = NULL;
    IAudioClient *client = NULL;
    IAudioRenderClient *render = NULL;
    WAVEFORMATEX format;
    HANDLE audio_event = NULL;
    HANDLE mmcss = NULL;
    DWORD mmcss_task = 0;
    UINT32 buffer_frames = 0;
    AudioPacket current_packet;
    UINT32 current_offset = 0;
    BOOL have_packet = FALSE;
    PacketQueue *queue = &g_queues[stream - 1];

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr))
        return 1;
    com_initialized = TRUE;
    mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &mmcss_task);

    hr = get_default_device(eRender, eConsole, &device);
    if (FAILED(hr))
        goto cleanup;

    hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL,
                            NULL, (void **)&client);
    if (FAILED(hr))
        goto cleanup;

    make_float_format(&format);
    audio_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!audio_event)
        goto cleanup;

    hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
        AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
        AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
        PLAYBACK_BUFFER_HNS, 0, &format, NULL);
    if (FAILED(hr))
        goto cleanup;

    hr = IAudioClient_SetEventHandle(client, audio_event);
    if (FAILED(hr))
        goto cleanup;
    hr = IAudioClient_GetBufferSize(client, &buffer_frames);
    if (FAILED(hr))
        goto cleanup;
    hr = IAudioClient_GetService(client, &IID_IAudioRenderClient,
                                 (void **)&render);
    if (FAILED(hr))
        goto cleanup;

    /*
       Pre-fill the shared-mode render buffer before starting the WASAPI clock.
       This avoids starting with an empty render buffer and then playing network
       packets in bursts. The 16-packet cushion is 80 ms at 5 ms per packet.
    */
    while (engine_running() && queue_count(queue) < PREBUFFER_PACKETS)
        Sleep(2);
    if (!engine_running())
        goto cleanup;

    {
        BYTE *initial_output = NULL;
        LONG volume = stream == 1
            ? InterlockedCompareExchange(&g_system_volume, 0, 0)
            : InterlockedCompareExchange(&g_mic_volume, 0, 0);

        hr = IAudioRenderClient_GetBuffer(render, buffer_frames, &initial_output);
        if (FAILED(hr))
            goto cleanup;
        fill_render_buffer((float *)initial_output, buffer_frames, queue,
                           &current_packet, &current_offset, &have_packet, volume);
        hr = IAudioRenderClient_ReleaseBuffer(render, buffer_frames, 0);
        if (FAILED(hr))
            goto cleanup;
    }

    hr = IAudioClient_Start(client);
    if (FAILED(hr))
        goto cleanup;

    while (engine_running()) {
        DWORD wait_result = WaitForSingleObject(audio_event, 100);
        UINT32 padding = 0;
        UINT32 available_frames;
        BYTE *output = NULL;
        LONG volume = stream == 1
            ? InterlockedCompareExchange(&g_system_volume, 0, 0)
            : InterlockedCompareExchange(&g_mic_volume, 0, 0);

        if (!engine_running())
            break;
        if (wait_result == WAIT_TIMEOUT)
            continue;
        if (wait_result != WAIT_OBJECT_0)
            break;

        hr = IAudioClient_GetCurrentPadding(client, &padding);
        if (FAILED(hr))
            break;

        available_frames = padding < buffer_frames ? buffer_frames - padding : 0;
        if (available_frames == 0)
            continue;

        hr = IAudioRenderClient_GetBuffer(render, available_frames, &output);
        if (FAILED(hr))
            break;

        fill_render_buffer((float *)output, available_frames, queue,
                           &current_packet, &current_offset, &have_packet, volume);

        hr = IAudioRenderClient_ReleaseBuffer(render, available_frames, 0);
        if (FAILED(hr))
            break;
    }

cleanup:
    if (client)
        IAudioClient_Stop(client);
    if (audio_event)
        CloseHandle(audio_event);
    if (render)
        IAudioRenderClient_Release(render);
    if (client)
        IAudioClient_Release(client);
    if (device)
        IMMDevice_Release(device);
    if (mmcss)
        AvRevertMmThreadCharacteristics(mmcss);
    if (com_initialized)
        CoUninitialize();
    return 0;
}

static BOOL is_local_address(struct in_addr address)
{
    char hostname[256];
    struct hostent *host;
    if (address.s_addr == htonl(INADDR_LOOPBACK))
        return TRUE;
    if (gethostname(hostname, sizeof(hostname)) != 0)
        return FALSE;
    host = gethostbyname(hostname);
    if (!host || !host->h_addr_list)
        return FALSE;
    for (char **entry = host->h_addr_list; *entry != NULL; ++entry) {
        struct in_addr local;
        memcpy(&local, *entry, sizeof(local));
        if (local.s_addr == address.s_addr)
            return TRUE;
    }
    return FALSE;
}

static void broadcast_probe(void)
{
    SOCKET socket_handle;
    struct sockaddr_in address;
    BOOL enabled = TRUE;
    const char hello[] = "MAKSOFT_AUDIO_LAN_DISCOVERY_04";

    socket_handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (socket_handle == INVALID_SOCKET)
        return;

    setsockopt(socket_handle, SOL_SOCKET, SO_BROADCAST,
               (const char *)&enabled, sizeof(enabled));

    ZeroMemory(&address, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons(PORT_DISCOVERY);
    address.sin_addr.s_addr = INADDR_BROADCAST;

    (void)sendto(socket_handle, hello, (int)sizeof(hello), 0,
                 (const struct sockaddr *)&address, sizeof(address));
    closesocket(socket_handle);
}

static DWORD WINAPI discovery_thread(LPVOID unused)
{
    BOOL enabled = TRUE;
    struct sockaddr_in local_address;
    char buffer[128];
    const char hello[] = "MAKSOFT_AUDIO_LAN_DISCOVERY_04";

    (void)unused;
    g_discovery_socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (g_discovery_socket == INVALID_SOCKET)
        return 1;

    setsockopt(g_discovery_socket, SOL_SOCKET, SO_REUSEADDR,
               (const char *)&enabled, sizeof(enabled));
    setsockopt(g_discovery_socket, SOL_SOCKET, SO_BROADCAST,
               (const char *)&enabled, sizeof(enabled));

    ZeroMemory(&local_address, sizeof(local_address));
    local_address.sin_family = AF_INET;
    local_address.sin_port = htons(PORT_DISCOVERY);
    local_address.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(g_discovery_socket, (const struct sockaddr *)&local_address,
             sizeof(local_address)) == SOCKET_ERROR) {
        closesocket(g_discovery_socket);
        g_discovery_socket = INVALID_SOCKET;
        return 1;
    }

    while (app_running()) {
        struct sockaddr_in sender;
        int sender_length = sizeof(sender);
        fd_set read_set;
        struct timeval timeout;
        int ready;

        (void)sendto(g_discovery_socket, hello, (int)sizeof(hello), 0,
                     (const struct sockaddr *)&(struct sockaddr_in){
                         .sin_family = AF_INET,
                         .sin_port = htons(PORT_DISCOVERY),
                         .sin_addr.s_addr = INADDR_BROADCAST
                     }, sizeof(struct sockaddr_in));

        FD_ZERO(&read_set);
        FD_SET(g_discovery_socket, &read_set);
        timeout.tv_sec = 10;
        timeout.tv_usec = 0;
        ready = select(0, &read_set, NULL, NULL, &timeout);
        if (ready <= 0)
            continue;

        {
            int received = recvfrom(g_discovery_socket, buffer,
                                    (int)sizeof(buffer) - 1, 0,
                                    (struct sockaddr *)&sender, &sender_length);
            if (received <= 0)
                continue;
            buffer[received] = '\0';
            if (strcmp(buffer, hello) != 0 || is_local_address(sender.sin_addr))
                continue;

            {
                char ip[64];
                const char *address = inet_ntoa(sender.sin_addr);
                if (!address)
                    continue;
                strncpy_s(ip, sizeof(ip), address, _TRUNCATE);

                EnterCriticalSection(&g_peer_lock);
                strncpy_s(g_peer_ip, sizeof(g_peer_ip), ip, _TRUNCATE);
                g_peer_available = TRUE;
                LeaveCriticalSection(&g_peer_lock);

                if (g_window)
                    PostMessageW(g_window, WM_APP_PEER_FOUND, 0, 0);
            }
        }
    }

    if (g_discovery_socket != INVALID_SOCKET) {
        closesocket(g_discovery_socket);
        g_discovery_socket = INVALID_SOCKET;
    }
    return 0;
}

static BOOL launch_worker(LPTHREAD_START_ROUTINE procedure, int stream)
{
    HANDLE thread_handle;
    if (g_audio_thread_count >= ARRAYSIZE(g_audio_threads))
        return FALSE;
    thread_handle = CreateThread(NULL, 0, procedure,
                                 (LPVOID)(INT_PTR)stream, 0, NULL);
    if (!thread_handle)
        return FALSE;
    g_audio_threads[g_audio_thread_count++] = thread_handle;
    return TRUE;
}

static void stop_audio_engine(void)
{
    InterlockedExchange(&g_engine_running, 0);
    maksoft_audio_stop();
    InterlockedExchange(&g_engine_started, 0);
}

static BOOL start_audio_engine(void)
{
    char peer[64];
    MakSoftAudioConfig config;
    MakSoftAudioStats stats;

    if (!get_peer_copy(peer, sizeof(peer))) {
        set_status(L"No peer found. Waiting for discovery or enter an IPv4 address.");
        return FALSE;
    }

    ZeroMemory(&config, sizeof(config));
    strncpy_s(config.peer_ip, sizeof(config.peer_ip), peer, _TRUNCATE);
    config.send_system = flag_value(&g_send_system);
    config.send_microphone = flag_value(&g_send_mic);
    config.receive_system = flag_value(&g_recv_system);
    config.receive_microphone = flag_value(&g_recv_mic);
    config.system_volume_percent = (int)InterlockedCompareExchange(&g_system_volume, 0, 0);
    config.microphone_volume_percent = (int)InterlockedCompareExchange(&g_mic_volume, 0, 0);

    stop_audio_engine();

    if (!maksoft_audio_start(&config)) {
        maksoft_audio_get_stats(&stats);
        if (stats.error[0]) {
            wchar_t message[200];
            MultiByteToWideChar(CP_UTF8, 0, stats.error, -1, message, ARRAYSIZE(message));
            set_status(message);
        } else {
            set_status(L"Audio engine could not start. Check Windows audio devices and firewall rules.");
        }
        return FALSE;
    }

    InterlockedExchange(&g_engine_running, 1);
    InterlockedExchange(&g_engine_started, 1);

    if (!config.send_system && !config.send_microphone &&
        !config.receive_system && !config.receive_microphone)
        set_status_peer(peer, L"Connected (audio routes are OFF):");
    else
        set_status_peer(peer, L"Audio engine connected to:");
    return TRUE;
}

static void update_volume_labels(void)
{
    wchar_t text[128];
    LONG system_volume = InterlockedCompareExchange(&g_system_volume, 0, 0);
    LONG mic_volume = InterlockedCompareExchange(&g_mic_volume, 0, 0);

    wsprintfW(text, L"Remote system volume: %ld%%", system_volume);
    if (g_system_volume_label)
        SetWindowTextW(g_system_volume_label, text);

    wsprintfW(text, L"Remote microphone volume: %ld%%", mic_volume);
    if (g_mic_volume_label)
        SetWindowTextW(g_mic_volume_label, text);
}

static void apply_audio_switches(void)
{
    g_send_system = (SendMessageW(GetDlgItem(g_window, IDC_SEND_SYSTEM), BM_GETCHECK, 0, 0) == BST_CHECKED);
    g_send_mic = (SendMessageW(GetDlgItem(g_window, IDC_SEND_MIC), BM_GETCHECK, 0, 0) == BST_CHECKED);
    g_recv_system = (SendMessageW(GetDlgItem(g_window, IDC_RECV_SYSTEM), BM_GETCHECK, 0, 0) == BST_CHECKED);
    g_recv_mic = (SendMessageW(GetDlgItem(g_window, IDC_RECV_MIC), BM_GETCHECK, 0, 0) == BST_CHECKED);

    if (InterlockedCompareExchange(&g_engine_started, 1, 1) == 1)
        start_audio_engine();
}

static void set_switches(BOOL send_system, BOOL send_mic,
                         BOOL recv_system, BOOL recv_mic)
{
    SendMessageW(GetDlgItem(g_window, IDC_SEND_SYSTEM), BM_SETCHECK,
                 send_system ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(GetDlgItem(g_window, IDC_SEND_MIC), BM_SETCHECK,
                 send_mic ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(GetDlgItem(g_window, IDC_RECV_SYSTEM), BM_SETCHECK,
                 recv_system ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(GetDlgItem(g_window, IDC_RECV_MIC), BM_SETCHECK,
                 recv_mic ? BST_CHECKED : BST_UNCHECKED, 0);
    apply_audio_switches();
}

static BOOL is_startup_enabled(void)
{
    HKEY key;
    WCHAR value[1024];
    DWORD type = 0, bytes = sizeof(value);
    BOOL enabled = FALSE;

    if (RegOpenKeyExW(HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
        0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return FALSE;

    if (RegQueryValueExW(key, g_startup_value_name, NULL, &type,
                         (BYTE *)value, &bytes) == ERROR_SUCCESS && type == REG_SZ)
        enabled = TRUE;
    RegCloseKey(key);
    return enabled;
}

static BOOL set_startup_enabled(BOOL enabled)
{
    HKEY key;
    LONG status = RegCreateKeyExW(HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
        0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL);
    if (status != ERROR_SUCCESS)
        return FALSE;

    if (enabled) {
        WCHAR path[MAX_PATH];
        WCHAR command[MAX_PATH + 32];
        DWORD length = GetModuleFileNameW(NULL, path, MAX_PATH);
        if (length == 0 || length >= MAX_PATH) {
            RegCloseKey(key);
            return FALSE;
        }
        wsprintfW(command, L"\"%s\" /tray", path);
        status = RegSetValueExW(key, g_startup_value_name, 0, REG_SZ,
                                (const BYTE *)command,
                                (DWORD)((wcslen(command) + 1) * sizeof(WCHAR)));
    } else {
        status = RegDeleteValueW(key, g_startup_value_name);
        if (status == ERROR_FILE_NOT_FOUND)
            status = ERROR_SUCCESS;
    }
    RegCloseKey(key);
    return status == ERROR_SUCCESS;
}

static void add_tray_icon(void)
{
    if (g_tray_added)
        return;

    ZeroMemory(&g_tray, sizeof(g_tray));
    g_tray.cbSize = sizeof(g_tray);
    g_tray.hWnd = g_window;
    g_tray.uID = TRAY_ID;
    g_tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_tray.uCallbackMessage = WM_APP_TRAY;
    g_tray.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    wcscpy_s(g_tray.szTip, ARRAYSIZE(g_tray.szTip), L"MakSoft Audio LAN");
    g_tray_added = Shell_NotifyIconW(NIM_ADD, &g_tray);
}

static void remove_tray_icon(void)
{
    if (g_tray_added) {
        Shell_NotifyIconW(NIM_DELETE, &g_tray);
        g_tray_added = FALSE;
    }
}

static void show_from_tray(void)
{
    ShowWindow(g_window, SW_SHOW);
    ShowWindow(g_window, SW_RESTORE);
    SetTimer(g_window, TIMER_UI, 250, NULL);
    SetForegroundWindow(g_window);
}

static void show_tray_menu(void)
{
    POINT point;
    HMENU menu = CreatePopupMenu();
    if (!menu)
        return;

    AppendMenuW(menu, MF_STRING, ID_TRAY_SHOW, L"Open MakSoft Audio LAN");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, ID_TRAY_EXIT, L"Exit");
    GetCursorPos(&point);
    SetForegroundWindow(g_window);

    {
        UINT selected = TrackPopupMenu(menu,
            TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY,
            point.x, point.y, 0, g_window, NULL);
        if (selected == ID_TRAY_SHOW)
            show_from_tray();
        else if (selected == ID_TRAY_EXIT) {
            g_quitting = TRUE;
            DestroyWindow(g_window);
        }
    }
    DestroyMenu(menu);
}

static void create_control(HWND parent, const wchar_t *klass,
                           const wchar_t *text, DWORD style,
                           int x, int y, int width, int height, int id)
{
    HWND control = CreateWindowExW(0, klass, text,
        WS_CHILD | WS_VISIBLE | style,
        x, y, width, height, parent, (HMENU)(INT_PTR)id,
        g_instance, NULL);
    if (control && g_font)
        SendMessageW(control, WM_SETFONT, (WPARAM)g_font, TRUE);
}

static HWND create_volume_slider(HWND parent, int id, int x, int y)
{
    HWND slider = CreateWindowExW(0, TRACKBAR_CLASSW, L"",
        WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS | TBS_HORZ,
        x, y, 290, 30, parent, (HMENU)(INT_PTR)id, g_instance, NULL);
    if (slider) {
        SendMessageW(slider, WM_SETFONT, (WPARAM)g_font, TRUE);
        SendMessageW(slider, TBM_SETRANGE, TRUE, MAKELONG(0, 200));
        SendMessageW(slider, TBM_SETPAGESIZE, 0, 10);
        SendMessageW(slider, TBM_SETTICFREQ, 25, 0);
        SendMessageW(slider, TBM_SETPOS, TRUE, 100);
    }
    return slider;
}

static void create_ui(HWND window)
{
    create_control(window, L"STATIC", L"MAKSOFT AUDIO LAN", SS_LEFT,
                   28, 18, 360, 34, 0);
    create_control(window, L"STATIC", L"LOW-LATENCY AUDIO OVER YOUR LOCAL NETWORK",
                   SS_LEFT, 30, 52, 450, 22, 0);

    create_control(window, L"STATIC", L"PEER PC", SS_LEFT,
                   30, 96, 100, 22, 0);
    g_peer_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        30, 122, 260, 32, window, (HMENU)(INT_PTR)IDC_PEER,
        g_instance, NULL);
    if (g_peer_edit && g_font)
        SendMessageW(g_peer_edit, WM_SETFONT, (WPARAM)g_font, TRUE);

    create_control(window, L"BUTTON", L"Connect", BS_PUSHBUTTON,
                   302, 122, 100, 32, IDC_CONNECT);
    create_control(window, L"BUTTON", L"Rescan", BS_PUSHBUTTON,
                   412, 122, 90, 32, IDC_RESCAN);

    g_status = CreateWindowExW(0, L"STATIC",
        L"Searching for another MakSoft PC on your LAN...",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        30, 166, 680, 24, window, (HMENU)(INT_PTR)IDC_STATUS,
        g_instance, NULL);
    if (g_status && g_font)
        SendMessageW(g_status, WM_SETFONT, (WPARAM)g_font, TRUE);

    g_diag_status = CreateWindowExW(0, L"STATIC",
        L"Audio diagnostics: waiting for packets",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        30, 190, 710, 20, window, NULL, g_instance, NULL);
    if (g_diag_status && g_diag_font)
        SendMessageW(g_diag_status, WM_SETFONT, (WPARAM)g_diag_font, TRUE);

    create_control(window, L"STATIC", L"TRANSMIT TO PEER", SS_LEFT,
                   30, 216, 280, 24, 0);
    create_control(window, L"STATIC", L"RECEIVE FROM PEER", SS_LEFT,
                   370, 216, 300, 24, 0);

    create_control(window, L"BUTTON", L"System audio", BS_AUTOCHECKBOX | WS_TABSTOP,
                   32, 246, 250, 28, IDC_SEND_SYSTEM);
    create_control(window, L"BUTTON", L"Microphone", BS_AUTOCHECKBOX | WS_TABSTOP,
                   32, 282, 250, 28, IDC_SEND_MIC);
    create_control(window, L"BUTTON", L"System audio", BS_AUTOCHECKBOX | WS_TABSTOP,
                   372, 246, 250, 28, IDC_RECV_SYSTEM);
    create_control(window, L"BUTTON", L"Microphone", BS_AUTOCHECKBOX | WS_TABSTOP,
                   372, 282, 250, 28, IDC_RECV_MIC);

    SendMessageW(GetDlgItem(window, IDC_SEND_SYSTEM), BM_SETCHECK, BST_UNCHECKED, 0);
    SendMessageW(GetDlgItem(window, IDC_SEND_MIC), BM_SETCHECK, BST_UNCHECKED, 0);
    SendMessageW(GetDlgItem(window, IDC_RECV_SYSTEM), BM_SETCHECK, BST_UNCHECKED, 0);
    SendMessageW(GetDlgItem(window, IDC_RECV_MIC), BM_SETCHECK, BST_UNCHECKED, 0);

    g_system_volume_label = CreateWindowExW(0, L"STATIC",
        L"Remote system volume: 100%", WS_CHILD | WS_VISIBLE | SS_LEFT,
        372, 316, 280, 22, window, (HMENU)(INT_PTR)IDC_VOL_SYSTEM_LABEL,
        g_instance, NULL);
    if (g_system_volume_label && g_font)
        SendMessageW(g_system_volume_label, WM_SETFONT, (WPARAM)g_font, TRUE);
    g_system_slider = create_volume_slider(window, IDC_VOL_SYSTEM, 372, 338);

    g_mic_volume_label = CreateWindowExW(0, L"STATIC",
        L"Remote microphone volume: 100%", WS_CHILD | WS_VISIBLE | SS_LEFT,
        372, 374, 290, 22, window, (HMENU)(INT_PTR)IDC_VOL_MIC_LABEL,
        g_instance, NULL);
    if (g_mic_volume_label && g_font)
        SendMessageW(g_mic_volume_label, WM_SETFONT, (WPARAM)g_font, TRUE);
    g_mic_slider = create_volume_slider(window, IDC_VOL_MIC, 372, 396);

    create_control(window, L"STATIC", L"QUICK MODES", SS_LEFT,
                   30, 438, 200, 22, 0);
    create_control(window, L"BUTTON", L"Receive system only", BS_PUSHBUTTON,
                   30, 464, 190, 34, IDC_PRESET_RECEIVE);
    create_control(window, L"BUTTON", L"Send system only", BS_PUSHBUTTON,
                   230, 464, 170, 34, IDC_PRESET_SEND);
    create_control(window, L"BUTTON", L"Full duplex", BS_PUSHBUTTON,
                   410, 464, 130, 34, IDC_PRESET_FULL);

    create_control(window, L"BUTTON", L"Auto-connect when peer is found",
                   BS_AUTOCHECKBOX | WS_TABSTOP,
                   30, 518, 260, 26, IDC_AUTOCONNECT);
    SendMessageW(GetDlgItem(window, IDC_AUTOCONNECT), BM_SETCHECK, BST_CHECKED, 0);

    create_control(window, L"BUTTON", L"Start MakSoft with Windows (opens in tray)",
                   BS_AUTOCHECKBOX | WS_TABSTOP,
                   310, 518, 380, 26, IDC_STARTUP);
    if (is_startup_enabled())
        SendMessageW(GetDlgItem(window, IDC_STARTUP), BM_SETCHECK, BST_CHECKED, 0);

    g_wave_window = CreateWindowExW(0, L"MakSoftWave", L"",
        WS_CHILD | WS_VISIBLE,
        30, 558, 680, 78, window, NULL, g_instance, NULL);

    create_control(window, L"STATIC",
        L"48 kHz  |  Stereo  |  4 ms packets  |  24-bit PCM  |  RTP-style UDP LAN",
        SS_LEFT, 30, 650, 530, 20, 0);
    create_control(window, L"BUTTON", L"Minimize to tray", BS_PUSHBUTTON,
                   570, 644, 140, 30, IDC_HIDE);

    update_volume_labels();
}

static void update_volume_from_slider(HWND slider)
{
    LONG value = (LONG)SendMessageW(slider, TBM_GETPOS, 0, 0);
    if (slider == g_system_slider) {
        InterlockedExchange(&g_system_volume, value);
    } else if (slider == g_mic_slider) {
        InterlockedExchange(&g_mic_volume, value);
    }
    update_volume_labels();
    maksoft_audio_set_volumes((int)InterlockedCompareExchange(&g_system_volume, 0, 0),
                              (int)InterlockedCompareExchange(&g_mic_volume, 0, 0));
}

static LRESULT CALLBACK wave_proc(HWND window, UINT message,
                                  WPARAM wparam, LPARAM lparam)
{
    (void)wparam;
    (void)lparam;

    if (message == WM_PAINT) {
        PAINTSTRUCT paint;
        RECT rect;
        HDC dc = BeginPaint(window, &paint);
        GetClientRect(window, &rect);
        FillRect(dc, &rect, g_control_background ? g_control_background : (HBRUSH)(COLOR_WINDOW + 1));

        {
            int width = rect.right - rect.left;
            int height = rect.bottom - rect.top;
            int center = height / 2;
            LONG level = InterlockedCompareExchange(&g_wave_level, 0, 0);
            int amplitude = 2 + (int)(level * (height * 0.36) / 1000.0);
            static LONG phase = 0;
            HPEN grid_pen = CreatePen(PS_SOLID, 1, RGB(34, 55, 70));
            HPEN wave_pen = CreatePen(PS_SOLID, 2, RGB(35, 210, 232));
            HGDIOBJ old_pen = SelectObject(dc, grid_pen);

            MoveToEx(dc, 0, center, NULL);
            LineTo(dc, width, center);
            SelectObject(dc, wave_pen);

            for (int x = 0; x < width; ++x) {
                double envelope = 0.45 + 0.55 * sin((double)x * 0.018 + 0.7);
                double value = sin(((double)x + phase) * 0.055) *
                               sin(((double)x + phase) * 0.012) *
                               amplitude * envelope;
                int y = center + (int)value;
                if (x == 0)
                    MoveToEx(dc, x, y, NULL);
                else
                    LineTo(dc, x, y);
            }

            SelectObject(dc, old_pen);
            DeleteObject(grid_pen);
            DeleteObject(wave_pen);
            phase = (phase + 3) % 100000;
        }

        EndPaint(window, &paint);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static void connect_to_peer_from_edit(void)
{
    wchar_t wide_ip[64];
    char ip[64];

    GetWindowTextW(g_peer_edit, wide_ip, ARRAYSIZE(wide_ip));
    if (WideCharToMultiByte(CP_UTF8, 0, wide_ip, -1, ip, sizeof(ip), NULL, NULL) == 0 ||
        !set_peer_ip(ip)) {
        MessageBoxW(g_window, L"Enter a valid IPv4 address, for example 192.168.0.111.",
                    APP_TITLE, MB_OK | MB_ICONWARNING);
        return;
    }

    start_audio_engine();
}

static void minimize_to_tray(void)
{
    /*
     * The UI animation, meter decay and diagnostics timer do no useful work
     * while the main window is hidden in the notification area.
     */
    KillTimer(g_window, TIMER_UI);
    add_tray_icon();
    ShowWindow(g_window, SW_HIDE);
}

static void check_audio_workers(void)
{
    static DWORD last_refresh = 0;
    DWORD now = GetTickCount();
    MakSoftAudioStats stats;

    if (now - last_refresh < 400)
        return;
    last_refresh = now;

    maksoft_audio_get_stats(&stats);
    InterlockedExchange(&g_wave_level, stats.wave_level);

    if (stats.failed) {
        if (stats.error[0]) {
            wchar_t message[200];
            MultiByteToWideChar(CP_UTF8, 0, stats.error, -1, message, ARRAYSIZE(message));
            set_status(message);
        } else {
            set_status(L"Audio engine reported an error. Review the Windows audio device and firewall.");
        }
        if (InterlockedCompareExchange(&g_engine_started, 1, 1) == 1) {
            maksoft_audio_stop();
            InterlockedExchange(&g_engine_running, 0);
            InterlockedExchange(&g_engine_started, 0);
        }
    }

    if (g_diag_status) {
        wchar_t diagnostics[256];
        swprintf_s(diagnostics, ARRAYSIZE(diagnostics),
            L"SYS J%.1f/B%.0f L%llu D%llu R%llu   |   MIC J%.1f/B%.0f L%llu D%llu R%llu",
            stats.system_jitter_ms, stats.system_buffer_ms,
            (unsigned long long)stats.system_lost_packets,
            (unsigned long long)stats.system_late_packets,
            (unsigned long long)stats.system_reordered_packets,
            stats.microphone_jitter_ms, stats.microphone_buffer_ms,
            (unsigned long long)stats.microphone_lost_packets,
            (unsigned long long)stats.microphone_late_packets,
            (unsigned long long)stats.microphone_reordered_packets);
        SetWindowTextW(g_diag_status, diagnostics);
    }
}

static LRESULT CALLBACK main_proc(HWND window, UINT message,
                                  WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case WM_CREATE:
        create_ui(window);
        g_discovery_thread = CreateThread(NULL, 0, discovery_thread, NULL, 0, NULL);
        return 0;

    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case IDC_CONNECT:
            connect_to_peer_from_edit();
            return 0;

        case IDC_RESCAN:
            broadcast_probe();
            set_status(L"Searching for another MakSoft PC...");
            return 0;

        case IDC_PRESET_RECEIVE:
            set_switches(FALSE, FALSE, TRUE, FALSE);
            return 0;

        case IDC_PRESET_SEND:
            set_switches(TRUE, FALSE, FALSE, FALSE);
            return 0;

        case IDC_PRESET_FULL:
            set_switches(TRUE, TRUE, TRUE, TRUE);
            return 0;

        case IDC_SEND_SYSTEM:
        case IDC_SEND_MIC:
        case IDC_RECV_SYSTEM:
        case IDC_RECV_MIC:
            apply_audio_switches();
            return 0;

        case IDC_AUTOCONNECT:
            if (SendMessageW(GetDlgItem(window, IDC_AUTOCONNECT), BM_GETCHECK, 0, 0) == BST_CHECKED &&
                g_peer_available &&
                InterlockedCompareExchange(&g_engine_started, 1, 1) == 0)
                start_audio_engine();
            return 0;

        case IDC_STARTUP: {
            BOOL enable = (SendMessageW(GetDlgItem(window, IDC_STARTUP), BM_GETCHECK, 0, 0) == BST_CHECKED);
            if (!set_startup_enabled(enable)) {
                MessageBoxW(window, L"Could not update the Windows startup setting.",
                            APP_TITLE, MB_OK | MB_ICONWARNING);
                SendMessageW(GetDlgItem(window, IDC_STARTUP), BM_SETCHECK,
                             enable ? BST_UNCHECKED : BST_CHECKED, 0);
            }
            return 0;
        }

        case IDC_HIDE:
            minimize_to_tray();
            return 0;

        case ID_TRAY_SHOW:
            show_from_tray();
            return 0;

        case ID_TRAY_EXIT:
            g_quitting = TRUE;
            DestroyWindow(window);
            return 0;
        }
        break;

    case WM_HSCROLL:
        if ((HWND)lparam == g_system_slider || (HWND)lparam == g_mic_slider) {
            update_volume_from_slider((HWND)lparam);
            return 0;
        }
        break;

    case WM_APP_PEER_FOUND: {
        char peer[64];
        if (get_peer_copy(peer, sizeof(peer))) {
            wchar_t wide_ip[64];
            MultiByteToWideChar(CP_UTF8, 0, peer, -1, wide_ip, ARRAYSIZE(wide_ip));
            SetWindowTextW(g_peer_edit, wide_ip);
            set_status_peer(peer, L"Peer discovered:");
            if (SendMessageW(GetDlgItem(window, IDC_AUTOCONNECT), BM_GETCHECK, 0, 0) == BST_CHECKED &&
                InterlockedCompareExchange(&g_engine_started, 1, 1) == 0)
                start_audio_engine();
        }
        return 0;
    }

    case WM_APP_TRAY:
        if (lparam == WM_LBUTTONDBLCLK)
            show_from_tray();
        else if (lparam == WM_RBUTTONUP)
            show_tray_menu();
        return 0;

    case WM_TIMER:
        if (wparam == TIMER_UI) {
            LONG level;

            /* Ignore any timer message already queued before the window was hidden. */
            if (!IsWindowVisible(window))
                return 0;

            if (g_wave_window)
                InvalidateRect(g_wave_window, NULL, FALSE);

            level = InterlockedCompareExchange(&g_wave_level, 0, 0);
            if (level > 28)
                InterlockedExchange(&g_wave_level, level - 28);
            else
                InterlockedExchange(&g_wave_level, 0);

            check_audio_workers();
        }
        return 0;

    case WM_SIZE:
        if (wparam == SIZE_MINIMIZED)
            minimize_to_tray();
        return 0;

    case WM_CLOSE:
        if (!g_quitting) {
            minimize_to_tray();
            return 0;
        }
        DestroyWindow(window);
        return 0;

    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORBTN: {
        HDC dc = (HDC)wparam;
        SetTextColor(dc, RGB(225, 237, 245));
        SetBkColor(dc, RGB(17, 29, 40));
        return (LRESULT)(g_background ? g_background : GetStockObject(BLACK_BRUSH));
    }

    case WM_ERASEBKGND: {
        RECT rect;
        GetClientRect(window, &rect);
        FillRect((HDC)wparam, &rect, g_background);
        return 1;
    }

    case WM_DESTROY:
        KillTimer(window, TIMER_UI);
        stop_audio_engine();
        InterlockedExchange(&g_app_running, 0);

        if (g_discovery_thread) {
            WaitForSingleObject(g_discovery_thread, 3000);
            CloseHandle(g_discovery_thread);
            g_discovery_thread = NULL;
        }

        remove_tray_icon();
        WSACleanup();
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(window, message, wparam, lparam);
}

static BOOL register_window_classes(void)
{
    WNDCLASSEXW main_class;
    WNDCLASSEXW wave_class;

    ZeroMemory(&main_class, sizeof(main_class));
    main_class.cbSize = sizeof(main_class);
    main_class.style = CS_HREDRAW | CS_VREDRAW;
    main_class.lpfnWndProc = main_proc;
    main_class.hInstance = g_instance;
    main_class.hCursor = LoadCursorW(NULL, IDC_ARROW);
    main_class.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    main_class.hbrBackground = g_background;
    main_class.lpszClassName = L"MakSoftAudioLANWindow";
    if (!RegisterClassExW(&main_class))
        return FALSE;

    ZeroMemory(&wave_class, sizeof(wave_class));
    wave_class.cbSize = sizeof(wave_class);
    wave_class.style = CS_HREDRAW | CS_VREDRAW;
    wave_class.lpfnWndProc = wave_proc;
    wave_class.hInstance = g_instance;
    wave_class.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wave_class.hbrBackground = g_control_background;
    wave_class.lpszClassName = L"MakSoftWave";
    return RegisterClassExW(&wave_class) != 0;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous,
                    PWSTR command_line, int show_command)
{
    WSADATA winsock_data;
    INITCOMMONCONTROLSEX controls;
    MSG message;
    BOOL start_in_tray = FALSE;

    (void)previous;
    g_instance = instance;

    InitializeCriticalSection(&g_peer_lock);
    queue_init(&g_queues[0]);
    queue_init(&g_queues[1]);

    g_background = CreateSolidBrush(RGB(17, 29, 40));
    g_control_background = CreateSolidBrush(RGB(9, 19, 28));
    g_font = CreateFontW(18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                         DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                         CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    g_font_bold = CreateFontW(24, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI Semibold");
    g_diag_font = CreateFontW(14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_STANDARD_CLASSES | ICC_BAR_CLASSES;
    InitCommonControlsEx(&controls);

    if (WSAStartup(MAKEWORD(2, 2), &winsock_data) != 0) {
        MessageBoxW(NULL, L"Could not start Windows networking.", APP_TITLE, MB_OK | MB_ICONERROR);
        queue_destroy(&g_queues[0]);
        queue_destroy(&g_queues[1]);
        DeleteCriticalSection(&g_peer_lock);
        return 1;
    }

    if (!register_window_classes()) {
        MessageBoxW(NULL, L"Could not register the MakSoft window classes.", APP_TITLE, MB_OK | MB_ICONERROR);
        WSACleanup();
        queue_destroy(&g_queues[0]);
        queue_destroy(&g_queues[1]);
        DeleteCriticalSection(&g_peer_lock);
        return 1;
    }

    if (command_line && wcsstr(command_line, L"/tray"))
        start_in_tray = TRUE;

    g_window = CreateWindowExW(0, L"MakSoftAudioLANWindow", APP_TITLE,
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 780, 760,
        NULL, NULL, instance, NULL);
    if (!g_window) {
        WSACleanup();
        queue_destroy(&g_queues[0]);
        queue_destroy(&g_queues[1]);
        DeleteCriticalSection(&g_peer_lock);
        return 1;
    }

    if (g_font_bold) {
        HWND heading = FindWindowExW(g_window, NULL, L"STATIC", L"MAKSOFT AUDIO LAN");
        if (heading)
            SendMessageW(heading, WM_SETFONT, (WPARAM)g_font_bold, TRUE);
    }

    if (start_in_tray)
        minimize_to_tray();
    else {
        ShowWindow(g_window, show_command);
        SetTimer(g_window, TIMER_UI, 250, NULL);
        UpdateWindow(g_window);
    }

    while (GetMessageW(&message, NULL, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    if (g_font) DeleteObject(g_font);
    if (g_font_bold) DeleteObject(g_font_bold);
    if (g_diag_font) DeleteObject(g_diag_font);
    if (g_background) DeleteObject(g_background);
    if (g_control_background) DeleteObject(g_control_background);
    queue_destroy(&g_queues[0]);
    queue_destroy(&g_queues[1]);
    DeleteCriticalSection(&g_peer_lock);
    return (int)message.wParam;
}
