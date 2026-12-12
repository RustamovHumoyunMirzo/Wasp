// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
//
// Shader resource table of the mesh pass, shared by the FSL shaders and the
// C++ backend (SRT_SET_DESC / SRT_RES_IDX). One PerBatch set per material
// (its five maps, in the order of MaterialMap in
// Engine/Source/Render/RenderResources.h) and one Persistent set per sampler
// setting (TheForge's root signature holds samplers in the Persistent set only).
#pragma once

BEGIN_SRT_NO_AB(WaspSrt)
    BEGIN_SRT_SET(Persistent)
        // Unused by the shaders: TheForge's D3D12 backend gives a set its own
        // sampler table only when the set also holds a view.
        DECL_TEXTURE(Persistent, Tex2D(float4), gSamplerSetPad)
        DECL_SAMPLER(Persistent, SamplerState, gMaterialSampler)
    END_SRT_SET(Persistent)
    BEGIN_SRT_SET(PerBatch)
        DECL_TEXTURE(PerBatch, Tex2D(float4), gBaseTexture)
        DECL_TEXTURE(PerBatch, Tex2D(float4), gMetallicRoughnessTexture)
        DECL_TEXTURE(PerBatch, Tex2D(float4), gNormalTexture)
        DECL_TEXTURE(PerBatch, Tex2D(float4), gOcclusionTexture)
        DECL_TEXTURE(PerBatch, Tex2D(float4), gEmissiveTexture)
    END_SRT_SET(PerBatch)
END_SRT(WaspSrt)
