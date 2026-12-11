// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once
#include <Wasp3D/Scene/ObjectRef.h>

namespace wasp {

struct AudioEmitterData {
    std::string clip; // asset path
    f32 volume = 1.f;
    f32 pitch = 1.f;
    bool loop = false;
    bool spatial = true;
    bool playOnStart = false;
    bool playing = false; // read-only, transient (driven by the audio system)
};

class WASP_API AudioEmitter : public ObjectRef {
public:
    static constexpr const char* kTypeName = "AudioEmitter";
    using Data = AudioEmitterData;
    using ObjectRef::ObjectRef;

    Data& Native() const { return NativeAs<Data>(); }

    void Play() const;
    void Stop() const;
    bool IsPlaying() const { return Native().playing; }
};

} // namespace wasp
