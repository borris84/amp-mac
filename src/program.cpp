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
 *
 *
 * What runs Ampersand on the Mac, apart from the app itself (main.mm). It is put 
 * together like amp-server (see its main.cpp), with the Mac's sound devices 
 * (CoreAudio) in place of the USB radio interface, and the PTT button on the web page 
 * in place of a COS signal.
 */
#include <atomic>
#include <cstring>
#include <iostream>
#include <fstream>
#include <filesystem>
#include <thread>
#include <vector>

// 3rd party HTTP/HTTPS client
#include <curl/curl.h>
// 3rd party command-line parser
#include <argparse/argparse.hpp>

#include "kc1fsz-tools/Log.h"
#include "kc1fsz-tools/linux/StdClock2.h"
#include "kc1fsz-tools/MTLog3.h"
#include "kc1fsz-tools/threadsafequeue2.h"
#include "kc1fsz-tools/copyableatomic.h"
#include "kc1fsz-tools/CircularBuffer2.h"
#include "kc1fsz-tools/CircularBuffer2Locked.h"

// amp-core
#include "TraceLog.h"
#include "EventLoop.h"
#include "ThreadUtil.h"
#include "MultiRouter.h"
#include "LineIAX2.h"
#include "AppAuthValidatorCurl.h"
#include "AppTokenSourceCurl.h"
#include "LinksFile.h"
#include "HubActions.h"
#include "BridgeNodeActions.h"
#include "Bridge.h"
#include "BridgeCall.h"
#include "StatsCounters.h"
#include "WebUi.h"
#include "AudioProcessing.h"
#include "ConfigPoller.h"
#include "TimerTask.h"
#include "QueueConsumer.h"
#include "Message.h"
#include "NodeDatabase.h"
#include "TTSServiceSimple.h"
#include "SpeechService.h"

// amp-mac
#include "program.h"
#include "service-thread.h"
#include "config-handler.h"
#include "LineRadioMac.h"
#include "LocalRegistryStd.h"
#include "LocalAuthenticatorStd.h"

#define MAX_CALLS (8)

// Line IDs
#define LINE_ID_IAX (1)
#define LINE_ID_RADIO (2)
#define LINE_ID_BRIDGE (10)
#define LINE_ID_STATS (12)
#define LINE_ID_TTS_SIMPLE (19)
#define LINE_ID_SPEECH (20)
#define LINE_ID_SIGNAL_OUT (31)

using namespace std;
using namespace kc1fsz;

/** 
 * The log, also as a file: an app has no console. The one before is kept (.old), and
 * so is the first part of one that gets too long.
 */
class LogFile {
public:
    LogFile(const string& path) : _path(path) {
        error_code ec;
        filesystem::create_directories(filesystem::path(path).parent_path(), ec);
        _start();
    }
    void write(const char* sev, const char* dt, const char* msg) {
        if (_size > 20 * 1024 * 1024)
            _start();
        _out << sev << " " << dt << " " << msg << endl;
        _size += strlen(msg) + 30;
    }
private:
    void _start() {
        _out.close();
        error_code ec;
        filesystem::rename(_path, _path + ".old", ec);
        _out.clear();
        _out.open(_path, ios::trunc);
        _size = 0;
    }
    const string _path;
    ofstream _out;
    size_t _size = 0;
};

// A release build is given its version (cmake -DAMP_RELEASE_VERSION=...)
#ifdef AMP_RELEASE_VERSION
static const char* VERSION = AMP_RELEASE_VERSION;
#else
static const char* VERSION = "development";
#endif
static const char* PUBLIC_USER = "radio";

// These are potentially large structures, so they are kept off the stack
static amp::BridgeCall callBank[MAX_CALLS];
static LineIAX2::Call iaxCallBank[MAX_CALLS];
// What is reported to the ASL stats server. Shared with the service thread.
static amp::StatsCounters statsCounters;
// Space for holding a bit of log history for the log page of the web UI
static char logBufferSpace[80 * 2048];

