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
#pragma once

#include <string>

struct Options {
    std::string cfgFileName, uiPwd, callNode;
    int uiPort = 8080, iaxPort = 0;
    bool uiPortGiven = false, trace = false, capture = false, console = false;
};

/** Ends the program for --help, --version and mistakes */
Options parseOptions(int argc, const char** argv);

/** 
 * Runs Ampersand, and never returns. It needs a big stack, and the program's main thread 
 * has to run its run loop meanwhile (for the speech).
 */
void runProgram(const Options& options);

// All of these are for any thread

/** The user's answer: until then the microphone isn't opened */
void setMicrophonePermission(bool allowed);
/** The devices in use, or empty */
std::string soundInputName();
std::string soundOutputName();
/** They are closed while they aren't needed (nothing connected) */
bool soundInputWanted();
bool soundOutputWanted();
const char* programVersion();
/** Where the settings are kept, unless --config says otherwise */
std::string defaultFolder();
std::string logFile();
