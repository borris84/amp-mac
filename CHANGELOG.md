# Change Log

## Unreleased

* App login (your call sign and AllStarLink password instead of a node number) works with ASL3 and other Asterisk nodes. 
They refused the call with "No such context/extension", because it asked for the node in a way that only Ampersand understood.
* **Audio processing**, after USBRadioPlus from rpt_advanced: equalizer, expander, AGC, de-esser, compressor, limiters and 
a band-pass filter, set up separately for what the node hears and for what you hear from it (not its speech and tones). 
It is a section of the configuration page that opens part by part, with presets and measurements. Off until you turn it on. 
Changes are heard within a second or two, without a break in the audio.
* The courtesy tone after you key always plays, over whoever is talking on a linked node. Before, it was left out if
somebody else was talking when you unkeyed.
* The answer to a POKE ("are you there?") is the same as Asterisk's. Transceive (the Mac app) didn't take ours, so its 
connect button stayed off for this node.
* Text, key-up and other messages from nodes are acknowledged right away, and again when they are sent again. Without 
that, a SharkRF M1KE with newer firmware gave up on its call after some seconds and called again, over and over.
* A node that calls again without having hung up replaces its earlier call (from the same address only). The log says 
why a node hung up, when it gives a reason.
* Speech: no stray comma after a node number at the end of a sentence, which some voices could read out.
* Speech: when a node connects or disconnects here, the announcements about nodes behind the links that still wait
are dropped, only the one being said is finished. On a busy network they went on for minutes after you disconnected.
* Courtesy tones: the one after a linked station plays right away when that station says that it unkeyed. 
**Courtesy Delay** is only for stations that stop without saying so, and for your own transmissions.
* Courtesy tones: there is none after speech, the parrot or a recording any more, only after somebody has talked.
* Speech: **Announce Connections** can include the nodes that come and go behind the ones that you are connected to, 
and which node each one is connected to. It is off until you choose it.
* Less delay: what comes in from the network was always held for 200 ms, so that late packets could still 
be played. Now it is held for as long as each connection needs, 40 to 200 ms (`AMP_JITTER_MIN_MS` and 
`AMP_JITTER_MAX_MS`). See "Audio delay" in docs/user.md.
* Fixed: the second block of each transmission had the same time as the first one.
* What the microphone hears is never sent on over -2 dBFS: a limiter with a look-ahead of 1 ms, which is always on. 
The level meter shows the audio before it.
* DTMF commands for the permanent links, with AllStarLink 3's numbers: `*811` and a node removes one, `*812` makes one 
in monitor mode and `*813` in transceive mode. `*806` is the same as `*71`: it disconnects everything except the 
permanent links.
* The first version for the Mac, with what Ampersand for Windows has: node and app login, permanent
links, all of the CODECs, DTMF and command mode, courtesy tones, noise reduction, the parrot, and speech.
* Sound through CoreAudio. It follows the sound input and output that are chosen in System 
Settings, without a restart, and works at any sample rate.
* The microphone and the sound output are only open while a node is connected, you press PTT or there is 
something to hear, and for 5 seconds after that.
* Speech with the voices that are installed in macOS.
* A window that says how it is doing, with buttons for the control panel and the log. `--console` 
runs it without one.
* The log is also a file, in Library/Logs/Ampersand.
