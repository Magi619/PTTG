# MakSoft Audio LAN

**Version:** 0.5.0  
**Platform:** Windows 10/11 x64  
**Implementation:** Native C11, Win32 GUI, WASAPI, RTP-style UDP

MakSoft Audio LAN is a peer-to-peer LAN audio link for two Windows PCs. Each PC can independently send system playback and/or its microphone to the other PC and receive either stream.

## v0.5 native C audio engine

The v0.5 engine replaces the earlier FIFO receiver with a timestamp-indexed playout design.

- **24-bit PCM:** 48 kHz stereo, signed packed 24-bit little-endian samples.
- **4 ms packets:** 192 stereo sample frames per packet. RTP-style header (12 bytes) + PCM payload (1152 bytes) = 1164 bytes per UDP datagram, below a typical 1500-byte Ethernet MTU.
- **Timestamped media clock:** each audio packet carries a 48 kHz media-frame timestamp from the WASAPI capture device position.
- **Out-of-order packet handling:** sequence numbers are not used as a strict FIFO gate. Packets are placed into a bounded packet-indexed jitter buffer by media timestamp.
- **Adaptive pre-roll:** starts after an initial packet cushion; target buffer is adjusted using a smoothed transit-jitter estimate.
- **Playback clock trim:** event-driven WASAPI render uses a small, bounded sample-rate correction (up to ±500 ppm) to reduce long-term drift between the two independent PC audio clocks.
- **Capture-gap awareness:** WASAPI device-position gaps are represented as timed silence for short gaps, rather than concatenating non-contiguous samples.
- **Diagnostics:** the GUI displays received packet count, estimated jitter, buffered audio, lost/late packets, underruns and clock trim values through the audio-engine stats API.

The wire format is a private RTP-style profile for MakSoft Audio LAN. It is not intended to interoperate with arbitrary RTP receivers.

## Select the direction you want

### Hear only the Second PC's system audio on the Main PC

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

Use the **Remote system volume** slider on the Main PC to adjust the incoming audio. The remote-microphone slider controls incoming microphone audio.

## Audio format and bandwidth

Uncompressed 24-bit stereo at 48 kHz uses 2.304 Mbit/s per active stream before IP/UDP overhead. System audio and microphone use separate UDP ports. No lossy codec is used in v0.5.

## Network and firewall

Audio UDP ports:
- 39000: system audio
- 39001: microphone

Discovery UDP port:
- 39002: LAN broadcast discovery

Run PowerShell as Administrator on both PCs (Private network profile):

```powershell
New-NetFirewallRule -DisplayName "MakSoft Audio LAN" -Direction Inbound -Protocol UDP -LocalPort 39000,39001 -Action Allow -Profile Private
New-NetFirewallRule -DisplayName "MakSoft Audio LAN Discovery" -Direction Inbound -Protocol UDP -LocalPort 39002 -Action Allow -Profile Private
```

If a rule with the same display name already exists, do not create it again. Keep both PCs on the same trusted LAN. If broadcast discovery is blocked by the router or Wi-Fi client isolation, enter the other PC's IPv4 address in the Peer PC box and click **Connect**.

## Playback and CPU notes

- Shared-mode WASAPI is used for capture and render. Capture/playback workers use the Windows Pro Audio MMCSS task class.
- When all four audio switches are OFF, audio capture, receive and playback workers are not started. The GUI and peer-discovery listener remain active.
- Actual CPU usage depends on device drivers, active streams and network activity. No fixed 0.5% active-streaming CPU guarantee is claimed.
- Use headphones for two-way voice tests. MakSoft does not implement acoustic echo cancellation (AEC).

## Known limitations / test status

This is an experimental native C engine and must be tested on the two target PCs. A Windows build only verifies compilation and linking; it does not verify sound quality, latency or glitch-free operation on the user's actual network.

- The packet ring is bounded. Packets that arrive after their playout deadline are counted as late; audio that is absent at its render deadline is concealed with a short fade toward silence.
- Jitter estimation and clock trim are intentionally simple first implementations; they are not a claim of equivalent maturity to Aqua, NetJACK2 or Snapcast.
- No Opus, FEC, retransmission, encryption, authentication or acoustic echo cancellation.
- The jitter buffer does not repair lost source audio. Concealment can make a short gap less abrupt but cannot reconstruct the original samples.
- For diagnosis, compare the live jitter, buffered-audio, loss, late and underrun counters on both PCs while testing.

Use only on a trusted private LAN. Do not forward the UDP ports to the public internet.
