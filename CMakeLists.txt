# ASL Ampersand Project
# Copyright (C) 2025, Bruce MacKinnon KC1FSZ
# Copyright (C) 2026, Patrick Perdue, N2DYI
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# ( at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program.  If not, see <https://www.gnu.org/licenses/>.
#
# Builds Ampersand for the Mac: Ampersand.app. One build is for one kind of processor;
# scripts/build-app.sh makes both and puts them together.
#
# Opus and libgsm are linked statically from AMP_DEPS, the prefix that
# scripts/build-deps.sh installs them in. Everything else is part of macOS.
cmake_minimum_required(VERSION 3.20)
set(CMAKE_OSX_DEPLOYMENT_TARGET 13.3 CACHE STRING "The oldest macOS that it runs on")
project(amp-mac C CXX OBJCXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_OBJCXX_STANDARD 23)

set(AMP_DEPS "${CMAKE_CURRENT_SOURCE_DIR}/deps" CACHE PATH
  "Where scripts/build-deps.sh installed Opus and libgsm")

# A release build is given its version (the release workflow passes the tag)
if(AMP_RELEASE_VERSION)
  add_compile_definitions(AMP_RELEASE_VERSION="${AMP_RELEASE_VERSION}")
  set(AMP_VERSION ${AMP_RELEASE_VERSION})
else()
  set(AMP_VERSION 0)
endif()

add_compile_options(-Wall -g -O2)

# ----- Resources compiled into the program ------------------------------------

find_program(XXD xxd REQUIRED)

# Turns a file into a C array called <name> (and <name>_len)
function(amp_resource target file name)
  set(out "${CMAKE_CURRENT_BINARY_DIR}/resource-${name}.c")
  add_custom_command(OUTPUT ${out}
    COMMAND ${XXD} -n ${name} -i ${file} ${out}
    DEPENDS ${file})
  target_sources(${target} PRIVATE ${out})
endfunction()

# ----- amp-mac ----------------------------------------------------------------

add_executable(amp-mac
  src/main.mm
  src/program.cpp
  src/config-handler.cpp
  src/service-thread.cpp
  src/LineRadioMac.cpp
  src/LocalAuthenticatorStd.cpp
  amp-core/src/EventLoop.cpp
  amp-core/src/Message.cpp
  amp-core/src/Line.cpp
  amp-core/src/LineRadio.cpp
  amp-core/src/LineIAX2.cpp
  amp-core/src/LineIAX2_base.cpp
  amp-core/src/PrivateNodes.cpp
  amp-core/src/LineParrot.cpp
  amp-core/src/SubAudibleDetector.cpp
  amp-core/src/ParrotSummary.cpp
  amp-core/src/WavArchive.cpp
  amp-core/src/SquelchTrim.cpp
  amp-core/src/NoiseReducer.cpp
  amp-core/src/AudioProcessing.cpp
  amp-core/src/rnnoise/rnnoise-all.c
  amp-core/src/PlaybackQueue.cpp
  amp-core/src/AudioFile.cpp
  amp-core/src/IAX2FrameFull.cpp
  amp-core/src/IAX2Util.cpp
  amp-core/src/RegisterTask.cpp
  amp-core/src/StatsTask.cpp
  amp-core/src/NodeCommands.cpp
  amp-core/src/NodeLists.cpp
  amp-core/src/Transcoder_G711_ULAW.cpp
  amp-core/src/Transcoder_SLIN_48K.cpp
  amp-core/src/Transcoder_SLIN_16K.cpp
  amp-core/src/Transcoder_SLIN_8K.cpp
  amp-core/src/Transcoder_G726.cpp
  amp-core/src/Transcoder_GSM.cpp
  amp-core/src/Transcoder_G722.cpp
  amp-core/src/Transcoder_Opus.cpp
  amp-core/src/RtcpPackets.cpp
  amp-core/src/AppAuthValidatorCurl.cpp
  amp-core/src/AppTokenSourceCurl.cpp
  amp-core/src/Bridge.cpp
  amp-core/src/BridgeLinks.cpp
  amp-core/src/BridgeTrunks.cpp
  amp-core/src/BridgeRxTimeout.cpp
  amp-core/src/BridgeBridging.cpp
  amp-core/src/BridgeCall.cpp
  amp-core/src/BridgeIn.cpp
  amp-core/src/BridgeOut.cpp
  amp-core/src/NodeDatabase.cpp
  amp-core/src/FileRefresher.cpp
  amp-core/src/CallCountries.cpp
  amp-core/src/CallerLanguages.cpp
  amp-core/src/LinksFile.cpp
  amp-core/src/HubActions.cpp
  amp-core/src/ProgramUtils.cpp
  amp-core/src/Resampler.cpp
  amp-core/src/ConfigPoller.cpp
  amp-core/src/MultiRouter.cpp
  amp-core/src/WebUi.cpp
  amp-core/src/WebUi_2.cpp
  amp-core/src/ThreadUtil.cpp
  amp-core/src/TraceLog.cpp
  amp-core/src/KerchunkFilter.cpp
  amp-core/src/TTSServiceSimple.cpp
  amp-core/src/SpeechService.cpp
  amp-core/src/SpeechEnginesApple.mm
  amp-core/src/Loudness.cpp
  kc1fsz-tools-cpp/src/Common.cpp
  kc1fsz-tools-cpp/src/NetUtils.cpp
  kc1fsz-tools-cpp/src/DTMFDetector2.cpp
  kc1fsz-tools-cpp/src/MicroDNS.cpp
  kc1fsz-tools-cpp/src/StdPollTimer.cpp
  kc1fsz-tools-cpp/src/fixed_math.cpp
  kc1fsz-tools-cpp/src/TaggedBuffer.cpp
  kc1fsz-tools-cpp/src/StateMachine.cpp
  kc1fsz-tools-cpp/src/linux/StdClock.cpp
  kc1fsz-tools-cpp/src/linux/StdClock2.cpp
  kc1fsz-tools-cpp/src/linux/FileUtils.cpp
  kc1fsz-tools-cpp/src/md5/md5c.c
  itu-g711-codec/src/codec.cpp
  itu-g711-codec/src/Plc.cpp
  cmsis-dsp-mock/src/main.cpp
  cmsis-dsp-mock/src/main-float.cpp
  kc1fsz-sdrc/sw/src/TestToneGenerator.cpp
  kc1fsz-sdrc/sw/src/IDToneGenerator.cpp
  kc1fsz-sdrc/sw/src/CourtesyToneGenerator.cpp
  kc1fsz-sdrc/sw/src/Tx.cpp
  kc1fsz-sdrc/sw/src/TxControl.cpp
  ed25519/src/add_scalar.c
  ed25519/src/ge.c
  ed25519/src/keypair.c
  ed25519/src/seed.c
  ed25519/src/sign.c
  ed25519/src/fe.c
  ed25519/src/key_exchange.c
  ed25519/src/sc.c
  ed25519/src/sha512.c
  ed25519/src/verify.c
  g726-codec/src/g711.c
  g726-codec/src/g72x.c
  g726-codec/src/g726_32.c
  libg722/g722_encode.c
  libg722/g722_decode.c
  base64.c/base64.c
)
set_target_properties(amp-mac PROPERTIES OUTPUT_NAME Ampersand MACOSX_BUNDLE ON
  MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/src/Info.plist.in)
