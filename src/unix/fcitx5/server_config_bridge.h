// Copyright 2026 The Mozkey Authors
// Licensed under the Apache License, Version 2.0.

#ifndef UNIX_FCITX5_SERVER_CONFIG_BRIDGE_H_
#define UNIX_FCITX5_SERVER_CONFIG_BRIDGE_H_

#include <string>

#include "protocol/config.pb.h"

namespace fcitx {

// Fcitx-free mapping between the Mozkey server config
// (mozc::config::Config, persisted by mozc_server in config1.db) and the
// core settings exposed through fcitx5-configtool.
//
// The settings are split into the three groups shown as sub-config pages.
// Each group can be extracted from a server snapshot and, after editing,
// applied back onto a (possibly newer) server config.  Applying only
// writes fields whose edited value differs from the baseline snapshot the
// user started from, so a concurrent change made through the Qt
// configuration dialog to a field the user did not touch here is never
// overwritten with a stale value.  The caller is responsible for saving
// the result with CompareAndSet against the latest server snapshot.
//
// Integer values are clamped to the same ranges the Qt configuration
// dialog uses, both when extracting (so an out-of-range stored value is
// displayed at the nearest bound and an unchanged save stays a no-op) and
// when applying.  Zenz condition strings are truncated to 128 Unicode
// code points when applied, matching the Qt dialog's input limit.

struct LiveConversionSettings {
  bool use_live_conversion = true;
  int live_conversion_delay_msec = 228;
  int live_conversion_min_key_length = 2;
  bool show_live_conversion_ruby_window = true;
  bool show_candidate_window_on_initial_conversion = true;
  bool defer_live_conversion_display_until_zenz_result = false;
  int zenz_deferred_presentation_timeout_msec = 250;

  bool operator==(const LiveConversionSettings&) const = default;
};

struct ZenzSettings {
  bool use_zenz_live_correction = true;
  int zenz_live_correction_delay_msec = 700;
  int zenz_live_correction_timeout_msec = 180;
  int zenz_live_correction_min_key_length = 2;
  int zenz_live_correction_left_context_length = 24;
  bool use_zenz_live_correction_right_context = true;
  int zenz_live_correction_right_context_length = 6;
  bool use_zenz_synthetic_candidate = true;
  std::string zenz_live_correction_profile;
  std::string zenz_live_correction_topic;
  std::string zenz_live_correction_style;
  std::string zenz_live_correction_settings;
  bool use_zenz_auto_block_rejected_correction = true;
  int zenz_auto_block_reject_threshold = 1;
  int zenz_auto_block_minimum_reject_percentage = 50;
  bool allow_zenz_emoji_changes = false;
  bool use_zenz_strict_reading_preservation = false;

  bool operator==(const ZenzSettings&) const = default;
};

struct LearningSettings {
  bool use_zenz_feedback_recording = true;
  bool use_zenz_feedback_reuse = true;
  bool use_zenz_mozc_history_learning = true;
  bool preserve_learning_on_commit_undo = false;
  bool use_direct_commit = false;
  mozc::config::Config::HistoryLearningLevel history_learning_level =
      mozc::config::Config::DEFAULT_HISTORY;
  bool use_history_suggest = true;
  bool use_dictionary_suggest = true;
  int suggestions_size = 3;
  bool show_conversion_status_indicator = true;
  bool use_mode_indicator = true;

  bool operator==(const LearningSettings&) const = default;
};

LiveConversionSettings ExtractLiveConversionSettings(
    const mozc::config::Config& config);
ZenzSettings ExtractZenzSettings(const mozc::config::Config& config);
LearningSettings ExtractLearningSettings(const mozc::config::Config& config);

// Writes every field where `edited` differs from `baseline` into `target`.
// Returns true if at least one field was written.
bool ApplyLiveConversionSettings(const LiveConversionSettings& edited,
                                 const LiveConversionSettings& baseline,
                                 mozc::config::Config* target);
bool ApplyZenzSettings(const ZenzSettings& edited, const ZenzSettings& baseline,
                       mozc::config::Config* target);
bool ApplyLearningSettings(const LearningSettings& edited,
                           const LearningSettings& baseline,
                           mozc::config::Config* target);

}  // namespace fcitx

#endif  // UNIX_FCITX5_SERVER_CONFIG_BRIDGE_H_
