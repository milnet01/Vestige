// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file settings_migration.h
/// @brief Schema migration chain for Phase 10 settings.
///
/// A newer engine may add or rename settings fields. Files written
/// by an older build carry `schemaVersion: N` at the root; on load
/// we run `migrate(j)` which walks the chain of per-version
/// functions until `j["schemaVersion"] == kCurrentSchemaVersion`.
///
/// This is the MongoDB "schema-versioning" pattern — older
/// documents coexist with newer ones, migrated lazily on access.
///
/// Adding a new migration (v1 → v2):
///
///   1. Bump `kCurrentSchemaVersion` in `settings.h`.
///   2. Add `void migrate_v1_to_v2(nlohmann::json& j);` below,
///      implement it in `settings_migration.cpp`, and add the
///      `case 1:` arm in `migrate()`.
///   3. Test: write a v1 file, call `migrate`, assert the result
///      has `schemaVersion == 2` and the new field is populated
///      with whatever defaulting rule you chose.
///
/// Migrations must be **idempotent** — running the chain twice on
/// the same JSON produces the same result as running it once — so
/// partial migrations that crash midway don't corrupt the file
/// further on a subsequent attempt.
#pragma once

#include <nlohmann/json_fwd.hpp>

namespace Vestige
{

/// @brief Runs the migration chain in-place on @a j.
///
/// Reads the root `schemaVersion` (defaults to 1 if absent) and
/// invokes per-version migration functions until the version
/// matches `kCurrentSchemaVersion`. Sets
/// `j["schemaVersion"] = kCurrentSchemaVersion` on success.
///
/// @returns true on success (@a j is now at current schema),
///          false if the chain encountered an unknown version
///          (file came from a future build — cannot downgrade).
bool migrate(nlohmann::json& j);

/// @brief v1 → v2: add the `onboarding` section with defaults.
///
/// v2 introduces the first-run-wizard completion state for
/// Phase 10.5 (see `docs/phases/phase_10_5_first_run_wizard_design.md`). A v1
/// file has no `onboarding` block; this migration inserts one
/// with `hasCompletedFirstRun = false`, an empty `completedAt`,
/// and `skipCount = 0`.
///
/// **The legacy `welcome_shown` flag file is NOT read here** —
/// that file lives on the filesystem, not in the JSON tree, so
/// its promotion happens in `Settings::loadFromDisk`'s post-parse
/// hook (`promoteLegacyOnboardingFlag`). Keeping the migration
/// pure-JSON keeps it idempotent and unit-testable without file
/// I/O.
///
/// Idempotent: running twice on the same tree leaves it unchanged.
void migrate_v1_to_v2(nlohmann::json& j);

/// @brief v2 → v3: add the `localization` section with defaults.
///
/// v3 introduces the active UI-language selection for Phase 10
/// Localization slice L5 (see
/// `docs/phases/phase_10_localization_design.md` § 2 L5). A v2 file
/// has no `localization` block; this migration inserts one with the
/// reference language `"en"`.
///
/// Like every arm in the chain it MUST set `j["schemaVersion"] = 3`
/// — the `migrate()` loop's non-advancement guard aborts the whole
/// chain if the version field fails to advance.
///
/// Idempotent: running twice on the same tree leaves it unchanged.
void migrate_v2_to_v3(nlohmann::json& j);

/// @brief v3 → v4: add `audio.outputLayout` (default "auto") for the
///        Phase 10 Audio quick-wins bundle (AX8 surround output; see
///        `docs/phases/phase_10_audio_quickwins_design.md` § 3). "auto"
///        is the current-behaviour default so a v3 file is unchanged in
///        effect. The bundle takes a single version bump; later bundle
///        slices add their fields under v4 without a further bump.
///
/// Like every arm it MUST set `j["schemaVersion"] = 4`. Idempotent.
void migrate_v3_to_v4(nlohmann::json& j);

/// @brief v4 → v5: add the AX2 R4 reverb settings (`audio.reverbEnabled`,
///        `audio.reverbWetCap`, `audio.reverbConvolutionEnabled`), each at its
///        current-behaviour default so a v4 file is unchanged in effect. See
///        `docs/phases/phase_10_audio_reverb_design.md` § 5.3.
///
/// Like every arm it MUST set `j["schemaVersion"] = 5`. Idempotent.
void migrate_v4_to_v5(nlohmann::json& j);

/// @brief v5 → v6 (3D_E-0729): adds the `updates` block, mode "ask".
void migrate_v5_to_v6(nlohmann::json& j);

/// @brief v6 → v7: add `display.graphics` (3D_E-0035). A named preset gets
///        its row; Custom gets High's row and keeps its own `renderScale`.
void migrate_v6_to_v7(nlohmann::json& j);

/// @brief v7 → v8 (3D_E-1814): `accessibility.uiScalePreset` gains "auto", no
///        choice made. Before v8 every file held "1.0x" until the user chose
///        another scale, so "1.0x" becomes "auto"; a larger scale is kept.
void migrate_v7_to_v8(nlohmann::json& j);

/// @brief v8 → v9 (3D_E-1561): the sticks, triggers and left bumper become
///        bindings. Before v9 they always moved the player, whatever the saved
///        bindings said, so each saved movement action is given its own: in
///        the Gamepad slot, or in Secondary where Gamepad holds a button the
///        player chose. `controls.invertY` turned the right stick too, so
///        `gamepadInvertY` starts with its value.
void migrate_v8_to_v9(nlohmann::json& j);

} // namespace Vestige
