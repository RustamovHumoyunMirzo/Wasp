# 0006: License: GPL-3.0-or-later

- Status: accepted
- Date: 2026-12-12

## Context
The project owner chose the GNU GPL version 3 for Wasp.

## Decision
- Wasp is licensed under **GPL-3.0-or-later** (`LICENSE` holds the official FSF text).
  "Or later" follows the FSF's recommended notice. Switching to `GPL-3.0-only`
  means changing the SPDX identifiers and this ADR.
- Each file carries an SPDX header (`SPDX-License-Identifier`,
  `SPDX-FileCopyrightText: 2026 The Wasp Authors`).
- Dependencies must be GPLv3-compatible and are listed in `Docs/ThirdParty.md`.

## Consequences
- **Games are combined works.** A game that links `Wasp3D` (shared or static), and
  script plugins built against the C ABI, must themselves be distributed under
  GPLv3-compatible terms, with source available. This is a deliberate trade-off.
  If proprietary games should ever be allowed, the options are LGPL-3.0 for the
  runtime, a GPL linking exception, or dual licensing. Any of these requires the
  copyright holders to agree, which is easier to arrange early.
- **iOS App Store:** Apple's terms of use add restrictions that are widely held
  to conflict with GPLv3. App Store distribution of Wasp games on iOS is legally
  risky without an additional permission from all copyright holders (see
  Docs/Architecture/Platforms.md). The iOS runtime remains a supported technical
  target.
- **Contributors:** contributions are accepted under the same license. If
  relicensing may be needed later, consider a CLA or DCO now.
- Apache-2.0 (TheForge) is compatible with GPLv3, so the combination is fine.
