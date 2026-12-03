#define WIN32_LEAN_AND_MEAN
#define COBJMACROS

/* Winsock must be included before windows.h. */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

/* Define the MMDevice/WASAPI GUID constants in this C translation unit. */
#include <mmdeviceapi.h>
#include <audioclient.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Explicit COM GUID storage definitions for the MSVC C build.
 * The SDK headers declare these symbols, but do not emit their storage
 * for this C translation unit.
 */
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

#define PORT_SYSTEM 39000
#define PORT_MIC    39001
#define RATE        48000
#define CHANNELS    2
#define FRAMES      480
#define SAMPLES     (FRAMES * CHANNELS)
#define MAGIC       0x4D53414C
#define PACKET_BYTES (sizeof(PacketHeader) + SAMPLES * sizeof(float))

static volatile LONG g_running = 1;

typedef struct {
    uint32_t magic;
    uint32_t sequence;
    uint16_t frames;
    uint16_t channels;
    uint32_t sample_rate;
    uint16_t stream;
    uint16_t reserved;
} PacketHeader;

typedef struct {
    char peer[64];
} AppConfig;

static BOOL is_running(void)
{
    return InterlockedCompareExchange(&g_running, 1, 1) == 1;
}

static BOOL WINAPI console_handler(DWORD type)
{
    switch (type) {
    case CTRL_C_EVENT:
    case CTRL_BREAK_EVENT:
    case CTRL_CLOSE_EVENT:
    case CTRL_SHUTDOWN_EVENT:
        InterlockedExchange(&g_running, 0);
        return TRUE;
    default:
        return FALSE;
    }
}

