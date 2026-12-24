Ampersand for the Mac @VERSION@
================================

An AllStarLink node on your Mac: your microphone and speakers are the
radio, and a web page in your browser is the control panel (with the PTT
button). It runs on macOS 13.3 or later, on Apple silicon and Intel.

Move Ampersand to your Applications folder and open it.

THE FIRST TIME, macOS says that it can't verify Ampersand, because it
isn't signed with an Apple developer certificate. To open it anyway:

  1. Choose Done (not Move to Trash).
  2. Open System Settings > Privacy & Security, and go down to Security.
  3. Next to the text about Ampersand, choose Open Anyway, and confirm.

Or, in the Terminal:

  xattr -dr com.apple.quarantine /Applications/Ampersand.app

Then macOS asks whether Ampersand may use the microphone: without it nobody
can hear you. It may also ask about finding devices on your local network
(for nodes on it) and about incoming connections (for nodes that call you).
Since the app isn't signed, macOS may ask again after an update.

The control panel is at http://localhost:8080 and opens by itself, unless
you turn that off in Ampersand's window. Ampersand runs until you quit it
(Command-Q); closing its window doesn't stop it.

The settings are in amp-mac.json, in Library/Application Support/Ampersand 
in your home folder. The log is in Library/Logs/Ampersand. For options, 
start it from the Terminal:

  open -a Ampersand --args --httpport 8081       Another port for the web page
  open -a Ampersand --args --httppwd <secret>    A password for the web page
  open -a Ampersand --args --callnode <node>     Connect to a node right away
  /Applications/Ampersand.app/Contents/MacOS/Ampersand --help      All of them

The node uses the Mac's sound input and output (System Settings > Sound),
also when you change them. For other nodes to call in, forward the IAX port
(4569 UDP unless you change it) on your router to this Mac.

Ampersand is free software (GNU GPL v3, see LICENSE), from the Ampersand
ASL project by Bruce MacKinnon KC1FSZ: https://github.com/Ampersand-ASL
The noise reduction is RNNoise, and the CODECs are Opus and libgsm; their 
licenses are in the app (Contents/Resources).
