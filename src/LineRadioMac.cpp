/**
 * Copyright (C) 2025, Bruce MacKinnon KC1FSZ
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
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "kc1fsz-tools/Log.h"

#include "Message.h"
#include "LineRadioMac.h"

using namespace std;

namespace kc1fsz {

static const double RATE = 48000;
// Playing starts with this much in hand (60 ms, or more if the device takes a lot at a time), so 
// that a late block isn't heard
static const unsigned PLAY_START = BLOCK_SIZE_48K * 3;
// With more than this waiting (300 ms; the sound device's clock is a bit slow, or it was away)
// it is cut down to what it starts with
static const unsigned PLAY_MOST = BLOCK_SIZE_48K * 15;
// The devices stay open for this long after they were last needed, so that they aren't 
// opened again for each press of the PTT
static const uint32_t KEEP_OPEN_MS = 5000;
// The converter has had all that there is for now
static const OSStatus NO_MORE = 'more';

static const AudioObjectPropertyAddress DEFAULT_INPUT = { kAudioHardwarePropertyDefaultInputDevice,
    kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
static const AudioObjectPropertyAddress DEFAULT_OUTPUT = { kAudioHardwarePropertyDefaultOutputDevice,
    kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };

static AudioDeviceID defaultDevice(const AudioObjectPropertyAddress& which) {
    AudioDeviceID id = kAudioObjectUnknown;
    UInt32 size = sizeof(id);
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &which, 0, nullptr, &size, &id) != noErr)
        return kAudioObjectUnknown;
    return id;
}

static string deviceName(AudioDeviceID device) {
    const AudioObjectPropertyAddress a = { kAudioObjectPropertyName, kAudioObjectPropertyScopeGlobal, 
        kAudioObjectPropertyElementMain };
    CFStringRef name = nullptr;
    UInt32 size = sizeof(name);
    if (AudioObjectGetPropertyData(device, &a, 0, nullptr, &size, &name) != noErr || !name)
        return "unnamed device";
    char text[256] = { 0 };
    CFStringGetCString(name, text, sizeof(text), kCFStringEncodingUTF8);
    CFRelease(name);
    return text;
}

static AudioUnit newUnit() {
    const AudioComponentDescription d = { kAudioUnitType_Output, kAudioUnitSubType_HALOutput, 
        kAudioUnitManufacturer_Apple, 0, 0 };
    AudioComponent c = AudioComponentFindNext(nullptr, &d);
    AudioUnit unit = nullptr;
    if (!c || AudioComponentInstanceNew(c, &unit) != noErr)
        return nullptr;
    return unit;
}

template<class T> static OSStatus set(AudioUnit unit, AudioUnitPropertyID what, AudioUnitScope scope, 
    AudioUnitElement element, const T& value) {
    return AudioUnitSetProperty(unit, what, scope, element, &value, sizeof(value));
}

/** Float, each channel in a buffer of its own */
static AudioStreamBasicDescription floatFormat(double rate, UInt32 channels) {
    AudioStreamBasicDescription f = {};
    f.mSampleRate = rate;
    f.mFormatID = kAudioFormatLinearPCM;
    f.mFormatFlags = kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved;
    f.mBytesPerPacket = f.mBytesPerFrame = sizeof(float);
    f.mFramesPerPacket = 1;
    f.mChannelsPerFrame = channels;
    f.mBitsPerChannel = 32;
    return f;
}

LineRadioMac::LineRadioMac(Log& log, Clock& clock, MessageConsumer& consumer, 
    unsigned busId, unsigned callId, unsigned destBusId, unsigned destCallId,
    unsigned signalDestLineId, unsigned networkDestLineId)
