#define WIN32_LEAN_AND_MEAN
#define COBJMACROS

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <mmdeviceapi.h>
#include <audioclient.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define APP_TITLE L"MakSoft Audio LAN"
#define APP_VERSION L"0.3.0"
#define PORT_SYSTEM 39000
#define PORT_MIC 39001
#define PORT_DISCOVERY 39002
#define RATE 48000
#define CHANNELS 2
#define FRAMES 480
#define SAMPLES (FRAMES * CHANNELS)
#define MAGIC 0x4D53414C
#define PACKET_BYTES (sizeof(PacketHeader) + SAMPLES * sizeof(float))
#define WM_APP_PEER_FOUND (WM_APP + 10)
#define WM_APP_TRAY (WM_APP + 11)
#define WM_APP_RESCAN (WM_APP + 12)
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
    uint16_t reserved;
} PacketHeader;

static HINSTANCE g_instance;
static HWND g_window;
static HWND g_wave_window;
static HWND g_status;
static HWND g_peer_edit;
static HFONT g_font;
static HFONT g_font_bold;
static HBRUSH g_background;
static HBRUSH g_control_background;
static NOTIFYICONDATAW g_tray;
static BOOL g_tray_added = FALSE;
static BOOL g_quitting = FALSE;

static volatile LONG g_app_running = 1;
static volatile LONG g_engine_running = 0;
static volatile LONG g_engine_started = 0;
static volatile LONG g_wave_level = 0;
static HANDLE g_discovery_thread;
static HANDLE g_audio_threads[4];
static DWORD g_audio_thread_count;
static SOCKET g_discovery_socket = INVALID_SOCKET;

static CRITICAL_SECTION g_peer_lock;
static char g_peer_ip[64] = "";
static BOOL g_peer_available = FALSE;

static LONG g_send_system = 1;
static LONG g_send_mic = 1;
static LONG g_recv_system = 1;
static LONG g_recv_mic = 1;

static const wchar_t *g_startup_value_name = L"MakSoftAudioLAN";

static BOOL app_running(void)
{
    return InterlockedCompareExchange(&g_app_running, 1, 1) == 1;
}
static BOOL engine_running(void)
{
    return app_running() && InterlockedCompareExchange(&g_engine_running, 1, 1) == 1;
}
static BOOL flag_value(LONG *flag)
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
    MultiByteToWideChar(CP_UTF8, 0, peer, -1, wide_ip, (int)(sizeof(wide_ip) / sizeof(wide_ip[0])));
    wsprintfW(message, L"%s %s", prefix, wide_ip);
    set_status(message);
}

static BOOL get_peer_copy(char *buffer, size_t capacity)
{
    BOOL valid;
    EnterCriticalSection(&g_peer_lock);
    valid = g_peer_available && g_peer_ip[0] != '\0';
    if (valid) {
        strncpy_s(buffer, capacity, g_peer_ip, _TRUNCATE);
    } else if (capacity > 0) {
        buffer[0] = '\0';
    }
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

static void set_wave_from_samples(const float *samples, size_t count)
{
    double sum = 0.0;
    size_t index;
    LONG level;
    if (!samples || count == 0)
        return;
    for (index = 0; index < count; ++index) {
        double value = samples[index];
        sum += value * value;
    }
    level = (LONG)(sqrt(sum / (double)count) * 2600.0);
    if (level > 1000) level = 1000;
    if (level < 0) level = 0;
    InterlockedExchange(&g_wave_level, level);
}

/* Each capture worker exists only while its matching Send switch is enabled. */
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
    char peer_ip[64];

    if (!get_peer_copy(peer_ip, sizeof(peer_ip)))
        return 1;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr))
        return 1;
    com_initialized = TRUE;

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
        float samples[SAMPLES];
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

                    samples[used++] = left;
                    samples[used++] = right;

                    if (used == SAMPLES) {
                        unsigned char packet[PACKET_BYTES];
                        PacketHeader header = {
                            MAGIC, sequence++, FRAMES, CHANNELS, RATE,
                            (uint16_t)stream, 0
                        };
                        set_wave_from_samples(samples, SAMPLES);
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
    if (com_initialized)
        CoUninitialize();
    return 0;
}

