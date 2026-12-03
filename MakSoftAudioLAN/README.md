# MakSoft Audio LAN

**Version:** 0.2.0  
**Platform:** Windows 10/11 x64  
**Implementation:** Native C11, WASAPI, UDP

MakSoft Audio LAN is an early full-duplex LAN audio proof of concept. Run the same executable on both Windows PCs. Each instance captures its local system playback and microphone, sends both streams to the peer, and plays the peer's streams locally.

## Current streams

| Stream | Local capture | UDP port |
|---|---|---:|
| System audio | Default Playback endpoint using WASAPI loopback | 39000 |
| Microphone | Default Communications Recording endpoint | 39001 |

Audio format: 48 kHz, stereo, 32-bit float PCM, 10 ms packets.

## Download the Windows executable

This repository uses a dedicated GitHub Actions workflow:

1. Open the repository's **Actions** tab.
2. Select **Build MakSoft Audio LAN (Windows x64)**.
3. Open the latest successful run.
4. Under **Artifacts**, download **MakSoftAudioLAN-windows-x64**.
5. Extract the ZIP to a folder on each Windows PC.

The workflow builds only when files under `MakSoftAudioLAN/` change on the `feature/maksoft-audio-lan` branch, or when manually started with **Run workflow**. It does not modify the existing website/Pages workflows.

## Build locally (optional)

Requirements: Visual Studio 2022 or Visual Studio Build Tools with the C++ desktop workload, plus CMake.

From the repository root in an x64 Developer PowerShell:

```powershell
cmake -S MakSoftAudioLAN -B build -A x64
cmake --build build --config Release
```

Output:

```text
build/Release/MakSoftAudioLAN.exe
```

## Configure both PCs

1. Connect both PCs to the same trusted LAN. Wired Ethernet is recommended.
2. On each PC, run `ipconfig` and note the IPv4 address of the LAN adapter.
3. Allow inbound UDP on ports **39000** and **39001** in Windows Defender Firewall on the **Private** network profile on both PCs.
4. Select the intended microphone as the Windows **Default Communications Recording Device**.
5. Select the intended incoming-audio output as the Windows **Default Communications Playback Device**.
6. Run the executable on both PCs, passing the other PC's IPv4 address.

Example if PC A is `192.168.1.20` and PC B is `192.168.1.30`:

PC A:

```powershell
.\MakSoftAudioLAN.exe 192.168.1.30
```

PC B:

```powershell
.\MakSoftAudioLAN.exe 192.168.1.20
```

Press **Ctrl+C** to stop the program. Do not port-forward these UDP ports to the internet.

## Important: prevent digital audio feedback

System loopback captures everything played through the Windows **Default Playback** endpoint. Received audio is played through the **Default Communications Playback** endpoint.

For echo-free operation, configure these roles to use different endpoints on each PC. If both roles point to the same physical or virtual endpoint, received audio can be captured again by loopback and sent back to the other PC. Use headphones as well to avoid acoustic feedback from speakers into the microphone.

The microphone may already be included in the system playback mix when microphone monitoring is enabled, which can make it audible twice at the remote PC.

## Current limitations

This is a first native build target, not a production-ready replacement for NDI. The source has not yet been compiled or runtime-tested on Windows in this environment.

- Console application only. There is no GUI, independent volume/mute control, audio meter, or device picker yet.
- No automatic peer discovery. Enter the peer's IPv4 address on each PC.
- Direct UDP receive-to-render is used; there is no proper jitter buffer, packet reordering, loss concealment, or clock-drift correction. Network jitter or packet loss can cause crackles, gaps, or dropped audio.
- Each 10 ms float PCM datagram is larger than a typical Ethernet MTU and may be IP-fragmented.
- No encryption or authentication. Use only on a trusted private LAN.
- No acoustic echo cancellation (AEC).
- WASAPI requests shared-mode format conversion. Actual audio-driver compatibility must be verified on both target PCs.

Test at low volume first. Stop both instances before changing Windows audio devices.
