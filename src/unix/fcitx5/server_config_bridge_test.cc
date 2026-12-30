// Copyright 2026 The Mozkey Authors
// Licensed under the Apache License, Version 2.0.

#include "unix/fcitx5/server_config_bridge.h"

#include <string>

#include "protocol/config.pb.h"
#include "testing/gunit.h"

namespace fcitx {
namespace {

using mozc::config::Config;

TEST(ServerConfigBridgeTest, ExtractUsesProtoDefaults) {
  const Config config;
  const LiveConversionSettings live = ExtractLiveConversionSettings(config);
  EXPECT_FALSE(live.use_live_conversion);
  EXPECT_EQ(live.live_conversion_delay_msec, 228);
  EXPECT_EQ(live.live_conversion_min_key_length, 2);
  EXPECT_TRUE(live.show_live_conversion_ruby_window);
  EXPECT_FALSE(live.show_candidate_window_on_initial_conversion);
  EXPECT_FALSE(live.defer_live_conversion_display_until_zenz_result);
  EXPECT_EQ(live.zenz_deferred_presentation_timeout_msec, 250);

  const ZenzSettings zenz = ExtractZenzSettings(config);
  EXPECT_FALSE(zenz.use_zenz_live_correction);
  EXPECT_EQ(zenz.zenz_live_correction_delay_msec, 700);
  EXPECT_EQ(zenz.zenz_live_correction_timeout_msec, 180);
  EXPECT_EQ(zenz.zenz_live_correction_min_key_length, 2);
  EXPECT_EQ(zenz.zenz_live_correction_left_context_length, 24);
  EXPECT_TRUE(zenz.use_zenz_live_correction_right_context);
  EXPECT_EQ(zenz.zenz_live_correction_right_context_length, 6);
  EXPECT_TRUE(zenz.use_zenz_synthetic_candidate);
  EXPECT_TRUE(zenz.zenz_live_correction_profile.empty());
  EXPECT_FALSE(zenz.use_zenz_auto_block_rejected_correction);
  EXPECT_EQ(zenz.zenz_auto_block_reject_threshold, 1);
  EXPECT_EQ(zenz.zenz_auto_block_minimum_reject_percentage, 50);
  EXPECT_FALSE(zenz.allow_zenz_emoji_changes);
  EXPECT_FALSE(zenz.use_zenz_strict_reading_preservation);

  const LearningSettings learning = ExtractLearningSettings(config);
  EXPECT_FALSE(learning.use_zenz_feedback_recording);
  EXPECT_FALSE(learning.use_zenz_feedback_reuse);
  EXPECT_FALSE(learning.use_zenz_mozc_history_learning);
  EXPECT_FALSE(learning.preserve_learning_on_commit_undo);
  EXPECT_FALSE(learning.use_direct_commit);
  EXPECT_EQ(learning.history_learning_level, Config::DEFAULT_HISTORY);
  EXPECT_TRUE(learning.use_history_suggest);
  EXPECT_TRUE(learning.use_dictionary_suggest);
  EXPECT_EQ(learning.suggestions_size, 3);
  EXPECT_TRUE(learning.show_conversion_status_indicator);
  EXPECT_TRUE(learning.use_mode_indicator);
}

TEST(ServerConfigBridgeTest, ExtractClampsOutOfRangeValues) {
  Config config;
  config.set_live_conversion_delay_msec(5000);
  config.set_live_conversion_min_key_length(0);
  config.set_zenz_live_correction_min_key_length(1);
  config.set_zenz_live_correction_left_context_length(10000);
  config.set_zenz_auto_block_reject_threshold(0);
  config.set_zenz_auto_block_minimum_reject_percentage(250);
  config.set_suggestions_size(99);

  EXPECT_EQ(ExtractLiveConversionSettings(config).live_conversion_delay_msec,
            1000);
  EXPECT_EQ(
      ExtractLiveConversionSettings(config).live_conversion_min_key_length, 1);
  const ZenzSettings zenz = ExtractZenzSettings(config);
  EXPECT_EQ(zenz.zenz_live_correction_min_key_length, 2);
  EXPECT_EQ(zenz.zenz_live_correction_left_context_length, 128);
  EXPECT_EQ(zenz.zenz_auto_block_reject_threshold, 1);
  EXPECT_EQ(zenz.zenz_auto_block_minimum_reject_percentage, 100);
  EXPECT_EQ(ExtractLearningSettings(config).suggestions_size, 9);
}

TEST(ServerConfigBridgeTest, UnchangedSaveIsNoOp) {
  Config config;
  config.set_use_live_conversion(true);
  // Out of the range shown in configtool: an unchanged save must not
  // rewrite it to the clamped display value.
  config.set_live_conversion_delay_msec(5000);
  config.set_zenz_live_correction_profile("profile");

  Config target = config;
  EXPECT_FALSE(ApplyLiveConversionSettings(
      ExtractLiveConversionSettings(config),
      ExtractLiveConversionSettings(config), &target));
  EXPECT_FALSE(ApplyZenzSettings(ExtractZenzSettings(config),
                                 ExtractZenzSettings(config), &target));
  EXPECT_FALSE(ApplyLearningSettings(ExtractLearningSettings(config),
                                     ExtractLearningSettings(config), &target));
  EXPECT_EQ(target.SerializeAsString(), config.SerializeAsString());
}

TEST(ServerConfigBridgeTest, ApplyOnlyWritesChangedFields) {
  Config snapshot;
  snapshot.set_use_live_conversion(true);
  snapshot.set_live_conversion_delay_msec(228);
  snapshot.set_zenz_live_correction_profile("old");

  // The server config moved on after the snapshot was taken: a field the
  // user did not edit here must keep its newer value.
  Config latest = snapshot;
  latest.set_live_conversion_delay_msec(100);
  latest.set_zenz_live_correction_topic("newer topic");
  // A field outside the exposed core must be preserved as-is.
  latest.set_use_typing_correction(true);

  LiveConversionSettings edited = ExtractLiveConversionSettings(snapshot);
  edited.use_live_conversion = false;
  EXPECT_TRUE(ApplyLiveConversionSettings(
      edited, ExtractLiveConversionSettings(snapshot), &latest));
  EXPECT_FALSE(latest.use_live_conversion());
  EXPECT_EQ(latest.live_conversion_delay_msec(), 100u);
  EXPECT_TRUE(latest.use_typing_correction());

  ZenzSettings edited_zenz = ExtractZenzSettings(snapshot);
  edited_zenz.zenz_live_correction_profile = "new";
  EXPECT_TRUE(
      ApplyZenzSettings(edited_zenz, ExtractZenzSettings(snapshot), &latest));
  EXPECT_EQ(latest.zenz_live_correction_profile(), "new");
  EXPECT_EQ(latest.zenz_live_correction_topic(), "newer topic");
}

TEST(ServerConfigBridgeTest, ApplyClampsEditedValues) {
  const Config snapshot;
  Config target = snapshot;

  LiveConversionSettings edited = ExtractLiveConversionSettings(snapshot);
  edited.live_conversion_delay_msec = 99999;
  edited.live_conversion_min_key_length = -5;
  EXPECT_TRUE(ApplyLiveConversionSettings(
      edited, ExtractLiveConversionSettings(snapshot), &target));
  EXPECT_EQ(target.live_conversion_delay_msec(), 1000u);
  EXPECT_EQ(target.live_conversion_min_key_length(), 1u);

  LearningSettings edited_learning = ExtractLearningSettings(snapshot);
  edited_learning.suggestions_size = 0;
  EXPECT_TRUE(ApplyLearningSettings(
      edited_learning, ExtractLearningSettings(snapshot), &target));
  EXPECT_EQ(target.suggestions_size(), 1u);
}

TEST(ServerConfigBridgeTest, ApplyTruncatesZenzConditionStrings) {
  const Config snapshot;
  Config target = snapshot;

  ZenzSettings edited = ExtractZenzSettings(snapshot);
  // 130 three-byte characters: truncated to 128 code points, not bytes.
  std::string profile;
  for (int i = 0; i < 130; ++i) {
    profile += "\xE3\x81\x82";  // U+3042
  }
  edited.zenz_live_correction_profile = profile;
  EXPECT_TRUE(
      ApplyZenzSettings(edited, ExtractZenzSettings(snapshot), &target));
  EXPECT_EQ(target.zenz_live_correction_profile().size(), 128u * 3u);
}

TEST(ServerConfigBridgeTest, UnknownHistoryLearningLevelShownAsDefault) {
  // Field 50 (history_learning_level) with the unknown enum value 99, as
  // written by a newer version.  Proto2 keeps it in the unknown fields
  // and the getter returns the default.
  Config config;
  ASSERT_TRUE(config.ParseFromString("\x90\x03\x63"));
  ASSERT_EQ(config.history_learning_level(), Config::DEFAULT_HISTORY);
  const LearningSettings baseline = ExtractLearningSettings(config);
  EXPECT_EQ(baseline.history_learning_level, Config::DEFAULT_HISTORY);

  // Saving without touching the field keeps the stored bytes, including
  // the unknown field, exactly as they were.
  Config target = config;
  EXPECT_FALSE(ApplyLearningSettings(baseline, baseline, &target));
  EXPECT_EQ(target.SerializeAsString(), config.SerializeAsString());
}

TEST(ServerConfigBridgeTest, RoundTripAllGroups) {
  Config config;
  LiveConversionSettings live;
  live.use_live_conversion = false;
  live.live_conversion_delay_msec = 0;
  live.live_conversion_min_key_length = 20;
  live.show_live_conversion_ruby_window = false;
  live.show_candidate_window_on_initial_conversion = false;
  live.defer_live_conversion_display_until_zenz_result = true;
  live.zenz_deferred_presentation_timeout_msec = 3000;
  EXPECT_TRUE(ApplyLiveConversionSettings(
      live, ExtractLiveConversionSettings(config), &config));
  EXPECT_EQ(ExtractLiveConversionSettings(config), live);

  ZenzSettings zenz;
  zenz.use_zenz_live_correction = false;
  zenz.zenz_live_correction_delay_msec = 5000;
  zenz.zenz_live_correction_timeout_msec = 1000;
  zenz.zenz_live_correction_min_key_length = 20;
  zenz.zenz_live_correction_left_context_length = 0;
  zenz.use_zenz_live_correction_right_context = false;
  zenz.zenz_live_correction_right_context_length = 128;
  zenz.use_zenz_synthetic_candidate = false;
  zenz.zenz_live_correction_profile = "profile";
  zenz.zenz_live_correction_topic = "topic";
  zenz.zenz_live_correction_style = "style";
  zenz.zenz_live_correction_settings = "settings";
  zenz.use_zenz_auto_block_rejected_correction = false;
  zenz.zenz_auto_block_reject_threshold = 999;
  zenz.zenz_auto_block_minimum_reject_percentage = 1;
  zenz.allow_zenz_emoji_changes = true;
  zenz.use_zenz_strict_reading_preservation = true;
  EXPECT_TRUE(ApplyZenzSettings(zenz, ExtractZenzSettings(config), &config));
  EXPECT_EQ(ExtractZenzSettings(config), zenz);

  LearningSettings learning;
  learning.use_zenz_feedback_recording = false;
  learning.use_zenz_feedback_reuse = false;
  learning.use_zenz_mozc_history_learning = false;
  learning.preserve_learning_on_commit_undo = true;
  learning.use_direct_commit = true;
  learning.history_learning_level = Config::READ_ONLY;
  learning.use_history_suggest = false;
  learning.use_dictionary_suggest = false;
  learning.suggestions_size = 9;
  learning.show_conversion_status_indicator = false;
  learning.use_mode_indicator = false;
  EXPECT_TRUE(ApplyLearningSettings(learning, ExtractLearningSettings(config),
                                    &config));
  EXPECT_EQ(ExtractLearningSettings(config), learning);
}

}  // namespace
}  // namespace fcitx