static void log_hr(const char *where, HRESULT hr)
{
    fprintf(stderr, "[%s] HRESULT 0x%08lx\n", where, (unsigned long)hr);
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

/* One capture thread per source: system loopback and physical microphone. */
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
    SOCKET socket_handle = INVALID_SOCKET;
    struct sockaddr_in destination;
    char peer_ip[64] = "127.0.0.1";
    DWORD peer_length = GetEnvironmentVariableA(
        "MAKSOFT_PEER_IP", peer_ip, (DWORD)sizeof(peer_ip));

    if (peer_length == 0 || peer_length >= sizeof(peer_ip)) {
        fprintf(stderr, "[capture] MAKSOFT_PEER_IP is not set correctly\n");
        return 1;
    }

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr)) {
        log_hr("CoInitializeEx capture", hr);
        return 1;
    }
    com_initialized = TRUE;

    hr = get_default_device(stream == 1 ? eRender : eCapture,
                            stream == 1 ? eConsole : eCommunications, &device);
    if (FAILED(hr)) {
        log_hr("GetDefaultAudioEndpoint capture", hr);
        goto cleanup;
    }

    hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL,
                            NULL, (void **)&client);
    if (FAILED(hr)) {
        log_hr("Activate capture IAudioClient", hr);
        goto cleanup;
    }

    make_float_format(&format);
    event_handle = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!event_handle) {
        fprintf(stderr, "[capture] CreateEvent failed: %lu\n", GetLastError());
        goto cleanup;
    }

    {
        DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                      AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                      AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        if (stream == 1)
            flags |= AUDCLNT_STREAMFLAGS_LOOPBACK;

        hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, flags,
                                     0, 0, &format, NULL);
    }
    if (FAILED(hr)) {
        log_hr(stream == 1 ? "Initialize loopback" : "Initialize microphone", hr);
        goto cleanup;
    }

    hr = IAudioClient_SetEventHandle(client, event_handle);
    if (FAILED(hr)) {
        log_hr("SetEventHandle capture", hr);
        goto cleanup;
    }

    hr = IAudioClient_GetService(client, &IID_IAudioCaptureClient,
                                 (void **)&capture);
    if (FAILED(hr)) {
        log_hr("GetService capture", hr);
        goto cleanup;
    }

    socket_handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (socket_handle == INVALID_SOCKET) {
        fprintf(stderr, "[capture] socket failed: %d\n", WSAGetLastError());
        goto cleanup;
    }

    ZeroMemory(&destination, sizeof(destination));
    destination.sin_family = AF_INET;
    destination.sin_port = htons(stream == 1 ? PORT_SYSTEM : PORT_MIC);
    if (InetPtonA(AF_INET, peer_ip, &destination.sin_addr) != 1) {
        fprintf(stderr, "[capture] Invalid peer IPv4 address: %s\n", peer_ip);
        goto cleanup;
    }

    hr = IAudioClient_Start(client);
    if (FAILED(hr)) {
        log_hr("Start capture", hr);
        goto cleanup;
    }

    printf("[%s] sending to %s:%d\n",
           stream == 1 ? "SYSTEM" : "MIC",
           peer_ip, stream == 1 ? PORT_SYSTEM : PORT_MIC);

    {
        uint32_t sequence = 0;
        float samples[SAMPLES];
        size_t used = 0;

        while (is_running()) {
            DWORD wait_result = WaitForSingleObject(event_handle, 100);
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
                if (FAILED(hr)) {
                    log_hr("Capture GetBuffer", hr);
                    goto cleanup;
                }

                if (frames == 0) {
                    IAudioCaptureClient_ReleaseBuffer(capture, 0);
                    break;
                }

                for (UINT32 index = 0; index < frames; ++index) {
                    float left = 0.0f;
                    float right = 0.0f;
                    if (!(buffer_flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
                        const float *input = (const float *)data + index * CHANNELS;
                        left = input[0];
                        right = input[1];
                    }

                    samples[used++] = left;
                    samples[used++] = right;

                    if (used == SAMPLES) {
                        unsigned char packet[PACKET_BYTES];
                        PacketHeader header = {
                            MAGIC, sequence++, FRAMES, CHANNELS, RATE,
                            (uint16_t)stream, 0
                        };
                        memcpy(packet, &header, sizeof(header));
                        memcpy(packet + sizeof(header), samples, sizeof(samples));

                        (void)sendto(socket_handle, (const char *)packet,
                                     (int)sizeof(packet), 0,
                                     (const struct sockaddr *)&destination,
                                     sizeof(destination));
                        used = 0;
                    }
                }

                hr = IAudioCaptureClient_ReleaseBuffer(capture, frames);
                if (FAILED(hr)) {
                    log_hr("Capture ReleaseBuffer", hr);
                    goto cleanup;
                }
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
    if (com_initialized)
        CoUninitialize();
    return 0;
}

/* One receive/playback thread per incoming stream. Windows mixes shared-mode clients. */
static DWORD WINAPI playback_thread(LPVOID argument)
{
    int stream = (int)(INT_PTR)argument;
    HRESULT hr;
    BOOL com_initialized = FALSE;
    SOCKET socket_handle = INVALID_SOCKET;
    struct sockaddr_in local_address, sender;
    int sender_length;
    IMMDevice *device = NULL;
    IAudioClient *client = NULL;
    IAudioRenderClient *render = NULL;
    WAVEFORMATEX format;
    unsigned char packet[PACKET_BYTES];
    int receive_timeout_ms = 250;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr)) {
        log_hr("CoInitializeEx playback", hr);
        return 1;
    }
    com_initialized = TRUE;

    socket_handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (socket_handle == INVALID_SOCKET) {
        fprintf(stderr, "[playback] socket failed: %d\n", WSAGetLastError());
        goto cleanup;
    }

    setsockopt(socket_handle, SOL_SOCKET, SO_RCVTIMEO,
               (const char *)&receive_timeout_ms, sizeof(receive_timeout_ms));

    ZeroMemory(&local_address, sizeof(local_address));
    local_address.sin_family = AF_INET;
    local_address.sin_port = htons(stream == 1 ? PORT_SYSTEM : PORT_MIC);
    local_address.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(socket_handle, (const struct sockaddr *)&local_address,
             sizeof(local_address)) == SOCKET_ERROR) {
        fprintf(stderr, "[playback] bind port %d failed: %d\n",
                stream == 1 ? PORT_SYSTEM : PORT_MIC, WSAGetLastError());
        goto cleanup;
    }

    /*
       Incoming audio uses the Default Communications Playback endpoint.
       For echo-free operation, make it different from the Default Playback
       endpoint used by the system-audio loopback capture.
    */
    hr = get_default_device(eRender, eCommunications, &device);
    if (FAILED(hr)) {
        log_hr("GetDefaultAudioEndpoint playback", hr);
        goto cleanup;
    }

    hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL,
                            NULL, (void **)&client);
    if (FAILED(hr)) {
        log_hr("Activate playback IAudioClient", hr);
        goto cleanup;
    }

    make_float_format(&format);
    hr = IAudioClient_Initialize(
        client, AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
        AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
        2000000, 0, &format, NULL);
    if (FAILED(hr)) {
        log_hr("Initialize playback", hr);
        goto cleanup;
    }

    hr = IAudioClient_GetService(client, &IID_IAudioRenderClient,
                                 (void **)&render);
    if (FAILED(hr)) {
        log_hr("GetService render", hr);
        goto cleanup;
    }

    hr = IAudioClient_Start(client);
    if (FAILED(hr)) {
        log_hr("Start playback", hr);
        goto cleanup;
    }

    printf("[%s] listening on UDP %d -> Default Communications Playback\n",
           stream == 1 ? "REMOTE SYSTEM" : "REMOTE MIC",
           stream == 1 ? PORT_SYSTEM : PORT_MIC);

    while (is_running()) {
        int received;
        sender_length = sizeof(sender);
        received = recvfrom(socket_handle, (char *)packet, sizeof(packet), 0,
                            (struct sockaddr *)&sender, &sender_length);
        if (received == SOCKET_ERROR) {
            int socket_error = WSAGetLastError();
            if (!is_running())
                break;
            if (socket_error == WSAETIMEDOUT || socket_error == WSAEWOULDBLOCK)
                continue;
            fprintf(stderr, "[playback] recvfrom failed: %d\n", socket_error);
            continue;
        }

        if (received != (int)PACKET_BYTES)
            continue;

        {
            PacketHeader header;
            UINT32 padding = 0;
            UINT32 capacity = 0;
            BYTE *output = NULL;

            memcpy(&header, packet, sizeof(header));
            if (header.magic != MAGIC || header.stream != stream ||
                header.channels != CHANNELS || header.sample_rate != RATE ||
                header.frames != FRAMES)
                continue;

            hr = IAudioClient_GetCurrentPadding(client, &padding);
            if (FAILED(hr))
                continue;
            hr = IAudioClient_GetBufferSize(client, &capacity);
            if (FAILED(hr) || capacity <= padding ||
                header.frames > capacity - padding)
                continue;

            hr = IAudioRenderClient_GetBuffer(render, header.frames, &output);
            if (FAILED(hr))
                continue;

            memcpy(output, packet + sizeof(PacketHeader), SAMPLES * sizeof(float));
            hr = IAudioRenderClient_ReleaseBuffer(render, header.frames, 0);
            if (FAILED(hr))
                continue;
        }
    }

