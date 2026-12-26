# Change Log

## Unreleased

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