:   LineRadio(log, clock, consumer, busId, callId, destBusId, destCallId, signalDestLineId, 
    networkDestLineId) {

    _queue = dispatch_queue_create("amp-audio", DISPATCH_QUEUE_SERIAL);
    // (for tests, and machines that have no sound devices)
    const char* sound = getenv("AMP_SOUND");
    _off = sound && strcmp(sound, "OFF") == 0;
    // This finds a change of the default devices or of a device's format, and a device that
    // stopped. (The listeners only make it quicker.)
    _timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, _queue);
    dispatch_source_set_timer(_timer, DISPATCH_TIME_NOW, NSEC_PER_SEC, NSEC_PER_SEC / 10);
    dispatch_source_set_event_handler(_timer, ^{ _check(); });
    dispatch_resume(_timer);
    AudioObjectAddPropertyListener(kAudioObjectSystemObject, &DEFAULT_INPUT, _onDeviceChange, this);
    AudioObjectAddPropertyListener(kAudioObjectSystemObject, &DEFAULT_OUTPUT, _onDeviceChange, this);
}

LineRadioMac::~LineRadioMac() {
    AudioObjectRemovePropertyListener(kAudioObjectSystemObject, &DEFAULT_INPUT, _onDeviceChange, this);
    AudioObjectRemovePropertyListener(kAudioObjectSystemObject, &DEFAULT_OUTPUT, _onDeviceChange, this);
    dispatch_source_cancel(_timer);
    dispatch_sync(_queue, ^{ _closeInput(); _closeOutput(); });
    dispatch_release(_timer);
    dispatch_release(_queue);
}

int LineRadioMac::open(const char*, const char*, bool echo, float echoGainDb) {    
    _signalOpen(echo, echoGainDb);
    return 0;
}

void LineRadioMac::close() {
    _signalClose();
}

void LineRadioMac::setMicrophoneAllowed() {
    dispatch_async(_queue, ^{ _micAllowed = true; _check(); });
}

string LineRadioMac::getInputName() {
    lock_guard<mutex> g(_nameLock);
    return _inputName;
}

string LineRadioMac::getOutputName() {
    lock_guard<mutex> g(_nameLock);
    return _outputName;
}

// ===== Main thread ===========================================================

void LineRadioMac::_updateWanted() {

    const uint32_t now = _clock.time();
    const bool inUse = _cosActive || (_connected && _connected());
    if (_played && now - _playedMs >= KEEP_OPEN_MS)
        _played = false;

    // (the output with the PTT too: a courtesy tone or the parrot comes after it)
    bool in = _inputWanted.load(), out = _outputWanted.load();
    if (inUse) {
        _inputNeededMs = _outputNeededMs = now;
        in = out = true;
    }
    else {
        if (in && now - _inputNeededMs >= KEEP_OPEN_MS)
            in = false;
        if (_played)
            out = true;
        else if (out && now - _outputNeededMs >= KEEP_OPEN_MS)
            out = false;
    }
    if (in == _inputWanted.load() && out == _outputWanted.load())
        return;
    // (part of a block can be left from the last time)
    if (in && !_inputWanted.load())
        _captured.skip(_captured.available());
    _inputWanted.store(in);
    _outputWanted.store(out);
    dispatch_async(_queue, ^{ _check(); });
}

bool LineRadioMac::run2() {
    _updateWanted();
    // LineRadio gets all that is captured (the COS decides what is sent on), just as 
    // with the USB interface on Linux.
    int16_t block[BLOCK_SIZE_48K];
    bool any = false;
    while (_captured.read(block, BLOCK_SIZE_48K)) {
        _processCapturedAudio(block, BLOCK_SIZE_48K);
        any = true;
    }
    return any;
}

LineRadio::PlayStatus LineRadioMac::_playPCM48k(int16_t* pcm48k_2, unsigned blockSize) {  
    _playedMs = _clock.time();
    _played = true;
    _updateWanted();
    // (full only when there is no device that plays it: it is lost then)
    _toPlay.write(pcm48k_2, blockSize);
    return PlayStatus::STATUS_OK;
}

// ===== Opening and closing (_queue) ==========================================