set_source_files_properties(src/main.mm amp-core/src/SpeechEnginesApple.mm PROPERTIES
  COMPILE_OPTIONS -fobjc-arc)

amp_resource(amp-mac ${CMAKE_CURRENT_SOURCE_DIR}/amp-core/www/index.html _amp_core_www_index_html)
amp_resource(amp-mac ${CMAKE_CURRENT_SOURCE_DIR}/amp-core/www/config.html _amp_core_www_config_html)
amp_resource(amp-mac ${CMAKE_CURRENT_SOURCE_DIR}/amp-core/www/main.css _amp_core_www_main_css)
amp_resource(amp-mac ${CMAKE_CURRENT_SOURCE_DIR}/amp-core/www/log.html _amp_core_www_log_html)
amp_resource(amp-mac ${CMAKE_CURRENT_SOURCE_DIR}/amp-core/www/audio-presets.json _amp_core_www_audio_presets_json)
# The audio clips are already C arrays
file(GLOB AMP_CLIPS ${CMAKE_CURRENT_SOURCE_DIR}/amp-core/clips/resource_amp_core_clips_*.c)
target_sources(amp-mac PRIVATE ${AMP_CLIPS})

target_include_directories(amp-mac PRIVATE
  src
  include
  ${CMAKE_CURRENT_BINARY_DIR}
  ${AMP_DEPS}/include
  kc1fsz-tools-cpp/include
  itu-g711-codec/src
  cmsis-dsp-mock/include
  amp-core/src
  amp-core/include
  kc1fsz-sdrc/sw/include
  kc1fsz-sdrc/sw/src
  ed25519/src
  json/include
  cpp-httplib
  argparse/include
  g726-codec/src
  libg722
  base64.c
)

target_link_directories(amp-mac PRIVATE ${AMP_DEPS}/lib)
find_package(CURL REQUIRED)
target_link_libraries(amp-mac PRIVATE CURL::libcurl opus gsm
  "-framework Cocoa" "-framework AVFoundation" "-framework AudioToolbox" "-framework CoreAudio")

# ----- Test (not built by default) --------------------------------------------

add_executable(line-test EXCLUDE_FROM_ALL
  src/tests/line-test.cpp
  src/LineRadioMac.cpp
  amp-core/src/Message.cpp
  amp-core/src/Line.cpp
  amp-core/src/LineRadio.cpp
  amp-core/src/IAX2Util.cpp
  amp-core/src/Resampler.cpp
  amp-core/src/Transcoder_SLIN_48K.cpp
  amp-core/src/ThreadUtil.cpp
  kc1fsz-tools-cpp/src/Common.cpp
  kc1fsz-tools-cpp/src/DTMFDetector2.cpp
  kc1fsz-tools-cpp/src/StateMachine.cpp
  kc1fsz-tools-cpp/src/linux/StdClock2.cpp
  itu-g711-codec/src/codec.cpp
  cmsis-dsp-mock/src/main.cpp
  cmsis-dsp-mock/src/main-float.cpp
)
get_target_property(AMP_INCLUDES amp-mac INCLUDE_DIRECTORIES)
target_include_directories(line-test PRIVATE ${AMP_INCLUDES})
target_link_libraries(line-test PRIVATE "-framework AudioToolbox" "-framework CoreAudio" "-framework CoreFoundation")
