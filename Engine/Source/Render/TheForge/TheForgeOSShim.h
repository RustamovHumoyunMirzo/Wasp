// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 The Wasp Authors
#pragma once

// Returns and clears the ResetType bits TheForge requested via requestReset()
// (for example RESET_TYPE_DEVICE_LOST). 0 when nothing is pending.
unsigned waspTakeForgeResetRequest();
