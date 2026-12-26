/**
 * Copyright (C) 2026, Patrick Perdue, N2DYI
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
/*
 The Mac's sound line without sound devices: what CoreAudio's threads do with the 
 audio, with a sine in place of a microphone, and the ring between two threads.
*/
#include <cmath>
#include <cstdio>
#include <thread>
#include <vector>

#include "kc1fsz-tools/Log.h"
#include "kc1fsz-tools/linux/StdClock2.h"

// (for the callbacks)
#define private public
#define protected public
#include "LineRadioMac.h"
#undef private
#undef protected

#include "Message.h"
#include "MessageConsumer.h"

using namespace std;
using namespace kc1fsz;

static int failures = 0;
#define CHECK(c) do { const bool ok = (c); printf("%s: %s\n", ok ? "ok" : "FAIL", #c); failures += !ok; } while (0)

struct Nothing : MessageConsumer { void consume(const Message&) { } };

struct Sine { double rate, hz; unsigned channels; double at = 0; };

static OSStatus sine(void* o, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32, UInt32 frames, 
    AudioBufferList* b) {
    Sine& s = *(Sine*)o;
    for (UInt32 i = 0; i < frames; i++, s.at++)
        // (the third channel and the ones after it are loud, and mustn't be heard)
        for (UInt32 c = 0; c < b->mNumberBuffers; c++)
            ((float*)b->mBuffers[c].mData)[i] = c < 2 ? 0.5 * sin(2 * M_PI * s.hz * s.at / s.rate) : 0.9;
    return noErr;
}

/** How much of it is the sine (its amplitude), and how much is anything else (dB below it) */
static void purity(const vector<int16_t>& p, double hz, double& amp, double& otherDb) {
    double a = 0, b = 0, all = 0;
    for (size_t i = 0; i < p.size(); i++) {
        const double v = p[i] / 32768.0, w = 2 * M_PI * hz * i / 48000;
        a += v * sin(w); b += v * cos(w); all += v * v;
    }
    const double n = p.size();
    amp = 2 * hypot(a, b) / n;
    otherDb = 10 * log10(max(1e-12, all / n - amp * amp / 2) / (amp * amp / 2));
}

static void captureTest(LineRadioMac& l, double rate, unsigned channels, unsigned frames) {
    printf("--- capture %.0f Hz, %u channel(s), %u at a time\n", rate, channels, frames);
    // A converter unit that passes the sine on, in place of the input device
    const AudioComponentDescription d = { kAudioUnitType_FormatConverter, kAudioUnitSubType_AUConverter, 
        kAudioUnitManufacturer_Apple, 0, 0 };
    AudioUnit u;
    AudioComponentInstanceNew(AudioComponentFindNext(nullptr, &d), &u);
    AudioStreamBasicDescription f = {};
    f.mSampleRate = rate; f.mFormatID = kAudioFormatLinearPCM;
    f.mFormatFlags = (AudioFormatFlags)kAudioFormatFlagsNativeFloatPacked | (AudioFormatFlags)kAudioFormatFlagIsNonInterleaved;
    f.mBytesPerPacket = f.mBytesPerFrame = 4; f.mFramesPerPacket = 1; f.mChannelsPerFrame = channels;
    f.mBitsPerChannel = 32;
    AudioUnitSetProperty(u, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &f, sizeof(f));
    AudioUnitSetProperty(u, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, &f, sizeof(f));
    UInt32 most = 8192;
    AudioUnitSetProperty(u, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, &most, 4);
    Sine s { rate, 1000, channels };
    AURenderCallbackStruct cb { sine, &s };
    AudioUnitSetProperty(u, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, sizeof(cb));
    CHECK(AudioUnitInitialize(u) == noErr);
    l._input = u; 
    l._inputRate = rate;
    l._inputChannels = channels;
    CHECK(l._prepareConverter(most) == noErr);

    vector<int16_t> got;
    AudioTimeStamp ts = {};
    ts.mFlags = kAudioTimeStampSampleTimeValid;
    const unsigned blocks = rate * 2 / frames;
    for (unsigned i = 0; i < blocks; i++) {
        AudioUnitRenderActionFlags flags = 0;
        LineRadioMac::_onCapture(&l, &flags, &ts, 0, frames, nullptr);
        ts.mSampleTime += frames;
        int16_t some[8192];
        const unsigned n = l._captured.available();
        l._captured.read(some, n);
        got.insert(got.end(), some, some + n);
    }
    const double expected = blocks * frames * 48000.0 / rate;
    printf("%zu samples of %.0f\n", got.size(), expected);
    CHECK(fabs(got.size() - expected) < 300);
    // (without the start)
    got.erase(got.begin(), got.begin() + 4800);
    got.resize(48000);
    double amp, other;
    purity(got, 1000, amp, other);
    printf("amplitude %.4f, anything else %.1f dB\n", amp, other);
    CHECK(fabs(amp - 0.5) < 0.005);
    CHECK(other < -70);
    l._input = nullptr;
    AudioUnitUninitialize(u);
    AudioComponentInstanceDispose(u);
    AudioConverterDispose(l._converter);
    l._converter = nullptr;
}

