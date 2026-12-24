This is the repo that builds Ampersand for the Mac: an AllStarLink node on your Mac, with your
microphone and speakers as the radio and a web page (with the PTT button) as the control panel. It
does what [amp-win](https://github.com/borris84/amp-win) does on Windows, with the same bridge, 
network and web page code (from [amp-core](https://github.com/borris84/amp-core)). Sound goes through 
CoreAudio, and speech uses the voices that are installed in macOS (AVSpeechSynthesizer).

[Most of the Ampersand project documentation is here](https://mackinnon.info/ampersand/).

> [!IMPORTANT]
> If you are using the AllStarLink system please [make a donation](https://www.allstarlink.org/about/donate.php) to support the network. 

# Download

[amp-mac.zip](https://github.com/borris84/amp-mac/releases/latest/download/amp-mac.zip), one app for Apple 
silicon and Intel Macs with macOS 13.3 or later. This is always the newest release ([all
releases](https://github.com/borris84/amp-mac/releases), with their SHA256SUMS).

It isn't signed with an Apple developer certificate, so macOS has to be told once to open it: 
see [Opening It The First Time](docs/user.md#opening-it-the-first-time) in the [user guide](docs/user.md).

# Building

You need Xcode or its command line tools, and [CMake](https://cmake.org/) (`brew install cmake`).

        git clone --recursive https://github.com/borris84/amp-mac.git
        cd amp-mac
        # Opus and libgsm (once), both processors, dist/Ampersand.app and dist/amp-mac.zip
        scripts/build-app.sh
        # A quick check that it starts, answers and speaks:
        scripts/smoke-test.sh dist/Ampersand.app

An app that you built yourself opens without the question about where it came from.

For working on it, one processor is enough:

        scripts/build-deps.sh build/deps-arm64 arm64
        cmake -S . -B build/arm64 -DCMAKE_BUILD_TYPE=Release -DAMP_DEPS="$PWD/build/deps-arm64"
        cmake --build build/arm64 -j --target amp-mac line-test
        build/arm64/line-test     # the sound code, without any sound device

Releases are built by GitHub Actions (.github/workflows/release.yml): push a tag like `v2026.12.24` 
and the release is published. "Run workflow" builds and tests without releasing.

`AMP_SOUND=OFF` in the environment keeps it from opening any sound device, for tests.