OSStatus LineRadioMac::_onDeviceChange(AudioObjectID, UInt32, const AudioObjectPropertyAddress*, void* o) {
    LineRadioMac* line = (LineRadioMac*)o;
    dispatch_async(line->_queue, ^{ line->_check(); });
    return noErr;
}

void LineRadioMac::_problem(string& last, const string& now) {
    if (now != last && !now.empty())
        _log.error("%s", now.c_str());
    last = now;
}

void LineRadioMac::_check() {

    if (_off)
        return;

    const bool wantOutput = _outputWanted.load(), wantInput = _inputWanted.load();
    const AudioDeviceID out = wantOutput ? defaultDevice(DEFAULT_OUTPUT) : kAudioObjectUnknown;
    if (!wantOutput) {
        if (_output) {
            _closeOutput();
            _log.info("Sound output closed");
        }
        _outputIdle = true;
    }
    else if (_output) {
        const uint32_t calls = _outputCalls.load();
        // (a device can take a moment to start; after that it calls many times a second)
        _outputStalls = calls == _outputCallsSeen ? _outputStalls + 1 : 0;
        _outputCallsSeen = calls;
        if (out != _outputDevice || _outputStalls > 5)
            _closeOutput();
    }
    if (wantOutput && !_output) {
        _keepStart = _outputIdle;
        _outputIdle = false;
        if (out == kAudioObjectUnknown)
            _problem(_outputProblem, "There is no sound output device");
        else if (_openOutput(out))
            _outputProblem.clear();
    }

    if (!wantInput && _input) {
        _closeInput();
        _log.info("Sound input closed");
    }
    if (!_micAllowed || !wantInput)
        return;
    const AudioDeviceID in = defaultDevice(DEFAULT_INPUT);
    if (_input) {
        const uint32_t calls = _inputCalls.load();
        _inputStalls = calls == _inputCallsSeen ? _inputStalls + 1 : 0;
        _inputCallsSeen = calls;
        // Another rate or number of channels: it has to be set up again
        AudioStreamBasicDescription f = {};
        UInt32 size = sizeof(f);
        const bool same = AudioUnitGetProperty(_input, kAudioUnitProperty_StreamFormat, 
            kAudioUnitScope_Input, 1, &f, &size) == noErr && f.mSampleRate == _inputRate && 
            f.mChannelsPerFrame == _inputChannels;
        if (in != _inputDevice || !same || _inputStalls > 5)
            _closeInput();
    }
    if (!_input) {
        if (in == kAudioObjectUnknown)
            _problem(_inputProblem, "There is no sound input device (microphone)");
        else if (_openInput(in))
            _inputProblem.clear();
    }
}

bool LineRadioMac::_openInput(AudioDeviceID device) {

    const string name = deviceName(device);
    auto failed = [this, &name](const char* what, OSStatus rc) {
        _problem(_inputProblem, "Sound input " + name + ": " + what + " failed (" + to_string(rc) + ")");
        _closeInput();
        return false;
    };

    _input = newUnit();
    if (!_input)
        return failed("starting CoreAudio", 0);
    OSStatus rc;
    if ((rc = set(_input, kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Input, 1, UInt32(1))) != noErr ||
        (rc = set(_input, kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Output, 0, UInt32(0))) != noErr ||
        (rc = set(_input, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0, device)) != noErr)
        return failed("choosing it", rc);

    AudioStreamBasicDescription hw = {};
    UInt32 size = sizeof(hw);
    rc = AudioUnitGetProperty(_input, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 1, &hw, &size);
    if (rc != noErr || hw.mSampleRate <= 0 || hw.mChannelsPerFrame == 0)
        return failed("asking for its format", rc);
    _inputRate = hw.mSampleRate;
    _inputChannels = hw.mChannelsPerFrame;

    // The unit gives the device's own rate, and doesn't convert it
    UInt32 most = 8192;
    if ((rc = set(_input, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 1, 
            floatFormat(_inputRate, _inputChannels))) != noErr ||
        (rc = set(_input, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, most)) != noErr ||
        (rc = set(_input, kAudioOutputUnitProperty_SetInputCallback, kAudioUnitScope_Global, 0, 
            AURenderCallbackStruct { _onCapture, this })) != noErr)
        return failed("setting it up", rc);

    if ((rc = _prepareConverter(most)) != noErr)
        return failed("converting its sample rate", rc);
    _inputStalls = 0;

    if ((rc = AudioUnitInitialize(_input)) != noErr || (rc = AudioOutputUnitStart(_input)) != noErr)
        return failed("starting it", rc);

    _inputDevice = device;
    _log.info("Sound input: %s, %.0f Hz, %u channel(s)", name.c_str(), _inputRate, (unsigned)_inputChannels);
    lock_guard<mutex> g(_nameLock);
    _inputName = name;
    return true;
}

