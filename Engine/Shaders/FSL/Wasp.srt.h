// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
//
// Shader resource table of the mesh pass, shared by the FSL shaders and the
// C++ backend (SRT_SET_DESC / SRT_RES_IDX). One PerBatch set per texture; the
// sampler is one of TheForge's static samplers (gSamplerAnisotropic).
#pragma once

BEGIN_SRT_NO_AB(WaspSrt)
    BEGIN_SRT_SET(PerBatch)
        DECL_TEXTURE(PerBatch, Tex2D(float4), gBaseTexture)
    END_SRT_SET(PerBatch)
END_SRT(WaspSrt)