// The answer to the question about the microphone: 0 (none yet), 1 (yes) or -1 (no)
static std::atomic<int> microphone { 0 };
static std::atomic<LineRadioMac*> radio { nullptr };

const char* programVersion() {
    return VERSION;
}

void setMicrophonePermission(bool allowed) {
    microphone.store(allowed ? 1 : -1);
}

std::string soundInputName() {
    LineRadioMac* r = radio.load();
    return r ? r->getInputName() : std::string();
}

std::string soundOutputName() {
    LineRadioMac* r = radio.load();
    return r ? r->getOutputName() : std::string();
}

bool soundInputWanted() {
    LineRadioMac* r = radio.load();
    return r && r->isInputWanted();
}

bool soundOutputWanted() {
    LineRadioMac* r = radio.load();
    return r && r->isOutputWanted();
}

std::string defaultFolder() {
    const char* home = getenv("HOME");
    return string(home ? home : ".") + "/Library/Application Support/Ampersand";
}

std::string logFile() {
    const char* home = getenv("HOME");
    return string(home ? home : ".") + "/Library/Logs/Ampersand/Ampersand.log";
}

Options parseOptions(int argc, const char** argv) {

    Options o;
    argparse::ArgumentParser program("Ampersand", VERSION);
    program.add_argument("--config")
        .help("Name of configuration file")
        .default_value(defaultFolder() + "/amp-mac.json")
        .store_into(o.cfgFileName);
    program.add_argument("--httpport")
        .store_into(o.uiPort)
        .default_value(8080)
        .help("Port number for HTTP UI server");
    program.add_argument("--httppwd")
        .help("Password for HTTP UI/API authentication")
        .store_into(o.uiPwd);
    program.add_argument("--trace")
        .help("Turn on network tracing")
        .default_value(false)
        .implicit_value(true);
    program.add_argument("--capture")
        .help("Turn on network capture")
        .default_value(false)
        .implicit_value(true);
    program.add_argument("--iaxport")
        .store_into(o.iaxPort)
        .default_value(0)
        .help("IAX port, overrides the configuration");
    program.add_argument("--callnode")
        .help("Node to call immediately")
        .store_into(o.callNode);
    program.add_argument("--console")
        .help("No window: just the log, in the Terminal")
        .default_value(false)
        .implicit_value(true);
    try {
        program.parse_args(argc, argv);
    } catch (const std::exception& err) {
        std::cerr << "Argument error: " << err.what() << std::endl;
        std::exit(-2);
    }
    o.uiPortGiven = program.is_used("--httpport");
    o.trace = program["--trace"] == true;
    o.capture = program["--capture"] == true;
    o.console = program["--console"] == true;
    return o;
}