OSStatus LineRadioMac::_prepareConverter(UInt32 most) {

    AudioStreamBasicDescription from = floatFormat(_inputRate, 1), to = {};
    to.mSampleRate = RATE;
    to.mFormatID = kAudioFormatLinearPCM;
    to.mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagsNativeEndian | kAudioFormatFlagIsPacked;
    to.mBytesPerPacket = to.mBytesPerFrame = sizeof(int16_t);
    to.mFramesPerPacket = to.mChannelsPerFrame = 1;
    to.mBitsPerChannel = 16;
    const OSStatus rc = AudioConverterNew(&from, &to, &_converter);
    if (rc != noErr)
        return rc;

    // (nothing is allocated on the real-time thread)
    _channelData.assign(_inputChannels, vector<float>(most));
    _bufferList.assign(offsetof(AudioBufferList, mBuffers) + _inputChannels * sizeof(AudioBuffer), 0);
    _mono.assign(most, 0);
    _converted.assign((size_t)(most * RATE / _inputRate) + 64, 0);
    _monoLeft = 0;
    return noErr;
}

void LineRadioMac::_closeInput() {
    if (_input) {
        AudioOutputUnitStop(_input);
        AudioUnitUninitialize(_input);
        AudioComponentInstanceDispose(_input);
        _input = nullptr;
    }
    if (_converter) {
        AudioConverterDispose(_converter);
        _converter = nullptr;
    }
    _inputDevice = kAudioObjectUnknown;
    lock_guard<mutex> g(_nameLock);
    _inputName.clear();
}

bool LineRadioMac::_openOutput(AudioDeviceID device) {

    const string name = deviceName(device);
    auto failed = [this, &name](const char* what, OSStatus rc) {
        _problem(_outputProblem, "Sound output " + name + ": " + what + " failed (" + to_string(rc) + ")");
        _closeOutput();
        return false;
    };

    _output = newUnit();
    if (!_output)
        return failed("starting CoreAudio", 0);
    OSStatus rc;
    // (the unit converts it to the device's rate, and puts it on the device's left and right)
    if ((rc = set(_output, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0, device)) != noErr ||
        (rc = set(_output, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, floatFormat(RATE, 2))) != noErr ||
        (rc = set(_output, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, 
            AURenderCallbackStruct { _onPlay, this })) != noErr)
        return failed("setting it up", rc);
    _playing = false;
    _playWaited = 0;
    _outputStalls = 0;
    if ((rc = AudioUnitInitialize(_output)) != noErr || (rc = AudioOutputUnitStart(_output)) != noErr)
        return failed("starting it", rc);

    _outputDevice = device;
    _log.info("Sound output: %s", name.c_str());
    lock_guard<mutex> g(_nameLock);
    _outputName = name;
    return true;
}

void LineRadioMac::_closeOutput() {
    if (_output) {
        AudioOutputUnitStop(_output);
        AudioUnitUninitialize(_output);
        AudioComponentInstanceDispose(_output);
        _output = nullptr;
    }
    _outputDevice = kAudioObjectUnknown;
    lock_guard<mutex> g(_nameLock);
    _outputName.clear();
}

// ===== CoreAudio's threads ===================================================
// (Nothing here may wait: no locks, no log, no memory allocation.)

