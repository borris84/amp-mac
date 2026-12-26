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
#pragma once

#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>
#include <dispatch/dispatch.h>

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "LineRadio.h"
#include "SampleRing.h"

namespace kc1fsz {

/**
 * The Mac's sound devices (CoreAudio) in place of a radio: the default input and
 * output, whatever they are, also when they change while this runs.
 *
 * CoreAudio takes and gives audio on its own real-time threads. Two rings of samples 
 * are all that those share with the main thread. The devices are opened and closed on 
 * a queue of their own, since that can take a while.
 *
 * They are only open while they are needed: both of them while a node is connected or 
 * the PTT is pressed (DTMF commands and the parrot work without a connection), the 
 * output also while something is played, and for a few seconds after that.
 */
class LineRadioMac : public LineRadio {
public:

    LineRadioMac(Log&, Clock&, MessageConsumer& consumer, unsigned busId, unsigned callId,
        unsigned destBusId, unsigned destCallId, unsigned signalDestLineId, 
        unsigned networkDestLineId);
    ~LineRadioMac();

    int open(const char* deviceName, const char* hidName, bool echo = false, 
        float echoGainDb = 0.0);    
    void close();

    /** The microphone isn't touched until the user has allowed it (any thread) */
    void setMicrophoneAllowed();

    /** Tells whether any node is connected (called on the main thread) */
    void setConnectedCheck(std::function<bool()> f) { _connected = f; }

    /** Whether the devices are needed now: if not, they are closed (any thread) */
    bool isInputWanted() const { return _inputWanted.load(); }
    bool isOutputWanted() const { return _outputWanted.load(); }

    /** The names of the devices in use, or empty (any thread) */
    std::string getInputName();
    std::string getOutputName();

    // ----- Runnable ---------------------------------------------------------

    bool run2();

protected:

    LineRadio::PlayStatus _playPCM48k(int16_t* pcm48k_2, unsigned blockSize);

private:

    static OSStatus _onCapture(void* o, AudioUnitRenderActionFlags* flags, const AudioTimeStamp* ts,
        UInt32 bus, UInt32 frames, AudioBufferList*);
    static OSStatus _onPlay(void* o, AudioUnitRenderActionFlags* flags, const AudioTimeStamp* ts,
        UInt32 bus, UInt32 frames, AudioBufferList* out);
    static OSStatus _feedConverter(AudioConverterRef, UInt32* packets, AudioBufferList* data, 
        AudioStreamPacketDescription**, void* o);
    static OSStatus _onDeviceChange(AudioObjectID, UInt32, const AudioObjectPropertyAddress*, void* o);

    /** Decides whether the devices are needed (main thread) */
    void _updateWanted();

    // All of these on _queue
    void _check();
    bool _openInput(AudioDeviceID device);
    /** From the input (_inputRate, _inputChannels), at most this many samples at a time, to 48K mono */
    OSStatus _prepareConverter(UInt32 most);
    void _closeInput();
    bool _openOutput(AudioDeviceID device);
    void _closeOutput();
    /** Logs a problem once, until it is another one */
    void _problem(std::string& last, const std::string& now);

    // Main thread
    std::function<bool()> _connected;
    uint32_t _inputNeededMs = 0, _outputNeededMs = 0, _playedMs = 0;
    bool _played = false;
    // Set on the main thread
    std::atomic<bool> _inputWanted { false }, _outputWanted { false };

    dispatch_queue_t _queue;
    dispatch_source_t _timer;
    bool _off = false;
    bool _micAllowed = false;
    std::string _inputProblem, _outputProblem;

    AudioUnit _input = nullptr;
    AudioDeviceID _inputDevice = kAudioObjectUnknown;
    double _inputRate = 0;
    UInt32 _inputChannels = 0;
    uint32_t _inputCallsSeen = 0;
    unsigned _inputStalls = 0;
    std::atomic<uint32_t> _inputCalls { 0 };

    AudioUnit _output = nullptr;
    AudioDeviceID _outputDevice = kAudioObjectUnknown;
    uint32_t _outputCallsSeen = 0;
    unsigned _outputStalls = 0;
    // The output is closed because it wasn't needed (not because of a problem)
    bool _outputIdle = true;
    std::atomic<uint32_t> _outputCalls { 0 };

    std::mutex _nameLock;
    std::string _inputName, _outputName;

    // Only for the capture thread while the input is open
    AudioConverterRef _converter = nullptr;
    std::vector<std::vector<float>> _channelData;
    std::vector<uint8_t> _bufferList;
    std::vector<float> _mono;
    std::vector<int16_t> _converted;
    UInt32 _monoLeft = 0;

    // Only for the playing thread while the output is open
    bool _playing = false;
    unsigned _playWaited = 0;
    // What came while the output was being opened is played, however much it is
    bool _keepStart = false;

    // 48K mono, half a second each
    SampleRing<32768> _captured, _toPlay;
};

}