/* Incoming audio is played through the Windows Default Playback device. */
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
    int receive_timeout_ms = 100;
    char peer_ip[64];
    struct in_addr expected_peer;

    if (!get_peer_copy(peer_ip, sizeof(peer_ip)) ||
        InetPtonA(AF_INET, peer_ip, &expected_peer) != 1)
        return 1;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr))
        return 1;
    com_initialized = TRUE;

    socket_handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (socket_handle == INVALID_SOCKET)
        goto cleanup;

    setsockopt(socket_handle, SOL_SOCKET, SO_RCVTIMEO,
               (const char *)&receive_timeout_ms, sizeof(receive_timeout_ms));

    ZeroMemory(&local_address, sizeof(local_address));
    local_address.sin_family = AF_INET;
    local_address.sin_port = htons(stream == 1 ? PORT_SYSTEM : PORT_MIC);
    local_address.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(socket_handle, (const struct sockaddr *)&local_address,
             sizeof(local_address)) == SOCKET_ERROR)
        goto cleanup;

    /* Use the normal Windows Default Playback endpoint, not Communications. */
    hr = get_default_device(eRender, eConsole, &device);
    if (FAILED(hr))
        goto cleanup;

    hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL,
                            NULL, (void **)&client);
    if (FAILED(hr))
        goto cleanup;

    make_float_format(&format);
    hr = IAudioClient_Initialize(
        client, AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
        AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
        2000000, 0, &format, NULL);
    if (FAILED(hr))
        goto cleanup;

    hr = IAudioClient_GetService(client, &IID_IAudioRenderClient,
                                 (void **)&render);
    if (FAILED(hr))
        goto cleanup;

    hr = IAudioClient_Start(client);
    if (FAILED(hr))
        goto cleanup;

    while (engine_running()) {
        int received;
        sender_length = sizeof(sender);
        received = recvfrom(socket_handle, (char *)packet, sizeof(packet), 0,
                            (struct sockaddr *)&sender, &sender_length);
        if (received == SOCKET_ERROR) {
            int socket_error = WSAGetLastError();
            if (!engine_running())
                break;
            if (socket_error == WSAETIMEDOUT || socket_error == WSAEWOULDBLOCK)
                continue;
            continue;
        }

        if (sender.sin_addr.s_addr != expected_peer.s_addr ||
            received != (int)PACKET_BYTES)
            continue;

        {
            PacketHeader header;
            UINT32 padding = 0, capacity = 0;
            BYTE *output = NULL;
            const float *input_samples;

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

            input_samples = (const float *)(packet + sizeof(PacketHeader));
            memcpy(output, input_samples, SAMPLES * sizeof(float));
            set_wave_from_samples(input_samples, SAMPLES);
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
    struct sockaddr_in broadcast_address;
    BOOL enabled = TRUE;
    const char hello[] = "MAKSOFT_AUDIO_LAN_DISCOVERY_03";

    socket_handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (socket_handle == INVALID_SOCKET)
        return;
    setsockopt(socket_handle, SOL_SOCKET, SO_BROADCAST,
               (const char *)&enabled, sizeof(enabled));

    ZeroMemory(&broadcast_address, sizeof(broadcast_address));
    broadcast_address.sin_family = AF_INET;
    broadcast_address.sin_port = htons(PORT_DISCOVERY);
    broadcast_address.sin_addr.s_addr = INADDR_BROADCAST;

    (void)sendto(socket_handle, hello, (int)sizeof(hello), 0,
                 (const struct sockaddr *)&broadcast_address,
                 sizeof(broadcast_address));
    closesocket(socket_handle);
}

static DWORD WINAPI discovery_thread(LPVOID unused)
{
    BOOL enabled = TRUE;
    struct sockaddr_in local_address;
    char buffer[128];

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

        broadcast_probe();

        FD_ZERO(&read_set);
        FD_SET(g_discovery_socket, &read_set);
        timeout.tv_sec = 1;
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

            if (strcmp(buffer, "MAKSOFT_AUDIO_LAN_DISCOVERY_03") != 0 ||
                is_local_address(sender.sin_addr))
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

static void stop_audio_engine(void)
{
    InterlockedExchange(&g_engine_running, 0);
    if (g_audio_thread_count > 0) {
        WaitForMultipleObjects(g_audio_thread_count, g_audio_threads, TRUE, 3000);
        for (DWORD index = 0; index < g_audio_thread_count; ++index) {
            if (g_audio_threads[index])
                CloseHandle(g_audio_threads[index]);
            g_audio_threads[index] = NULL;
        }
    }
    g_audio_thread_count = 0;
    InterlockedExchange(&g_engine_started, 0);
}

static BOOL start_audio_engine(void)
{
    if (!g_peer_available) {
        set_status(L"No peer found. Waiting for discovery or enter an IP address.");
        return FALSE;
    }

    stop_audio_engine();
    InterlockedExchange(&g_engine_running, 1);

#define START_WORKER(fn, id) do { \
    HANDLE thread_handle = CreateThread(NULL, 0, fn, (LPVOID)(INT_PTR)(id), 0, NULL); \
    if (!thread_handle) { stop_audio_engine(); set_status(L"Could not create an audio worker."); return FALSE; } \
    g_audio_threads[g_audio_thread_count++] = thread_handle; \
} while (0)

    if (flag_value(&g_send_system)) START_WORKER(capture_thread, 1);
    if (flag_value(&g_send_mic)) START_WORKER(capture_thread, 2);
    if (flag_value(&g_recv_system)) START_WORKER(playback_thread, 1);
    if (flag_value(&g_recv_mic)) START_WORKER(playback_thread, 2);

#undef START_WORKER

    InterlockedExchange(&g_engine_started, 1);
    if (g_audio_thread_count == 0)
        set_status(L"Connected to peer; all four audio switches are OFF.");
    else
        set_status_peer(g_peer_ip, L"Connected to");
    return TRUE;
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

static void set_switches(BOOL send_system, BOOL send_mic, BOOL recv_system, BOOL recv_mic)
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
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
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
    LONG status;
    status = RegCreateKeyExW(HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, NULL, 0,
        KEY_SET_VALUE, NULL, &key, NULL);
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

static void create_ui(HWND window)
{
    create_control(window, L"STATIC", L"MAKSOFT AUDIO LAN", SS_LEFT,
                   28, 20, 360, 34, 0);
    create_control(window, L"STATIC", L"LOW-LATENCY AUDIO OVER YOUR LOCAL NETWORK",
                   SS_LEFT, 30, 55, 420, 22, 0);

    create_control(window, L"STATIC", L"PEER PC", SS_LEFT,
                   30, 104, 100, 22, 0);
    g_peer_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        30, 130, 260, 32, window, (HMENU)(INT_PTR)IDC_PEER,
        g_instance, NULL);
    if (g_peer_edit && g_font)
        SendMessageW(g_peer_edit, WM_SETFONT, (WPARAM)g_font, TRUE);

    create_control(window, L"BUTTON", L"Connect", BS_PUSHBUTTON,
                   302, 130, 100, 32, IDC_CONNECT);
    create_control(window, L"BUTTON", L"Rescan", BS_PUSHBUTTON,
                   412, 130, 90, 32, IDC_RESCAN);

    g_status = CreateWindowExW(0, L"STATIC",
        L"Searching for another MakSoft PC on your LAN...",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        30, 174, 650, 24, window, (HMENU)(INT_PTR)IDC_STATUS,
        g_instance, NULL);
    if (g_status && g_font)
        SendMessageW(g_status, WM_SETFONT, (WPARAM)g_font, TRUE);

    create_control(window, L"STATIC", L"TRANSMIT TO PEER", SS_LEFT,
                   30, 222, 280, 24, 0);
    create_control(window, L"STATIC", L"RECEIVE FROM PEER", SS_LEFT,
                   350, 222, 280, 24, 0);

    create_control(window, L"BUTTON", L"System audio", BS_AUTOCHECKBOX | WS_TABSTOP,
                   32, 258, 240, 28, IDC_SEND_SYSTEM);
    create_control(window, L"BUTTON", L"Microphone", BS_AUTOCHECKBOX | WS_TABSTOP,
                   32, 294, 240, 28, IDC_SEND_MIC);
    create_control(window, L"BUTTON", L"System audio", BS_AUTOCHECKBOX | WS_TABSTOP,
                   352, 258, 240, 28, IDC_RECV_SYSTEM);
    create_control(window, L"BUTTON", L"Microphone", BS_AUTOCHECKBOX | WS_TABSTOP,
                   352, 294, 240, 28, IDC_RECV_MIC);

    SendMessageW(GetDlgItem(window, IDC_SEND_SYSTEM), BM_SETCHECK, BST_CHECKED, 0);
    SendMessageW(GetDlgItem(window, IDC_SEND_MIC), BM_SETCHECK, BST_CHECKED, 0);
    SendMessageW(GetDlgItem(window, IDC_RECV_SYSTEM), BM_SETCHECK, BST_CHECKED, 0);
    SendMessageW(GetDlgItem(window, IDC_RECV_MIC), BM_SETCHECK, BST_CHECKED, 0);

    create_control(window, L"STATIC", L"QUICK MODES", SS_LEFT,
                   30, 350, 200, 22, 0);
    create_control(window, L"BUTTON", L"Receive system only", BS_PUSHBUTTON,
                   30, 378, 190, 34, IDC_PRESET_RECEIVE);
    create_control(window, L"BUTTON", L"Send system only", BS_PUSHBUTTON,
                   230, 378, 170, 34, IDC_PRESET_SEND);
    create_control(window, L"BUTTON", L"Full duplex", BS_PUSHBUTTON,
                   410, 378, 130, 34, IDC_PRESET_FULL);

    create_control(window, L"BUTTON", L"Auto-connect when peer is found",
                   BS_AUTOCHECKBOX | WS_TABSTOP,
                   30, 438, 260, 26, IDC_AUTOCONNECT);
    SendMessageW(GetDlgItem(window, IDC_AUTOCONNECT), BM_SETCHECK, BST_CHECKED, 0);

    create_control(window, L"BUTTON", L"Start MakSoft with Windows (opens in tray)",
                   BS_AUTOCHECKBOX | WS_TABSTOP,
                   310, 438, 350, 26, IDC_STARTUP);
    if (is_startup_enabled())
        SendMessageW(GetDlgItem(window, IDC_STARTUP), BM_SETCHECK, BST_CHECKED, 0);

    g_wave_window = CreateWindowExW(0, L"MakSoftWave", L"",
        WS_CHILD | WS_VISIBLE,
        30, 488, 650, 92, window, NULL, g_instance, NULL);
    create_control(window, L"STATIC",
        L"48 kHz  |  Stereo  |  10 ms packets  |  UDP LAN",
        SS_LEFT, 30, 590, 500, 20, 0);

    create_control(window, L"BUTTON", L"Minimize to tray", BS_PUSHBUTTON,
                   570, 586, 110, 30, IDC_HIDE);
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
            int amplitude = 4 + (int)(level * (height * 0.34) / 1000.0);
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
            phase = (phase + 4) % 100000;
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
    add_tray_icon();
    ShowWindow(g_window, SW_HIDE);
}

static void check_audio_workers(void)
{
    if (InterlockedCompareExchange(&g_engine_started, 1, 1) == 0 ||
        g_audio_thread_count == 0)
        return;

    for (DWORD index = 0; index < g_audio_thread_count; ++index) {
        if (g_audio_threads[index] &&
            WaitForSingleObject(g_audio_threads[index], 0) == WAIT_OBJECT_0) {
            stop_audio_engine();
            set_status(L"An audio worker stopped. Check Windows audio devices and UDP firewall rules.");
            break;
        }
    }
}

static LRESULT CALLBACK main_proc(HWND window, UINT message,
                                  WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case WM_CREATE:
        create_ui(window);
        SetTimer(window, TIMER_UI, 45, NULL);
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

    case WM_APP_PEER_FOUND: {
        char peer[64];
        if (get_peer_copy(peer, sizeof(peer))) {
            wchar_t wide_ip[64];
            MultiByteToWideChar(CP_UTF8, 0, peer, -1, wide_ip, ARRAYSIZE(wide_ip));
            SetWindowTextW(g_peer_edit, wide_ip);
            set_status_peer(peer, L"Peer discovered:");
            if (SendMessageW(GetDlgItem(window, IDC_AUTOCONNECT), BM_GETCHECK, 0, 0) == BST_CHECKED &&
                InterlockedCompareExchange(&g_engine_started, 1, 1) == 0) {
                start_audio_engine();
            }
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
            if (g_wave_window)
                InvalidateRect(g_wave_window, NULL, FALSE);
            {
                LONG level = InterlockedCompareExchange(&g_wave_level, 0, 0);
                if (level > 10)
                    InterlockedExchange(&g_wave_level, level - 10);
                else
                    InterlockedExchange(&g_wave_level, 0);
            }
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
            WaitForSingleObject(g_discovery_thread, 1500);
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
    WNDCLASSW unused;
    MSG message;
    BOOL start_in_tray = FALSE;

    (void)previous;
    (void)unused;

    g_instance = instance;
    InitializeCriticalSection(&g_peer_lock);

    g_background = CreateSolidBrush(RGB(17, 29, 40));
    g_control_background = CreateSolidBrush(RGB(9, 19, 28));
    g_font = CreateFontW(18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                         DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                         CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    g_font_bold = CreateFontW(24, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI Semibold");

    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&controls);

    if (WSAStartup(MAKEWORD(2, 2), &winsock_data) != 0) {
        MessageBoxW(NULL, L"Could not start Windows networking.", APP_TITLE, MB_OK | MB_ICONERROR);
        return 1;
    }

    if (!register_window_classes()) {
        MessageBoxW(NULL, L"Could not register the MakSoft window classes.", APP_TITLE, MB_OK | MB_ICONERROR);
        WSACleanup();
        return 1;
    }

    {
        const wchar_t *arg = command_line;
        if (arg && wcsstr(arg, L"/tray"))
            start_in_tray = TRUE;
    }

    g_window = CreateWindowExW(0, L"MakSoftAudioLANWindow", APP_TITLE,
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 740, 690,
        NULL, NULL, instance, NULL);
    if (!g_window) {
        WSACleanup();
        return 1;
    }

    if (g_font_bold) {
        /* Apply heading font after controls are created. */
        HWND heading = FindWindowExW(g_window, NULL, L"STATIC", L"MAKSOFT AUDIO LAN");
        if (heading)
            SendMessageW(heading, WM_SETFONT, (WPARAM)g_font_bold, TRUE);
    }

    if (start_in_tray)
        minimize_to_tray();
    else {
        ShowWindow(g_window, show_command);
        UpdateWindow(g_window);
    }

    while (GetMessageW(&message, NULL, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    if (g_font) DeleteObject(g_font);
    if (g_font_bold) DeleteObject(g_font_bold);
    if (g_background) DeleteObject(g_background);
    if (g_control_background) DeleteObject(g_control_background);
    DeleteCriticalSection(&g_peer_lock);
    return (int)message.wParam;
}