OSStatus LineRadioMac::_onCapture(void* o, AudioUnitRenderActionFlags* flags, const AudioTimeStamp* ts,
    UInt32 bus, UInt32 frames, AudioBufferList*) {

    LineRadioMac& l = *(LineRadioMac*)o;
    l._inputCalls.fetch_add(1, memory_order_relaxed);
    if (frames > l._mono.size())
        return noErr;

    AudioBufferList* list = (AudioBufferList*)l._bufferList.data();
    list->mNumberBuffers = l._inputChannels;
    for (UInt32 c = 0; c < l._inputChannels; c++)
        list->mBuffers[c] = { 1, (UInt32)(frames * sizeof(float)), l._channelData[c].data() };
    const OSStatus rc = AudioUnitRender(l._input, flags, ts, bus, frames, list);
    if (rc != noErr)
        return rc;

    // The first two channels, as one. (More of them are the other inputs of an audio interface.)
    const float* a = (const float*)list->mBuffers[0].mData;
    if (l._inputChannels == 1)
        copy(a, a + frames, l._mono.begin());
    else {
        const float* b = (const float*)list->mBuffers[1].mData;
        for (UInt32 i = 0; i < frames; i++)
            l._mono[i] = (a[i] + b[i]) * 0.5f;
    }

    l._monoLeft = frames;
    UInt32 n = l._converted.size();
    AudioBufferList out = { 1, { { 1, (UInt32)(n * sizeof(int16_t)), l._converted.data() } } };
    AudioConverterFillComplexBuffer(l._converter, _feedConverter, o, &n, &out, nullptr);
    if (n > 0)
        l._captured.write(l._converted.data(), n);
    return noErr;
}

OSStatus LineRadioMac::_feedConverter(AudioConverterRef, UInt32* packets, AudioBufferList* data, 
    AudioStreamPacketDescription**, void* o) {
    LineRadioMac& l = *(LineRadioMac*)o;
    // All of it at once, and then no more until the next time
    *packets = l._monoLeft;
    data->mBuffers[0] = { 1, (UInt32)(l._monoLeft * sizeof(float)), l._mono.data() };
    if (l._monoLeft == 0)
        return NO_MORE;
    l._monoLeft = 0;
    return noErr;
}

OSStatus LineRadioMac::_onPlay(void* o, AudioUnitRenderActionFlags* flags, const AudioTimeStamp*,
    UInt32, UInt32 frames, AudioBufferList* out) {

    LineRadioMac& l = *(LineRadioMac*)o;
    l._outputCalls.fetch_add(1, memory_order_relaxed);
    float* left = (float*)out->mBuffers[0].mData;
    float* right = (float*)out->mBuffers[1].mData;

    const unsigned enough = max(PLAY_START, (unsigned)frames + BLOCK_SIZE_48K);
    unsigned waiting = l._toPlay.available();
    if (!l._keepStart && waiting > max(PLAY_MOST, enough * 2)) {
        l._toPlay.skip(waiting - enough);
        waiting = enough;
    }
    if (!l._playing && waiting > 0) {
        // (something shorter than that is played too, after the same wait)
        l._playWaited += frames;
        l._playing = waiting >= enough || l._playWaited > enough;
    }

    UInt32 done = 0;
    if (l._playing) {
        l._playWaited = 0;
        while (done < frames) {
            int16_t some[256];
            const unsigned n = min({ (unsigned)(frames - done), 256u, l._toPlay.available() });
            if (n == 0) {
                l._playing = l._keepStart = false;
                break;
            }
            l._toPlay.read(some, n);
            for (unsigned i = 0; i < n; i++)
                left[done + i] = right[done + i] = some[i] / 32768.0f;
            done += n;
        }
    }
    if (done == 0)
        *flags |= kAudioUnitRenderAction_OutputIsSilence;
    fill(left + done, left + frames, 0.0f);
    fill(right + done, right + frames, 0.0f);
    return noErr;
}

}