/** @param late How many frames of 20 ms the main thread is late with some of its blocks */
static void playTest(LineRadioMac& l, unsigned frames, unsigned late) {
    printf("--- play %u at a time, %u late\n", frames, late);
    vector<float> left(frames), right(frames);
    char space[sizeof(AudioBufferList) + sizeof(AudioBuffer)];
    AudioBufferList* b = (AudioBufferList*)space;
    b->mNumberBuffers = 2;
    b->mBuffers[0] = { 1, (UInt32)(frames * 4), left.data() };
    b->mBuffers[1] = { 1, (UInt32)(frames * 4), right.data() };
    vector<int16_t> heard;
    int16_t next = 1;
    unsigned written = 0;
    const unsigned total = 100;
    for (unsigned at = 0; at < total * 960 + 48000; at += frames) {
        // A block is due every 960 samples
        while (written < total && (written + (written % 25 == 24 ? late : 0)) * 960 <= at) {
            int16_t p[960];
            for (int16_t& v : p) { v = next; next = next == 30000 ? 1 : next + 1; }
            l._playPCM48k(p, 960);
            written++;
        }
        AudioUnitRenderActionFlags flags = 0;
        LineRadioMac::_onPlay(&l, &flags, nullptr, 0, frames, b);
        for (unsigned i = 0; i < frames; i++)
            heard.push_back((int16_t)lrintf(left[i] * 32768));
        if (left != right) { CHECK(!"left and right are the same"); return; }
    }
    // It starts, all of it is there in order without a gap, and then it is silent
    size_t i = 0;
    while (i < heard.size() && heard[i] == 0) i++;
    printf("starts after %.1f ms\n", i / 48.0);
    CHECK(i <= 4 * 960 + 2 * frames);
    int16_t want = 1;
    unsigned good = 0;
    for (; i < heard.size() && heard[i] == want; i++, good++) want = want == 30000 ? 1 : want + 1;
    CHECK(good == total * 960);
    for (; i < heard.size() && heard[i] == 0; i++);
    CHECK(i == heard.size());
}

static void ringTest() {
    printf("--- ring, two threads\n");
    static SampleRing<4096> ring;
    const unsigned total = 20000000;
    thread writer([] {
        int16_t p[700];
        for (unsigned at = 0, n = 1; at < total; n = n % 699 + 1) {
            n = min(n, total - at);
            for (unsigned i = 0; i < n; i++) p[i] = (int16_t)((at + i) * 7);
            while (!ring.write(p, n)) this_thread::yield();
            at += n;
        }
    });
    bool same = true;
    int16_t p[512];
    for (unsigned at = 0, n = 1; at < total; n = n * 5 % 511 + 1) {
        n = min(n, total - at);
        while (!ring.read(p, n)) this_thread::yield();
        for (unsigned i = 0; i < n; i++) same = same && p[i] == (int16_t)((at + i) * 7);
        at += n;
    }
    writer.join();
    CHECK(same);
    CHECK(ring.available() == 0);
}

struct TestClock : StdClock2 {
    uint32_t now = 1000;
    uint32_t time() const { return now; }
};

/** When the devices are open */
static void wantedTest(Log& log, MessageConsumer& nothing) {
    printf("--- when the devices are needed\n");
    setenv("AMP_SOUND", "OFF", 1);
    TestClock clock;
    LineRadioMac& l = *new LineRadioMac(log, clock, nothing, 2, 1, 10, 0, 31, 1);
    bool connected = false;
    l.setConnectedCheck([&connected]() { return connected; });
    auto is = [&l](bool in, bool out) { 
        l.run2(); 
        return l.isInputWanted() == in && l.isOutputWanted() == out; 
    };
    CHECK(is(false, false));
    connected = true;
    CHECK(is(true, true));
    clock.now += 60000;
    CHECK(is(true, true));
    connected = false;
    clock.now += 4900;
    CHECK(is(true, true));
    clock.now += 200;
    CHECK(is(false, false));
    // The PTT with nothing connected
    l._cosActive = true;
    CHECK(is(true, true));
    l._cosActive = false;
    clock.now += 5100;
    CHECK(is(false, false));
    // Only something to hear: the microphone stays closed
    int16_t p[960] = { 0 };
    l._playPCM48k(p, 960);
    CHECK(is(false, true));
    clock.now += 5100;
    CHECK(is(false, false));
    l.setConnectedCheck(nullptr);
}

int main() {
    Log log;
    StdClock2 clock;
    Nothing nothing;
    // (kept from opening the devices)
    LineRadioMac& l = *new LineRadioMac(log, clock, nothing, 2, 1, 10, 0, 31, 1);
    dispatch_source_cancel(l._timer);
    dispatch_sync(l._queue, ^{ l._closeInput(); l._closeOutput(); });
    dispatch_suspend(l._queue);
    ringTest();
    wantedTest(log, nothing);
    captureTest(l, 48000, 1, 512);
    captureTest(l, 96000, 6, 512);
    captureTest(l, 44100, 2, 471);
    captureTest(l, 16000, 1, 160);
    captureTest(l, 192000, 2, 4096);
    for (unsigned frames : { 128, 512, 1115, 4096 })
        playTest(l, frames, 0);
    playTest(l, 512, 1);
    printf(failures ? "%d FAILED\n" : "All passed\n", failures);
    fflush(stdout);
    _exit(failures != 0);
}
