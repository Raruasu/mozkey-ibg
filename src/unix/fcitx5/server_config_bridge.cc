// Copyright 2026 The Mozkey Authors
// Licensed under the Apache License, Version 2.0.

#include "unix/fcitx5/server_config_bridge.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

#include "protocol/config.pb.h"

namespace fcitx {
namespace {

using mozc::config::Config;

// Ranges mirror the Qt configuration dialog (config_dialog.cc spin boxes)
// and, where the dialog has no control, the clamps applied by the session
// layer (session.cc).  Keep these in sync with the IntConstrain bounds in
// mozc_engine.h.
constexpr int kLiveConversionDelayMaxMsec = 1000;
constexpr int kLiveConversionMinKeyLengthMin = 1;
constexpr int kLiveConversionMinKeyLengthMax = 20;
constexpr int kZenzDeferredPresentationTimeoutMaxMsec = 3000;
constexpr int kZenzLiveCorrectionDelayMaxMsec = 5000;
constexpr int kZenzLiveCorrectionTimeoutMaxMsec = 1000;
constexpr int kZenzLiveCorrectionMinKeyLengthMin = 2;
constexpr int kZenzLiveCorrectionMinKeyLengthMax = 20;
constexpr int kZenzContextLengthMax = 128;
constexpr int kZenzAutoBlockRejectThresholdMin = 1;
constexpr int kZenzAutoBlockRejectThresholdMax = 999;
constexpr int kZenzAutoBlockMinimumRejectPercentageMin = 1;
constexpr int kZenzAutoBlockMinimumRejectPercentageMax = 100;
constexpr int kSuggestionsSizeMin = 1;
constexpr int kSuggestionsSizeMax = 9;

// The Qt dialog limits each Zenz condition field to 128 characters.
constexpr size_t kZenzConditionMaxCodePoints = 128;

int ClampToInt(uint32_t value, int min_value, int max_value) {
  return std::clamp(static_cast<int64_t>(value),
                    static_cast<int64_t>(min_value),
                    static_cast<int64_t>(max_value));
}

int ClampInt(int value, int min_value, int max_value) {
  return std::clamp(value, min_value, max_value);
}

// Truncates to at most `max_code_points` Unicode code points without
// splitting a UTF-8 sequence.  Invalid bytes are kept as-is and counted
// as one code point each; the server treats the value as opaque text.
std::string TruncateUtf8(const std::string& value, size_t max_code_points) {
  size_t code_points = 0;
  size_t index = 0;
  while (index < value.size()) {
    if (code_points == max_code_points) {
      return value.substr(0, index);
    }
    const auto lead = static_cast<unsigned char>(value[index]);
    size_t length = 1;
    if ((lead & 0xE0) == 0xC0) {
      length = 2;
    } else if ((lead & 0xF0) == 0xE0) {
      length = 3;
    } else if ((lead & 0xF8) == 0xF0) {
      length = 4;
    }
    // Do not run past the end of the string on a truncated sequence.
    length = std::min(length, value.size() - index);
    index += length;
    ++code_points;
  }
  return value;
}

template <typename T, typename Setter>
bool ApplyChanged(const T& edited, const T& baseline, Setter setter) {
  if (edited == baseline) {
    return false;
  }
  setter(edited);
  return true;
}

template <typename Setter>
bool ApplyChangedInt(int edited, int baseline, int min_value, int max_value,
                     Setter setter) {
  if (edited == baseline) {
    return false;
  }
  setter(static_cast<uint32_t>(ClampInt(edited, min_value, max_value)));
  return true;
}

template <typename Setter>
bool ApplyChangedString(const std::string& edited, const std::string& baseline,
                        Setter setter) {
  if (edited == baseline) {
    return false;
  }
  setter(TruncateUtf8(edited, kZenzConditionMaxCodePoints));
  return true;
}

}  // namespace

LiveConversionSettings ExtractLiveConversionSettings(const Config& config) {
  LiveConversionSettings settings;
  settings.use_live_conversion = config.use_live_conversion();
  settings.live_conversion_delay_msec = ClampToInt(
      config.live_conversion_delay_msec(), 0, kLiveConversionDelayMaxMsec);
  settings.live_conversion_min_key_length = ClampToInt(
      config.live_conversion_min_key_length(), kLiveConversionMinKeyLengthMin,
      kLiveConversionMinKeyLengthMax);
  settings.show_live_conversion_ruby_window =
      config.show_live_conversion_ruby_window();
  settings.show_candidate_window_on_initial_conversion =
      config.show_candidate_window_on_initial_conversion();
  settings.defer_live_conversion_display_until_zenz_result =
      config.defer_live_conversion_display_until_zenz_result();
  settings.zenz_deferred_presentation_timeout_msec =
      ClampToInt(config.zenz_deferred_presentation_timeout_msec(), 0,
                 kZenzDeferredPresentationTimeoutMaxMsec);
  return settings;
}

ZenzSettings ExtractZenzSettings(const Config& config) {
  ZenzSettings settings;
  settings.use_zenz_live_correction = config.use_zenz_live_correction();
  settings.zenz_live_correction_delay_msec =
      ClampToInt(config.zenz_live_correction_delay_msec(), 0,
                 kZenzLiveCorrectionDelayMaxMsec);
  settings.zenz_live_correction_timeout_msec =
      ClampToInt(config.zenz_live_correction_timeout_msec(), 0,
                 kZenzLiveCorrectionTimeoutMaxMsec);
  settings.zenz_live_correction_min_key_length = ClampToInt(
      config.zenz_live_correction_min_key_length(),
      kZenzLiveCorrectionMinKeyLengthMin, kZenzLiveCorrectionMinKeyLengthMax);
  settings.zenz_live_correction_left_context_length =
      ClampToInt(config.zenz_live_correction_left_context_length(), 0,
                 kZenzContextLengthMax);
  settings.use_zenz_live_correction_right_context =
      config.use_zenz_live_correction_right_context();
  settings.zenz_live_correction_right_context_length =
      ClampToInt(config.zenz_live_correction_right_context_length(), 0,
                 kZenzContextLengthMax);
  settings.use_zenz_synthetic_candidate = config.use_zenz_synthetic_candidate();
  settings.zenz_live_correction_profile = config.zenz_live_correction_profile();
  settings.zenz_live_correction_topic = config.zenz_live_correction_topic();
  settings.zenz_live_correction_style = config.zenz_live_correction_style();
  settings.zenz_live_correction_settings =
      config.zenz_live_correction_settings();
  settings.use_zenz_auto_block_rejected_correction =
      config.use_zenz_auto_block_rejected_correction();
  settings.zenz_auto_block_reject_threshold = ClampToInt(
      config.zenz_auto_block_reject_threshold(),
      kZenzAutoBlockRejectThresholdMin, kZenzAutoBlockRejectThresholdMax);
  settings.zenz_auto_block_minimum_reject_percentage =
      ClampToInt(config.zenz_auto_block_minimum_reject_percentage(),
                 kZenzAutoBlockMinimumRejectPercentageMin,
                 kZenzAutoBlockMinimumRejectPercentageMax);
  settings.allow_zenz_emoji_changes = config.allow_zenz_emoji_changes();
  settings.use_zenz_strict_reading_preservation =
      config.use_zenz_strict_reading_preservation();
  return settings;
}

LearningSettings ExtractLearningSettings(const Config& config) {
  LearningSettings settings;
  settings.use_zenz_feedback_recording = config.use_zenz_feedback_recording();
  settings.use_zenz_feedback_reuse = config.use_zenz_feedback_reuse();
  settings.use_zenz_mozc_history_learning =
      config.use_zenz_mozc_history_learning();
  settings.preserve_learning_on_commit_undo =
      config.preserve_learning_on_commit_undo();
  settings.use_direct_commit = config.use_direct_commit();
  // An unknown value written by a newer version is kept in the proto's
  // unknown fields and reads back as the default here.  Because the
  // baseline is extracted the same way, saving the page without touching
  // this field leaves the stored value (and its unknown field) alone.
  settings.history_learning_level = config.history_learning_level();
  settings.use_history_suggest = config.use_history_suggest();
  settings.use_dictionary_suggest = config.use_dictionary_suggest();
  settings.suggestions_size = ClampToInt(
      config.suggestions_size(), kSuggestionsSizeMin, kSuggestionsSizeMax);
  settings.show_conversion_status_indicator =
      config.show_conversion_status_indicator();
  settings.use_mode_indicator = config.use_mode_indicator();
  return settings;
}

bool ApplyLiveConversionSettings(const LiveConversionSettings& edited,
                                 const LiveConversionSettings& baseline,
                                 Config* target) {
  bool changed = false;
  changed |=
      ApplyChanged(edited.use_live_conversion, baseline.use_live_conversion,
                   [&](bool value) { target->set_use_live_conversion(value); });
  changed |= ApplyChangedInt(
      edited.live_conversion_delay_msec, baseline.live_conversion_delay_msec, 0,
      kLiveConversionDelayMaxMsec,
      [&](uint32_t value) { target->set_live_conversion_delay_msec(value); });
  changed |= ApplyChangedInt(
      edited.live_conversion_min_key_length,
      baseline.live_conversion_min_key_length, kLiveConversionMinKeyLengthMin,
      kLiveConversionMinKeyLengthMax, [&](uint32_t value) {
        target->set_live_conversion_min_key_length(value);
      });
  changed |= ApplyChanged(
      edited.show_live_conversion_ruby_window,
      baseline.show_live_conversion_ruby_window,
      [&](bool value) { target->set_show_live_conversion_ruby_window(value); });
  changed |= ApplyChanged(
      edited.show_candidate_window_on_initial_conversion,
      baseline.show_candidate_window_on_initial_conversion, [&](bool value) {
        target->set_show_candidate_window_on_initial_conversion(value);
      });
  changed |= ApplyChanged(
      edited.defer_live_conversion_display_until_zenz_result,
      baseline.defer_live_conversion_display_until_zenz_result,
      [&](bool value) {
        target->set_defer_live_conversion_display_until_zenz_result(value);
      });
  changed |= ApplyChangedInt(
      edited.zenz_deferred_presentation_timeout_msec,
      baseline.zenz_deferred_presentation_timeout_msec, 0,
      kZenzDeferredPresentationTimeoutMaxMsec, [&](uint32_t value) {
        target->set_zenz_deferred_presentation_timeout_msec(value);
      });
  return changed;
}

bool ApplyZenzSettings(const ZenzSettings& edited, const ZenzSettings& baseline,
                       Config* target) {
  bool changed = false;
  changed |= ApplyChanged(
      edited.use_zenz_live_correction, baseline.use_zenz_live_correction,
      [&](bool value) { target->set_use_zenz_live_correction(value); });
  changed |=
      ApplyChangedInt(edited.zenz_live_correction_delay_msec,
                      baseline.zenz_live_correction_delay_msec, 0,
                      kZenzLiveCorrectionDelayMaxMsec, [&](uint32_t value) {
                        target->set_zenz_live_correction_delay_msec(value);
                      });
  changed |=
      ApplyChangedInt(edited.zenz_live_correction_timeout_msec,
                      baseline.zenz_live_correction_timeout_msec, 0,
                      kZenzLiveCorrectionTimeoutMaxMsec, [&](uint32_t value) {
                        target->set_zenz_live_correction_timeout_msec(value);
                      });
  changed |=
      ApplyChangedInt(edited.zenz_live_correction_min_key_length,
                      baseline.zenz_live_correction_min_key_length,
                      kZenzLiveCorrectionMinKeyLengthMin,
                      kZenzLiveCorrectionMinKeyLengthMax, [&](uint32_t value) {
                        target->set_zenz_live_correction_min_key_length(value);
                      });
  changed |= ApplyChangedInt(
      edited.zenz_live_correction_left_context_length,
      baseline.zenz_live_correction_left_context_length, 0,
      kZenzContextLengthMax, [&](uint32_t value) {
        target->set_zenz_live_correction_left_context_length(value);
      });
  changed |= ApplyChanged(
      edited.use_zenz_live_correction_right_context,
      baseline.use_zenz_live_correction_right_context, [&](bool value) {
        target->set_use_zenz_live_correction_right_context(value);
      });
  changed |= ApplyChangedInt(
      edited.zenz_live_correction_right_context_length,
      baseline.zenz_live_correction_right_context_length, 0,
      kZenzContextLengthMax, [&](uint32_t value) {
        target->set_zenz_live_correction_right_context_length(value);
      });
  changed |= ApplyChanged(
      edited.use_zenz_synthetic_candidate,
      baseline.use_zenz_synthetic_candidate,
      [&](bool value) { target->set_use_zenz_synthetic_candidate(value); });
  changed |= ApplyChangedString(
      edited.zenz_live_correction_profile,
      baseline.zenz_live_correction_profile, [&](const std::string& value) {
        target->set_zenz_live_correction_profile(value);
      });
  changed |= ApplyChangedString(edited.zenz_live_correction_topic,
                                baseline.zenz_live_correction_topic,
                                [&](const std::string& value) {
                                  target->set_zenz_live_correction_topic(value);
                                });
  changed |= ApplyChangedString(edited.zenz_live_correction_style,
                                baseline.zenz_live_correction_style,
                                [&](const std::string& value) {
                                  target->set_zenz_live_correction_style(value);
                                });
  changed |= ApplyChangedString(
      edited.zenz_live_correction_settings,
      baseline.zenz_live_correction_settings, [&](const std::string& value) {
        target->set_zenz_live_correction_settings(value);
      });
  changed |= ApplyChanged(
      edited.use_zenz_auto_block_rejected_correction,
      baseline.use_zenz_auto_block_rejected_correction, [&](bool value) {
        target->set_use_zenz_auto_block_rejected_correction(value);
      });
  changed |=
      ApplyChangedInt(edited.zenz_auto_block_reject_threshold,
                      baseline.zenz_auto_block_reject_threshold,
                      kZenzAutoBlockRejectThresholdMin,
                      kZenzAutoBlockRejectThresholdMax, [&](uint32_t value) {
                        target->set_zenz_auto_block_reject_threshold(value);
                      });
  changed |= ApplyChangedInt(
      edited.zenz_auto_block_minimum_reject_percentage,
      baseline.zenz_auto_block_minimum_reject_percentage,
      kZenzAutoBlockMinimumRejectPercentageMin,
      kZenzAutoBlockMinimumRejectPercentageMax, [&](uint32_t value) {
        target->set_zenz_auto_block_minimum_reject_percentage(value);
      });
  changed |= ApplyChanged(
      edited.allow_zenz_emoji_changes, baseline.allow_zenz_emoji_changes,
      [&](bool value) { target->set_allow_zenz_emoji_changes(value); });
  changed |= ApplyChanged(
      edited.use_zenz_strict_reading_preservation,
      baseline.use_zenz_strict_reading_preservation, [&](bool value) {
        target->set_use_zenz_strict_reading_preservation(value);
      });
  return changed;
}

bool ApplyLearningSettings(const LearningSettings& edited,
                           const LearningSettings& baseline, Config* target) {
  bool changed = false;
  changed |= ApplyChanged(
      edited.use_zenz_feedback_recording, baseline.use_zenz_feedback_recording,
      [&](bool value) { target->set_use_zenz_feedback_recording(value); });
  changed |= ApplyChanged(
      edited.use_zenz_feedback_reuse, baseline.use_zenz_feedback_reuse,
      [&](bool value) { target->set_use_zenz_feedback_reuse(value); });
  changed |= ApplyChanged(
      edited.use_zenz_mozc_history_learning,
      baseline.use_zenz_mozc_history_learning,
      [&](bool value) { target->set_use_zenz_mozc_history_learning(value); });
  changed |= ApplyChanged(
      edited.preserve_learning_on_commit_undo,
      baseline.preserve_learning_on_commit_undo,
      [&](bool value) { target->set_preserve_learning_on_commit_undo(value); });
  changed |=
      ApplyChanged(edited.use_direct_commit, baseline.use_direct_commit,
                   [&](bool value) { target->set_use_direct_commit(value); });
  changed |= ApplyChanged(edited.history_learning_level,
                          baseline.history_learning_level,
                          [&](Config::HistoryLearningLevel value) {
                            target->set_history_learning_level(value);
                          });
  changed |=
      ApplyChanged(edited.use_history_suggest, baseline.use_history_suggest,
                   [&](bool value) { target->set_use_history_suggest(value); });
  changed |= ApplyChanged(
      edited.use_dictionary_suggest, baseline.use_dictionary_suggest,
      [&](bool value) { target->set_use_dictionary_suggest(value); });
  changed |= ApplyChangedInt(
      edited.suggestions_size, baseline.suggestions_size, kSuggestionsSizeMin,
      kSuggestionsSizeMax,
      [&](uint32_t value) { target->set_suggestions_size(value); });
  changed |= ApplyChanged(
      edited.show_conversion_status_indicator,
      baseline.show_conversion_status_indicator,
      [&](bool value) { target->set_show_conversion_status_indicator(value); });
  changed |=
      ApplyChanged(edited.use_mode_indicator, baseline.use_mode_indicator,
                   [&](bool value) { target->set_use_mode_indicator(value); });
  return changed;
}

}  // namespace fcitx
