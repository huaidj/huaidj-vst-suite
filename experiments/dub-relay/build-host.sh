#!/bin/bash
set -eu
: "${SDK:?point SDK to JUCE modules/juce_audio_processors_headless/format_types/VST3_SDK}"
here=$(cd "$(dirname "$0")" && pwd)
# JUCE's macOS client defines Point before including the step helper.
# Fail on any token expansion, even when building the Linux test host.
plain=$(c++ -E -P -x c++ "$here/DubSteps.inc")
mac=$(c++ -E -P -x c++ -DPoint=juce::Point "$here/DubSteps.inc")
if [[ "$plain" != "$mac" ]]; then
  echo "DubSteps.inc collides with JUCE's macOS Point macro" >&2
  exit 1
fi
dest=$PWD
cd "$SDK"
c++ -std=c++20 -O1 -DNDEBUG -DRELEASE=1 -I. "$here/probe.cpp" \
 pluginterfaces/base/{funknown,coreiids,ustring}.cpp public.sdk/source/vst/vstinitiids.cpp \
 public.sdk/source/vst/hosting/{hostclasses,pluginterfacesupport}.cpp \
 public.sdk/source/vst/utility/stringconvert.cpp public.sdk/source/common/commonstringconvert.cpp \
 -o "$dest/host-probe" -ldl -pthread
