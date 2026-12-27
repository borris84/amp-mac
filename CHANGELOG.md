# Change Log

## Unreleased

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
