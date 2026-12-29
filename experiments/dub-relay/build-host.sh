#!/bin/bash
set -eu
: "${SDK:?point SDK to JUCE modules/juce_audio_processors_headless/format_types/VST3_SDK}"
here=$(cd "$(dirname "$0")" && pwd)
dest=$PWD
cd "$SDK"
c++ -std=c++20 -O1 -DNDEBUG -DRELEASE=1 -I. "$here/probe.cpp" \
 pluginterfaces/base/{funknown,coreiids,ustring}.cpp public.sdk/source/vst/vstinitiids.cpp \
 public.sdk/source/vst/hosting/{hostclasses,pluginterfacesupport}.cpp \
 public.sdk/source/vst/utility/stringconvert.cpp public.sdk/source/common/commonstringconvert.cpp \
 -o "$dest/host-probe" -ldl -pthread
