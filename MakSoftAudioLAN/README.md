# MakSoft Audio LAN

**Version:** 0.4.0  
**Platform:** Windows 10/11 x64  
**Implementation:** Native C11, Win32 GUI, WASAPI, UDP

## v0.4 improvements

- Independent Send System Audio, Send Microphone, Receive System Audio, and Receive Microphone switches.
- Receive-system and receive-microphone volume sliders (0–200%).
- Smaller **5 ms, 48 kHz stereo, 16-bit PCM packets**. Each audio datagram is approximately 980 bytes, avoiding the IP fragmentation caused by the earlier 32-bit-float 10 ms packets.
- Separate network-receive and WASAPI event-driven playback threads.
- Bounded receive queues with a short prebuffer to absorb ordinary LAN jitter.
- Windows MMCSS Pro Audio scheduling for capture and render workers.
- GUI waveform, LAN auto-discovery, manual peer IP, startup option, and system-tray controls.
- When all four audio routes are OFF, no audio capture/receive/render workers run. The GUI and peer discovery remain active.

## Use only Second PC system audio on Main PC

**Main PC:** click **Receive system only**:
- Send System Audio: OFF
- Send Microphone: OFF
- Receive System Audio: ON
- Receive Microphone: OFF

**Second PC:** click **Send system only**:
- Send System Audio: ON
- Send Microphone: OFF
- Receive System Audio: OFF
- Receive Microphone: OFF

Use the **Remote system volume** slider on the Main PC to adjust the incoming YouTube/system audio. The remote-microphone slider controls incoming microphone audio.

## Network and firewall

Audio UDP ports:
- 39000: system audio
- 39001: microphone

Discovery UDP port:
- 39002: LAN broadcast discovery

Run PowerShell as Administrator on both PCs (Private network profile):

```powershell
New-NetFirewallRule -DisplayName "MakSoft Audio LAN Discovery" -Direction Inbound -Protocol UDP -LocalPort 39002 -Action Allow -Profile Private
```

Keep the earlier audio rule for UDP ports 39000 and 39001. If broadcast discovery is blocked by the router or Wi-Fi client isolation, enter the other PC's IPv4 address in the Peer PC box and click Connect.

## Audio format, quality and latency

Transport is uncompressed 16-bit PCM at 48 kHz stereo. This is suitable for high-quality general audio playback. 5 ms packetization is used so each UDP payload fits within a typical LAN MTU and avoids fragmentation.

Playback uses an event-driven WASAPI render clock and a bounded packet queue. A short prebuffer absorbs small variations in LAN packet arrival. This does not implement packet-loss concealment, advanced adaptive jitter control, or clock-drift correction; poor Wi-Fi, congestion, or packet loss can still cause glitches.

## CPU and power

With all audio switches OFF, the app does not run audio capture or playback workers. The discovery listener waits between periodic LAN probes and the waveform only repaints while the window is visible.

CPU usage depends on the Windows audio driver, active audio routes, device sample format, network conditions, and the PC. A fixed 0.5% active-streaming CPU guarantee is not possible; measure it on the target PCs after connecting and playing audio.

## Safety and feedback

Use only on a trusted private LAN. Do not forward UDP ports to the public internet.

For two-way audio, use headphones and avoid monitoring the microphone through speakers. The application does not include acoustic echo cancellation (AEC).
