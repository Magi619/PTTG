# LAN Audio Monitor (MakSoft Audio LAN)

**Version:** 0.5.0  
**Platform:** Windows 10/11 x64  
**Language:** Native C11  
**Audio API:** WASAPI  
**Transport:** Peer-to-peer UDP over a trusted local network

LAN Audio Monitor links two Windows PCs so either PC can independently send or receive Windows system playback and microphone audio.

## Features

- Capture Windows system playback using WASAPI loopback.
- Capture the default communications microphone.
- Independently enable/disable system-audio and microphone send/receive routes.
- Automatic peer discovery on the local network, with manual IPv4 entry as a fallback.
- Separate remote system and microphone volume controls.
- Live waveform, connection status and audio diagnostics.
- Windows notification-area/tray operation and optional start-with-Windows setting.
- Full-duplex operation when both PCs enable the required routes.

## Audio transport

The v0.5 audio engine uses:

- 48 kHz, stereo, signed packed 24-bit little-endian PCM.
- 192 sample frames per packet (4 ms).
- A 12-byte RTP-style header and 1,152-byte audio payload (1,164 bytes per UDP datagram).
- Media timestamps and a bounded timestamp-indexed ring buffer to handle arrival jitter and out-of-order packets.
- A variable pre-roll target and a small playback-clock correction bounded to ±500 ppm.
- WASAPI event-driven capture and playback with Windows Pro Audio MMCSS scheduling.

This is a private RTP-style wire format for this application; it is not a general-purpose RTP endpoint.

## Quick setup

1. Build the same project version for both Windows PCs.
2. Put both PCs on the same trusted private LAN.
3. Allow the application through Windows Firewall, or add the UDP rules below.
4. Launch the application on both PCs.
5. Let peer discovery find the other PC, or enter its IPv4 address manually.
6. Select the send/receive routes required on each PC.

### Hear only the Second PC's system audio on the Main PC

| Setting | Main PC | Second PC |
| --- | --- | --- |
| Send System Audio | Off | On |
| Send Microphone | Off | Off |
| Receive System Audio | On | Off |
| Receive Microphone | Off | Off |

Use the remote system-volume slider on the Main PC to control the incoming audio.

## Firewall

Run PowerShell as Administrator on both PCs. Set the network profile to **Private** and add these inbound rules if they do not already exist:

```powershell
New-NetFirewallRule -DisplayName "LAN Audio Monitor Audio" -Direction Inbound -Protocol UDP -LocalPort 39000,39001 -Action Allow -Profile Private
New-NetFirewallRule -DisplayName "LAN Audio Monitor Discovery" -Direction Inbound -Protocol UDP -LocalPort 39002 -Action Allow -Profile Private
```

| UDP port | Purpose |
| --- | --- |
| 39000 | System audio |
| 39001 | Microphone audio |
| 39002 | Peer discovery |

If discovery is blocked by the router or Wi-Fi client isolation, enter the other PC's IPv4 address manually. Do not expose these ports to the public internet.

## Build from source

Requirements:

- Windows 10/11 x64
- Visual Studio 2022 Build Tools or Visual Studio with the C/C++ workload
- CMake 3.20 or newer

From the project root in PowerShell:

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
```

The executable is created at:

```text
build\Release\MakSoftAudioLAN.exe
```

A Windows x64 build is also produced by the GitHub Actions workflow under **Actions → Build LAN Audio Monitor → Artifacts**.

## Idle behaviour

When all four audio routes are disabled, the audio capture, receive and playback worker threads are not started. The peer-discovery listener remains active and sends periodic LAN discovery probes. The GUI refresh timer runs only while the main window is visible. Actual CPU use depends on the PC, Windows audio/network drivers and other running software; no fixed CPU percentage is guaranteed.

## Experimental status and limitations

This project is experimental. Successful compilation verifies that the source compiles and links; it does **not** establish sound quality, latency or glitch-free operation on a particular pair of PCs. Test the actual audio devices and network before relying on it.

- No Opus or other lossy codec.
- No forward-error correction, retransmission or reconstruction of lost source audio.
- No encryption or peer authentication. Use only on a trusted private LAN.
- No acoustic echo cancellation. Use headphones for microphone/full-duplex tests.
- Jitter estimation and clock correction are first implementations, not equivalent in maturity to established audio-over-IP systems.

For troubleshooting, inspect the live jitter, buffer, lost, late, reordered and underrun diagnostics while audio is running.
