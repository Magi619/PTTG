# MakSoft Audio LAN

**Version:** 0.3.0  
**Platform:** Windows 10/11 x64  
**Implementation:** Native C11, Win32 GUI, WASAPI, UDP

MakSoft Audio LAN is a native Windows LAN audio tool. Run it on two Windows PCs on the same trusted local network. Each PC can independently send system audio and/or microphone audio to its peer and receive either stream.

## GUI features in v0.3

- Native Windows desktop window (no console window).
- Independent **Send System Audio**, **Send Microphone**, **Receive System Audio**, and **Receive Microphone** switches.
- Receive System Only, Send System Only, and Full Duplex quick modes.
- LAN peer auto-discovery by UDP broadcast, with manual IPv4 entry as a fallback.
- One animated waveform for observed audio activity.
- Auto-connect when a peer is discovered.
- Optional Start with Windows (HKCU Run key); starts minimized to tray.
- Minimize/close to system tray; tray menu contains Open and Exit.

## Example: hear only the Second PC's system audio on the Main PC

On the **Main PC**, use **Receive system only**:
- Send System Audio: OFF
- Send Microphone: OFF
- Receive System Audio: ON
- Receive Microphone: OFF

On the **Second PC**, use **Send system only**:
- Send System Audio: ON
- Send Microphone: OFF
- Receive System Audio: OFF
- Receive Microphone: OFF

This avoids sending Main PC audio back to the Second PC and avoids microphone transmission.

## Auto-discovery and firewall

Auto-discovery sends a small LAN broadcast on UDP port **39002**. Audio uses UDP ports **39000** (system) and **39001** (microphone).

Run this in **PowerShell as Administrator on both PCs** (Private network profile):

```powershell
New-NetFirewallRule -DisplayName "MakSoft Audio LAN Discovery" -Direction Inbound -Protocol UDP -LocalPort 39002 -Action Allow -Profile Private
```

The previous v0.2 firewall rule for UDP 39000 and 39001 can remain. If discovery is blocked by a router or Wi-Fi client isolation, enter the other PC's IPv4 address manually in the Peer PC box and click **Connect**.

## Download and run

Download **MakSoftAudioLAN-windows-x64** from the GitHub Actions artifact for the latest successful run, extract it on both PCs, and run the executable.

For manual connection, use the other PC's IPv4 address (find it with `ipconfig`). The GUI also searches automatically.

## Audio routing

Incoming audio is played through the Windows **Default Playback** endpoint. System audio capture uses the same Windows default playback endpoint via WASAPI loopback; microphone capture uses the **Default Communications Recording** endpoint.

For a one-way setup where the Main PC only receives Second PC system audio, use the presets described above. This keeps Main PC capture switched off and helps prevent feedback. For full-duplex use, headphones are recommended; there is no acoustic echo cancellation (AEC).

## Current limitations

This is still an early proof of concept:
- The waveform is an activity visualizer, not a calibrated VU meter.
- No independent volume sliders or audio device picker yet.
- UDP packets are sent as 10 ms 48 kHz stereo float PCM. This datagram is larger than a typical Ethernet MTU and can be fragmented.
- No jitter buffer, packet reordering, packet loss concealment, encryption, or authentication.
- Auto-discovery depends on LAN broadcast and the inbound UDP 39002 firewall rule. Manual peer IP is available as fallback.
- Audio endpoint/driver compatibility and continuous two-PC streaming still need testing on the actual PCs.

Use only on a trusted private LAN. Do not forward these UDP ports to the public internet.