void runProgram(const Options& options) {

    const string& cfgFileName = options.cfgFileName;
    amp::setThreadName("amp-mac");

    // The log page of the web UI shows what is kept here
    CircularBuffer2 logBuffer(logBufferSpace, sizeof(logBufferSpace), sizeof(amp::LogEntry));
    CircularBuffer2Locked lockedLogBuffer(logBuffer);
    unsigned logSeq = 1;

    LogFile file(logFile());
    MTLog3 log([&logBuffer, &logSeq, &file](const char* sev, const char* dt, const char* msg) {
        std::cout << sev << " " << dt << " " << msg << std::endl;
        file.write(sev, dt, msg);
        amp::LogEntry entry;
        entry.seq = logSeq++;
        snprintf(entry.text, sizeof(entry.text), "%s %s %s", sev, dt, msg);
        logBuffer.push(&entry, sizeof(amp::LogEntry));
    });

    log.info("AMP Mac");
    log.info("Powered by the Ampersand ASL Project https://github.com/Ampersand-ASL");
    log.info("Copyright (C) 2026, Bruce MacKinnon KC1FSZ");
    log.info("Copyright (C) 2026, Patrick Perdue, N2DYI");
    log.info("Version %s", VERSION);
    log.info("----------------------------------------------------------------------");

    // libcurl
    CURLcode res = curl_global_init(CURL_GLOBAL_ALL);
    if (res) {
        log.error("Libcurl failed to initialize %d", res);
        std::exit(-1);
    }

    // A monotonic clock
    StdClock2 clock;

    // A special log used for tracing/performance analysis
    const unsigned traceLogDataLen = 1024;
    static std::string traceLogData[traceLogDataLen];
    TraceLog traceLog(clock, traceLogData, traceLogDataLen);

    log.info("Using configuration file %s", cfgFileName.c_str());

    // A starting configuration the first time (the defaults fill in the rest)
    if (!filesystem::exists(cfgFileName)) {
        log.info("Creating default configuration");
        error_code ec;
        filesystem::create_directories(filesystem::path(cfgFileName).parent_path(), ec);
        ofstream cfg(cfgFileName);
        if (cfg.is_open())
            cfg << "{}" << endl;
        else {
            log.error("Unable to create default configuration");
            std::exit(-3);
        }
    }

    // This installation's client ID for AllStarLink App Authentication (app login):
    // made once and kept in the configuration
    {
        json c = json::object();
        try {
            ifstream in(cfgFileName);
            c = json::parse(in);
        } catch (std::exception&) {
        }
        if (c.is_object() && !(c.contains("appClientId") && c["appClientId"].is_string() &&
            AppTokenSourceCurl::validClientId(c["appClientId"].get<std::string>()))) {
            c["appClientId"] = AppTokenSourceCurl::newClientId();
            ofstream out(cfgFileName);
            if (out.is_open())
                out << c.dump(4, ' ', false, nlohmann::json::error_handler_t::replace) << endl;
            else
                log.error("Unable to save the app client ID");
        }
    }

    // A queue used by other threads to pass messages into the main thread's router
    threadsafequeue2<MessageCarrier> respQueue;
    QueueConsumer respQueueConsumer(respQueue);

    // The router (aka "bus") that passes Message objects between everything else
    MultiRouter router(respQueue);

    // Messages for the service thread
    threadsafequeue2<MessageCarrier> serviceThreadReqQueue;
    QueueConsumer serviceThreadReqQueueConsumer(serviceThreadReqQueue);
    router.addRoute(&serviceThreadReqQueueConsumer, LINE_ID_STATS);

    // The service thread handles the things that aren't time-sensitive:
    // registration, stats, etc.
    std::thread serviceThread(amp::serviceThread, &cfgFileName, &log, VERSION,
        &statsCounters, &serviceThreadReqQueue);

    // The Bridge is the audio conference. The Lines connect to it.
    amp::Bridge bridge10(log, traceLog, clock, router, amp::BridgeCall::Mode::NORMAL,
        LINE_ID_BRIDGE, LINE_ID_SPEECH, 0, 0, LINE_ID_IAX, LINE_ID_STATS, LINE_ID_TTS_SIMPLE,
        callBank, MAX_CALLS);
    router.addRoute(&bridge10, LINE_ID_BRIDGE);
    bridge10.setStats(&statsCounters);

    // The delay of what comes in from the network, which gives late frames time to get here
    const char* jitterMin = getenv("AMP_JITTER_MIN_MS");
    const char* jitterMax = getenv("AMP_JITTER_MAX_MS");
    const int jitterMinMs = std::clamp(jitterMin && *jitterMin ? atoi(jitterMin) : 40, 20, 500);
    const int jitterMaxMs = std::clamp(jitterMax && *jitterMax ? atoi(jitterMax) : 200, jitterMinMs, 500);
    bridge10.setJitterBuffer(jitterMinMs, jitterMaxMs);
    log.info("Jitter buffer %d to %d ms", jitterMinMs, jitterMaxMs);

    // Permanent links (the main page, as ilink 13/12/11): kept in a file next to 
    // the configuration, dialed at the start and again whenever they drop. The
    // link functions are run on the main thread.
    amp::HubActions linkActions;
    bridge10.setActions(&linkActions);
    amp::LinksFile links;
    {
        const char* env = getenv("AMP_LINKS_FILE");
        const string file = env && env[0] ? string(env) : 
            (filesystem::path(cfgFileName).parent_path() / "amp-mac-links.json").string();
        string err;
        if (!links.load(file, err))
            log.error("Links file not loaded: %s", err.c_str());
        else if (!links.all().empty())
            log.info("%u permanent link(s) from %s", (unsigned)links.all().size(), file.c_str());
        bridge10.setLinks(&links);
    }

    // AllStarLink's list of nodes (fetched once a day), so that *3 and a node number is 
    // dialed with its last digit
    amp::NodeDatabase nodeList(log);
    {
        const char* file = getenv("AMP_ASTDB_FILE");
        const char* url = getenv("AMP_ASTDB_URL");
        nodeList.start(file && file[0] ? string(file) : 
            (filesystem::path(cfgFileName).parent_path() / "amp-mac-nodes.txt").string(), 
            url ? (strcmp(url, "OFF") == 0 ? "" : url) : "https://allmondb.allstarlink.org/");
        bridge10.setDialList(&nodeList);
    }
    amp::BridgeNodeActions nodeActions(bridge10, linkActions);

    // The Mac's sound devices
    LineRadioMac radio2(log, clock, router, LINE_ID_RADIO, 1, LINE_ID_BRIDGE,
        Message::UNKNOWN_CALL_ID, LINE_ID_SIGNAL_OUT, LINE_ID_IAX);
    router.addRoute(&radio2, LINE_ID_RADIO);
    // What the microphone hears is never sent on over -2 dBFS. This is a protection: there 
    // is no setting for it on purpose.
    radio2.setCaptureLimiter(-2.0f);
    // The audio processing: off until it is turned on. (No emphasis or PL filter: there is no radio.)
    amp::AudioProcessing audio(false);
    radio2.setAudio(&audio);
    bridge10.setRadioAudio(&audio);
    // Which courtesy tone plays depends on whether anything is linked
    radio2.setLinkCounter([&bridge10]() { return bridge10.getCallCount(LINE_ID_IAX); });
    radio2.setListenerCounter([&bridge10]() { return bridge10.getListenerCount(LINE_ID_IAX); });
    // The devices are only open while they are needed
    radio2.setConnectedCheck([&bridge10]() { return bridge10.getCallCount(LINE_ID_IAX) > 0; });
    radio.store(&radio2);
    // The microphone is opened when the user has allowed it
    int microphoneSeen = 0;
    TimerTask microphoneTask(log, clock, 1, [&log, &radio2, &microphoneSeen]() {
        const int now = microphone.load();
        if (now == microphoneSeen)
            return;
        microphoneSeen = now;
        if (now == 1)
            radio2.setMicrophoneAllowed();
        else
            log.error("Ampersand isn't allowed to use the microphone, so nobody can hear you: allow it in "
                "System Settings > Privacy & Security > Microphone, and start Ampersand again");
    });

    // The IAX2 network connection
    LocalRegistryStd locReg;
    LocalAuthenticatorStd locAuth(log);
    // Validates ASL App Authentication tokens (enabled by the "appAuth" setting)
    AppAuthValidatorCurl appAuthValidator(log);
    // Gets the tokens for calls made as an app (app login, the "loginMode" setting)
    AppTokenSourceCurl appTokenSource(log);
    LineIAX2 iax2Channel1(log, traceLog, clock, LINE_ID_IAX, router, 0, 0, &locReg,
        &locAuth, LINE_ID_BRIDGE, PUBLIC_USER, iaxCallBank, MAX_CALLS);
    router.addRoute(&iax2Channel1, LINE_ID_IAX);
    if (options.trace)
        iax2Channel1.setTrace(true);
    if (options.capture)
        iax2Channel1.setCapture(true);
    // (No pokes out to 61057 to keep a firewall hole open: that node is gone. Pokes
    // from others are still answered.)
    iax2Channel1.setDirectedPokeEnabled(true);

    // The HTTP server for the UI
    amp::WebUi webUi(log, clock, options.uiPort, LINE_ID_IAX, LINE_ID_RADIO,
        cfgFileName.c_str(), VERSION, traceLog);
    // The WebUi watches all traffic for the things it shows
    router.addRoute(&webUi, MultiRouter::BROADCAST);
    webUi.setUiPWd(options.uiPwd);
    // The permanent links on the page, and its Disconnect All (as ilink 6)
    webUi.setActions(&nodeActions);
    webUi.setAudio(&audio);
    webUi.setSpeech(amp::SpeechService::engines, 
        [](const json& settings, const string& text, string& err) {
            vector<int16_t> pcm;
            if (!amp::SpeechService::speak(amp::SpeechService::parse(settings), text, pcm, err))
                return string();
            return amp::SpeechService::wav48k(pcm);
        });

    // What the bridge has to say, by a Mac voice (speechEnable)
    amp::SpeechService speech(log, respQueueConsumer);
    router.addRoute(&speech, LINE_ID_SPEECH);
    speech.start();

    std::thread webUiThread(amp::WebUi::uiThread, &webUi, &respQueueConsumer,
        &lockedLogBuffer);

    // Watches the configuration file and applies changes on the main thread
    amp::ConfigPoller cfgPoller(log, cfgFileName.c_str(),
        [&log, &webUi, &iax2Channel1, &appAuthValidator, &appTokenSource, &locAuth, &radio2, 
            &bridge10, &speech, &options]
        (const json& cfg) {
            log.info("Configuration change detected");
            // (the node number, or the call sign in app login mode)
            statsCounters.setNodeNumber(amp::WebUi::localIdentity(cfg));
            try {
                amp::configHandler(log, cfg, webUi, iax2Channel1, appAuthValidator, appTokenSource, locAuth,
                    radio2, bridge10, options.iaxPort);
            }
            catch (json::exception& ex) {
                log.error("Failed to process configuration change %s", ex.what());
            }
            catch (std::exception& ex) {
                log.error("Failed to process configuration change %s", ex.what());
            }
            const amp::SpeechService::Settings s = amp::SpeechService::parse(cfg);
            speech.setSettings(s);
            using Names = amp::Bridge::RadioSpeech::Names;
            bridge10.setRadioSpeech({ .on = s.on, .all = s.all, .network = s.network, .hold = s.hold, .messages = s.messages,
                .duckDb = (float)s.duck, 
                .names = s.names == "both" ? Names::BOTH : s.names == "call" ? Names::CALL : Names::NODE });
        },
        // Called once at the start
        [&iax2Channel1, &options](const json& cfgDoc) {
            const string localNode = amp::WebUi::localIdentity(cfgDoc);
            // A node given on the command line is called right away
            if (!localNode.empty() && !options.callNode.empty())
                iax2Channel1.call(localNode.c_str(), options.callNode.c_str());
        }
    );

    cfgPoller.setAudioCb([&webUi, &audio](const json& cfg) {
        webUi.setConfig(cfg);
        audio.apply(cfg);
    });

    // Passes the bridge's status to the web UI (at least every 10 seconds)
    amp::BridgeStatusDocPoller statusPoller(log, clock, bridge10, 10 * 1000,
        [&webUi](const json& statusDoc) {
            webUi.setBridgeStatus(statusDoc);
        }
    );

    TTSServiceSimple ttsSimple19(log, clock, router, LINE_ID_TTS_SIMPLE, LINE_ID_BRIDGE);
    router.addRoute(&ttsSimple19, LINE_ID_TTS_SIMPLE);

    // Everything that runs on this thread
    vector<Runnable2*> tasks = { &bridge10, &radio2, &iax2Channel1, &webUi, &cfgPoller,
        &statusPoller, &ttsSimple19, &microphoneTask, &router };
    EventLoop::run(log, clock, 0, 0, tasks.data(), tasks.size(), nullptr, true);

    std::exit(0);
}