cleanup:
    if (client)
        IAudioClient_Stop(client);
    if (socket_handle != INVALID_SOCKET)
        closesocket(socket_handle);
    if (render)
        IAudioRenderClient_Release(render);
    if (client)
        IAudioClient_Release(client);
    if (device)
        IMMDevice_Release(device);
    if (com_initialized)
        CoUninitialize();
    return 0;
}

int main(int argc, char **argv)
{
    WSADATA winsock_data;
    HANDLE threads[4] = { 0 };
    DWORD created = 0;
    DWORD wait_result;
    int result = 0;
    const char *peer_ip = argc > 1 ? argv[1] : NULL;

    printf("MakSoft Audio LAN v0.2 - Full Duplex\n");
    printf("System audio + microphone, both directions, 48 kHz stereo float PCM\n");
    printf("Press Ctrl+C to stop.\n\n");

    if (!peer_ip || argc != 2) {
        printf("Usage: MakSoftAudioLAN.exe <peer-ipv4>\n");
        printf("Example: MakSoftAudioLAN.exe 192.168.1.20\n");
        return 2;
    }

    if (WSAStartup(MAKEWORD(2, 2), &winsock_data) != 0) {
        fprintf(stderr, "WSAStartup failed\n");
        return 1;
    }

    if (!SetEnvironmentVariableA("MAKSOFT_PEER_IP", peer_ip)) {
        fprintf(stderr, "Could not configure peer address.\n");
        WSACleanup();
        return 1;
    }

    SetConsoleCtrlHandler(console_handler, TRUE);

    threads[created] = CreateThread(NULL, 0, capture_thread,
                                    (LPVOID)(INT_PTR)1, 0, NULL);
    if (threads[created]) ++created; else goto thread_error;

    threads[created] = CreateThread(NULL, 0, capture_thread,
                                    (LPVOID)(INT_PTR)2, 0, NULL);
    if (threads[created]) ++created; else goto thread_error;

    threads[created] = CreateThread(NULL, 0, playback_thread,
                                    (LPVOID)(INT_PTR)1, 0, NULL);
    if (threads[created]) ++created; else goto thread_error;

    threads[created] = CreateThread(NULL, 0, playback_thread,
                                    (LPVOID)(INT_PTR)2, 0, NULL);
    if (threads[created]) ++created; else goto thread_error;

    while (is_running()) {
        wait_result = WaitForMultipleObjects(created, threads, FALSE, 200);
        if (wait_result >= WAIT_OBJECT_0 &&
            wait_result < WAIT_OBJECT_0 + created) {
            fprintf(stderr, "A worker stopped unexpectedly. Shutting down.\n");
            result = 1;
            InterlockedExchange(&g_running, 0);
            break;
        }
        if (wait_result == WAIT_FAILED) {
            fprintf(stderr, "WaitForMultipleObjects failed: %lu\n", GetLastError());
            result = 1;
            InterlockedExchange(&g_running, 0);
            break;
        }
    }
    goto shutdown;

thread_error:
    fprintf(stderr, "Could not create worker thread: %lu\n", GetLastError());
    result = 1;
    InterlockedExchange(&g_running, 0);

shutdown:
    InterlockedExchange(&g_running, 0);
    if (created > 0)
        WaitForMultipleObjects(created, threads, TRUE, INFINITE);

    for (DWORD index = 0; index < created; ++index) {
        if (threads[index])
            CloseHandle(threads[index]);
    }

    SetConsoleCtrlHandler(console_handler, FALSE);
    WSACleanup();
    printf("\nMakSoft Audio LAN stopped.\n");
    return result;
}
