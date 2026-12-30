/*
 * Copyright (C) 2017~2017 by CSSlayer
 * wengxt@gmail.com
 * Modified by the Mozkey contributors on 2026-07-17 for the Grimodex Linux
 * integration, session isolation, and Zenz runtime capability reporting.
 *
 * This library is free software; you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as
 * published by the Free Software Foundation; either version 2 of the
 * License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; see the file COPYING. If not,
 * see <http://www.gnu.org/licenses/>.
 */

#include "unix/fcitx5/mozc_engine.h"

#include <fcitx-config/iniparser.h>
#include <fcitx-config/rawconfig.h>
#include <fcitx-utils/event.h>
#include <fcitx-utils/log.h>
#include <fcitx-utils/macros.h>
#include <fcitx-utils/misc.h>
#include <fcitx-utils/semver.h>
#include <fcitx-utils/stringutils.h>
#include <fcitx/action.h>
#include <fcitx/addoninstance.h>
#include <fcitx/event.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputcontextmanager.h>
#include <fcitx/inputmethodmanager.h>
#include <fcitx/instance.h>
#include <fcitx/statusarea.h>
#include <fcitx/userinterface.h>
#include <fcitx/userinterfacemanager.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "absl/status/status.h"
#include "absl/time/time.h"
#include "base/environ.h"
#include "base/init_mozc.h"
#include "base/process.h"
#include "base/version.h"
#include "grimodex/protocol_v1_secure_reader.h"
#include "protocol/commands.pb.h"
#include "protocol/config.pb.h"
#include "unix/fcitx5/grimodex_consumer_registrar.h"
#include "unix/fcitx5/i18nwrapper.h"
#include "unix/fcitx5/mozc_client_interface.h"
#include "unix/fcitx5/mozc_client_pool.h"
#include "unix/fcitx5/mozc_response_parser.h"
#include "unix/fcitx5/mozc_state.h"
#include "unix/fcitx5/server_config_bridge.h"

namespace fcitx {

namespace {

constexpr uint64_t kGrimodexConsumerHeartbeatUsec = 15ULL * 60 * 1000 * 1000;
constexpr uint64_t kGrimodexConsumerTimerAccuracyUsec = 1000 * 1000;

std::string GrimodexConsumerTimestamp() {
  return absl::FormatTime("%Y-%m-%dT%H:%M:%E3SZ", absl::Now(),
                          absl::UTCTimeZone());
}

constexpr char kLiveConversionSubConfigPath[] = "live-conversion";
constexpr char kZenzSubConfigPath[] = "zenz";
constexpr char kLearningSubConfigPath[] = "learning";

// How many times a sub-config save re-reads the latest server config and
// retries CompareAndSet after a conflict.  The conflict window is the
// time between the read and the compare-and-set, so one retry is enough
// in practice; a second conflict means another writer is actively saving.
constexpr int kMaxCompareAndSetAttempts = 2;

void FillLiveConversionConfig(const LiveConversionSettings& settings,
                              LiveConversionConfig* config) {
  config->useLiveConversion.setValue(settings.use_live_conversion);
  config->liveConversionDelay.setValue(settings.live_conversion_delay_msec);
  config->liveConversionMinKeyLength.setValue(
      settings.live_conversion_min_key_length);
  config->showLiveConversionReading.setValue(
      settings.show_live_conversion_ruby_window);
  config->showCandidateWindowOnInitialConversion.setValue(
      settings.show_candidate_window_on_initial_conversion);
  config->deferLiveConversionDisplayUntilZenzResult.setValue(
      settings.defer_live_conversion_display_until_zenz_result);
  config->zenzDeferredPresentationTimeout.setValue(
      settings.zenz_deferred_presentation_timeout_msec);
}

LiveConversionSettings ReadLiveConversionConfig(
    const LiveConversionConfig& config) {
  LiveConversionSettings settings;
  settings.use_live_conversion = config.useLiveConversion.value();
  settings.live_conversion_delay_msec = config.liveConversionDelay.value();
  settings.live_conversion_min_key_length =
      config.liveConversionMinKeyLength.value();
  settings.show_live_conversion_ruby_window =
      config.showLiveConversionReading.value();
  settings.show_candidate_window_on_initial_conversion =
      config.showCandidateWindowOnInitialConversion.value();
  settings.defer_live_conversion_display_until_zenz_result =
      config.deferLiveConversionDisplayUntilZenzResult.value();
  settings.zenz_deferred_presentation_timeout_msec =
      config.zenzDeferredPresentationTimeout.value();
  return settings;
}

void FillZenzConfig(const ZenzSettings& settings, ZenzConfig* config) {
  config->useZenzLiveCorrection.setValue(settings.use_zenz_live_correction);
  config->zenzLiveCorrectionDelay.setValue(
      settings.zenz_live_correction_delay_msec);
  config->zenzLiveCorrectionTimeout.setValue(
      settings.zenz_live_correction_timeout_msec);
  config->zenzLiveCorrectionMinKeyLength.setValue(
      settings.zenz_live_correction_min_key_length);
  config->zenzLiveCorrectionLeftContextLength.setValue(
      settings.zenz_live_correction_left_context_length);
  config->useZenzLiveCorrectionRightContext.setValue(
      settings.use_zenz_live_correction_right_context);
  config->zenzLiveCorrectionRightContextLength.setValue(
      settings.zenz_live_correction_right_context_length);
  config->useZenzSyntheticCandidate.setValue(
      settings.use_zenz_synthetic_candidate);
  config->zenzLiveCorrectionProfile.setValue(
      settings.zenz_live_correction_profile);
  config->zenzLiveCorrectionTopic.setValue(settings.zenz_live_correction_topic);
  config->zenzLiveCorrectionStyle.setValue(settings.zenz_live_correction_style);
  config->zenzLiveCorrectionSettings.setValue(
      settings.zenz_live_correction_settings);
  config->useZenzAutoBlockRejectedCorrection.setValue(
      settings.use_zenz_auto_block_rejected_correction);
  config->zenzAutoBlockRejectThreshold.setValue(
      settings.zenz_auto_block_reject_threshold);
  config->zenzAutoBlockMinimumRejectPercentage.setValue(
      settings.zenz_auto_block_minimum_reject_percentage);
  config->allowZenzEmojiChanges.setValue(settings.allow_zenz_emoji_changes);
  config->useZenzStrictReadingPreservation.setValue(
      settings.use_zenz_strict_reading_preservation);
}

ZenzSettings ReadZenzConfig(const ZenzConfig& config) {
  ZenzSettings settings;
  settings.use_zenz_live_correction = config.useZenzLiveCorrection.value();
  settings.zenz_live_correction_delay_msec =
      config.zenzLiveCorrectionDelay.value();
  settings.zenz_live_correction_timeout_msec =
      config.zenzLiveCorrectionTimeout.value();
  settings.zenz_live_correction_min_key_length =
      config.zenzLiveCorrectionMinKeyLength.value();
  settings.zenz_live_correction_left_context_length =
      config.zenzLiveCorrectionLeftContextLength.value();
  settings.use_zenz_live_correction_right_context =
      config.useZenzLiveCorrectionRightContext.value();
  settings.zenz_live_correction_right_context_length =
      config.zenzLiveCorrectionRightContextLength.value();
  settings.use_zenz_synthetic_candidate =
      config.useZenzSyntheticCandidate.value();
  settings.zenz_live_correction_profile =
      config.zenzLiveCorrectionProfile.value();
  settings.zenz_live_correction_topic = config.zenzLiveCorrectionTopic.value();
  settings.zenz_live_correction_style = config.zenzLiveCorrectionStyle.value();
  settings.zenz_live_correction_settings =
      config.zenzLiveCorrectionSettings.value();
  settings.use_zenz_auto_block_rejected_correction =
      config.useZenzAutoBlockRejectedCorrection.value();
  settings.zenz_auto_block_reject_threshold =
      config.zenzAutoBlockRejectThreshold.value();
  settings.zenz_auto_block_minimum_reject_percentage =
      config.zenzAutoBlockMinimumRejectPercentage.value();
  settings.allow_zenz_emoji_changes = config.allowZenzEmojiChanges.value();
  settings.use_zenz_strict_reading_preservation =
      config.useZenzStrictReadingPreservation.value();
  return settings;
}

void FillLearningConfig(const LearningSettings& settings,
                        LearningConfig* config) {
  config->useZenzFeedbackRecording.setValue(
      settings.use_zenz_feedback_recording);
  config->useZenzFeedbackReuse.setValue(settings.use_zenz_feedback_reuse);
  config->useZenzMozcHistoryLearning.setValue(
      settings.use_zenz_mozc_history_learning);
  config->preserveLearningOnCommitUndo.setValue(
      settings.preserve_learning_on_commit_undo);
  config->useDirectCommit.setValue(settings.use_direct_commit);
  config->historyLearningLevel.setValue(settings.history_learning_level);
  config->useHistorySuggest.setValue(settings.use_history_suggest);
  config->useDictionarySuggest.setValue(settings.use_dictionary_suggest);
  config->suggestionsSize.setValue(settings.suggestions_size);
  config->showConversionStatusIndicator.setValue(
      settings.show_conversion_status_indicator);
  config->useModeIndicator.setValue(settings.use_mode_indicator);
}

LearningSettings ReadLearningConfig(const LearningConfig& config) {
  LearningSettings settings;
  settings.use_zenz_feedback_recording =
      config.useZenzFeedbackRecording.value();
  settings.use_zenz_feedback_reuse = config.useZenzFeedbackReuse.value();
  settings.use_zenz_mozc_history_learning =
      config.useZenzMozcHistoryLearning.value();
  settings.preserve_learning_on_commit_undo =
      config.preserveLearningOnCommitUndo.value();
  settings.use_direct_commit = config.useDirectCommit.value();
  settings.history_learning_level = config.historyLearningLevel.value();
  settings.use_history_suggest = config.useHistorySuggest.value();
  settings.use_dictionary_suggest = config.useDictionarySuggest.value();
  settings.suggestions_size = config.suggestionsSize.value();
  settings.show_conversion_status_indicator =
      config.showConversionStatusIndicator.value();
  settings.use_mode_indicator = config.useModeIndicator.value();
  return settings;
}

}  // namespace

const struct CompositionModeInfo {
  const char* name;
  const char* icon;
  const char* label;
  const char* description;
  mozc::commands::CompositionMode mode;
} kPropCompositionModes[] = {
    {
        "mozkey-ibg-mode-direct",
        "fcitx_mozkey_ibg_direct",
        "A",
        N_("Direct"),
        mozc::commands::DIRECT,
    },
    {
        "mozkey-ibg-mode-hiragana",
        "fcitx_mozkey_ibg_hiragana",
        "\xe3\x81\x82",  // Hiragana letter A in UTF-8.
        N_("Hiragana"),
        mozc::commands::HIRAGANA,
    },
    {
        "mozkey-ibg-mode-katakana_full",
        "fcitx_mozkey_ibg_katakana_full",
        "\xe3\x82\xa2",  // Katakana letter A.
        N_("Full Katakana"),
        mozc::commands::FULL_KATAKANA,
    },
    {

        "mozkey-ibg-mode-alpha_half",
        "fcitx_mozkey_ibg_alpha_half",
        "A",
        N_("Half ASCII"),
        mozc::commands::HALF_ASCII,
    },
    {

        "mozkey-ibg-mode-alpha_full",
        "fcitx_mozkey_ibg_alpha_full",
        "\xef\xbc\xa1",  // Full width ASCII letter A.
        N_("Full ASCII"),
        mozc::commands::FULL_ASCII,
    },
    {
        "mozkey-ibg-mode-katakana_half",
        "fcitx_mozkey_ibg_katakana_half",
        "\xef\xbd\xb1",  // Half width Katakana letter A.
        N_("Half Katakana"),
        mozc::commands::HALF_KATAKANA,
    },
};
const size_t kNumCompositionModes = FCITX_ARRAY_SIZE(kPropCompositionModes);

MozcModeSubAction::MozcModeSubAction(MozcEngine* engine,
                                     mozc::commands::CompositionMode mode)
    : engine_(engine), mode_(mode) {
  setShortText(_(kPropCompositionModes[mode].description));
  setLongText(_(kPropCompositionModes[mode].description));
  setIcon(kPropCompositionModes[mode].icon);
  setCheckable(true);
}

bool MozcModeSubAction::isChecked(InputContext* ic) const {
  auto* mozc_state = engine_->mozcState(ic);
  return mozc_state->GetCompositionMode() == mode_;
}

void MozcModeSubAction::activate(InputContext* ic) {
  auto* mozc_state = engine_->mozcState(ic);
  mozc_state->SendCompositionMode(mode_);
}

// This array must correspond with the CompositionMode enum in the
// mozc/session/command.proto file.
static_assert(mozc::commands::NUM_OF_COMPOSITIONS == kNumCompositionModes,
              "number of modes must match");

Instance* Init(Instance* instance) {
  int argc = 1;
  char argv0[] = "fcitx_mozkey_ibg";
  char* _argv[] = {argv0};
  char** argv = _argv;
  mozc::InitMozc(argv[0], &argc, &argv);
  return instance;
}

MozcEngine::MozcEngine(Instance* instance)
    : instance_(Init(instance)),
      parser_(std::make_unique<MozcResponseParser>(this)),
      factory_([this](InputContext& ic) { return new MozcState(&ic, this); }) {
  pool_ = std::make_unique<MozcClientPool>([] { return createClient(); });
  for (auto command :
       {mozc::commands::DIRECT, mozc::commands::HIRAGANA,
        mozc::commands::FULL_KATAKANA, mozc::commands::FULL_ASCII,
        mozc::commands::HALF_ASCII, mozc::commands::HALF_KATAKANA}) {
    modeActions_.push_back(std::make_unique<MozcModeSubAction>(this, command));
  }

  instance_->inputContextManager().registerProperty("mozkeyIbGState",
                                                    &factory_);
  instance_->userInterfaceManager().registerAction("mozkey-ibg-tool",
                                                   &toolAction_);
  toolAction_.setShortText(_("Mozkey IbG Settings"));
  toolAction_.setLongText(_("Mozkey IbG Settings"));
  toolAction_.setIcon("fcitx_mozkey_ibg_tool");

  int i = 0;
  for (auto& modeAction : modeActions_) {
    instance_->userInterfaceManager().registerAction(
        kPropCompositionModes[i].name, modeAction.get());
    toolMenu_.addAction(modeAction.get());
    i++;
  }

  separatorAction_.setSeparator(true);
  instance_->userInterfaceManager().registerAction("mozkey-ibg-separator",
                                                   &separatorAction_);

  SemanticVersion version;
  version.setMajor(5);
  version.setMinor(0);
  version.setPatch(22);
  // Where we fix the support for separator
  if (auto fcitxVersion = SemanticVersion::parse(Instance::version());
      fcitxVersion && *fcitxVersion >= version) {
    toolMenu_.addAction(&separatorAction_);
  }

  instance_->userInterfaceManager().registerAction("mozkey-ibg-tool-config",
                                                   &configToolAction_);
  configToolAction_.setShortText(_("Configuration Tool"));
  configToolAction_.setIcon("fcitx_mozkey_ibg_tool");
  configToolAction_.connect<SimpleAction::Activated>([](InputContext*) {
    mozc::Process::SpawnMozcProcess("mozc_tool", "--mode=config_dialog");
  });

  instance_->userInterfaceManager().registerAction("mozkey-ibg-tool-dict",
                                                   &dictionaryToolAction_);
  dictionaryToolAction_.setShortText(_("Dictionary Tool"));
  dictionaryToolAction_.setIcon("fcitx_mozkey_ibg_dictionary");
  dictionaryToolAction_.connect<SimpleAction::Activated>([](InputContext*) {
    mozc::Process::SpawnMozcProcess("mozc_tool", "--mode=dictionary_tool");
  });

  instance_->userInterfaceManager().registerAction("mozkey-ibg-tool-add",
                                                   &addWordAction_);
  addWordAction_.setShortText(_("Add Word"));
  addWordAction_.connect<SimpleAction::Activated>([](InputContext*) {
    mozc::Process::SpawnMozcProcess("mozc_tool", "--mode=word_register_dialog");
  });

  instance_->userInterfaceManager().registerAction("mozkey-ibg-tool-about",
                                                   &aboutAction_);
  aboutAction_.setShortText(_("About Mozkey IbG"));
  aboutAction_.connect<SimpleAction::Activated>([](InputContext*) {
    mozc::Process::SpawnMozcProcess("mozc_tool", "--mode=about_dialog");
  });

  toolMenu_.addAction(&configToolAction_);
  toolMenu_.addAction(&dictionaryToolAction_);
  toolMenu_.addAction(&addWordAction_);
  toolMenu_.addAction(&aboutAction_);

  toolAction_.setMenu(&toolMenu_);

  capabilityAboutToChangeHandle_ = instance_->watchEvent(
      EventType::InputContextCapabilityAboutToChange,
      EventWatcherPhase::PreInputMethod, [this](Event& event) {
        auto& capability_event =
            static_cast<CapabilityAboutToChangeEvent&>(event);
        InputContext* ic = capability_event.inputContext();
        if (instance_->inputMethod(ic) == "mozkey-ibg") {
          mozcState(ic)->CapabilityAboutToChange();
        }
      });
  capabilityChangedHandle_ = instance_->watchEvent(
      EventType::InputContextCapabilityChanged,
      EventWatcherPhase::PreInputMethod, [this](Event& event) {
        auto& capability_event = static_cast<CapabilityChangedEvent&>(event);
        InputContext* ic = capability_event.inputContext();
        if (instance_->inputMethod(ic) == "mozkey-ibg") {
          mozcState(ic)->CapabilityChanged();
        }
      });

  grimodex_consumer_registrar_ =
      std::make_unique<mozc::fcitx5::GrimodexConsumerRegistrar>(
          mozc::grimodex::ResolveProtocolV1Root(
              mozc::Environ::GetEnv("GRIMODEX_IME_ROOT"),
              mozc::Environ::GetEnv("XDG_DATA_HOME"),
              mozc::Environ::GetEnv("HOME")));
  const std::string runtime_marker = mozc::FileUtil::JoinPath(
      mozc::SystemUtil::GetServerDirectory(), "mozc_server");
  const auto refresh_consumer = [this, runtime_marker] {
    const absl::Status status =
        grimodex_consumer_registrar_->RefreshIfInstalled(
            mozc::Version::GetMozkeyReleaseVersion(),
            GrimodexConsumerTimestamp(), runtime_marker);
    if (!status.ok()) {
      FCITX_WARN() << "Failed to refresh Grimodex Mozkey consumer: "
                   << status;
    }
  };
  refresh_consumer();
  grimodex_consumer_heartbeat_ = instance_->eventLoop().addTimeEvent(
      CLOCK_BOOTTIME,
      fcitx::now(CLOCK_BOOTTIME) + kGrimodexConsumerHeartbeatUsec,
      kGrimodexConsumerTimerAccuracyUsec,
      [refresh_consumer](fcitx::EventSourceTime *timer, uint64_t) {
        refresh_consumer();
        timer->setNextInterval(kGrimodexConsumerHeartbeatUsec);
        timer->setOneShot();
        return true;
      });

  reloadConfig();
}

MozcEngine::~MozcEngine() {}

void MozcEngine::setConfig(const RawConfig& config) {
  config_.load(config, true);
  safeSaveAsIni(config_, "conf/mozkey-ibg.conf");
}

void MozcEngine::reloadConfig() { readAsIni(config_, "conf/mozkey-ibg.conf"); }

bool MozcEngine::RefreshServerConfigSnapshot() const {
  std::unique_ptr<MozcClientInterface> client = createClient();
  mozc::config::Config config;
  if (!client || !client->GetConfig(&config)) {
    // The server is not running (GetConfig does not start it).  Keep the
    // last known values, or the defaults before the first successful
    // read; saving is refused until a snapshot exists, so stale display
    // values can never overwrite the server config.
    if (!server_config_unavailable_logged_) {
      FCITX_WARN() << "Mozkey server config is unavailable; server "
                      "settings pages show last known values and cannot "
                      "be saved until the server is running";
      server_config_unavailable_logged_ = true;
    }
    return false;
  }
  server_config_unavailable_logged_ = false;
  server_config_snapshot_ = config;
  FillLiveConversionConfig(ExtractLiveConversionSettings(config),
                           &live_conversion_config_);
  FillZenzConfig(ExtractZenzSettings(config), &zenz_config_);
  FillLearningConfig(ExtractLearningSettings(config), &learning_config_);
  return true;
}

const Configuration* MozcEngine::getSubConfig(const std::string& path) const {
  if (path == kLiveConversionSubConfigPath) {
    RefreshServerConfigSnapshot();
    return &live_conversion_config_;
  }
  if (path == kZenzSubConfigPath) {
    RefreshServerConfigSnapshot();
    return &zenz_config_;
  }
  if (path == kLearningSubConfigPath) {
    RefreshServerConfigSnapshot();
    return &learning_config_;
  }
  return nullptr;
}

void MozcEngine::setSubConfig(const std::string& path,
                              const RawConfig& config) {
  // The edited values are diffed against the snapshot the page was filled
  // from.  Without a snapshot there is no baseline, and applying the
  // displayed defaults could overwrite server values the user never saw,
  // so refuse to save (fail closed) instead.
  if (!server_config_snapshot_) {
    FCITX_WARN() << "Refusing to save Mozkey server settings for " << path
                 << " without a server config snapshot; open the settings "
                    "page again while the server is running";
    return;
  }
  const mozc::config::Config baseline_snapshot = *server_config_snapshot_;

  // Seed the edited copy from the baseline so a partial RawConfig leaves
  // untouched fields at their baseline values (and therefore out of the
  // diff), instead of resetting them to defaults.
  std::function<bool(mozc::config::Config*)> apply_edited;
  bool has_changes = false;
  if (path == kLiveConversionSubConfigPath) {
    const LiveConversionSettings baseline =
        ExtractLiveConversionSettings(baseline_snapshot);
    LiveConversionConfig edited_config;
    FillLiveConversionConfig(baseline, &edited_config);
    edited_config.load(config, true);
    const LiveConversionSettings edited =
        ReadLiveConversionConfig(edited_config);
    has_changes = edited != baseline;
    apply_edited = [edited, baseline](mozc::config::Config* target) {
      return ApplyLiveConversionSettings(edited, baseline, target);
    };
  } else if (path == kZenzSubConfigPath) {
    const ZenzSettings baseline = ExtractZenzSettings(baseline_snapshot);
    ZenzConfig edited_config;
    FillZenzConfig(baseline, &edited_config);
    edited_config.load(config, true);
    const ZenzSettings edited = ReadZenzConfig(edited_config);
    has_changes = edited != baseline;
    apply_edited = [edited, baseline](mozc::config::Config* target) {
      return ApplyZenzSettings(edited, baseline, target);
    };
  } else if (path == kLearningSubConfigPath) {
    const LearningSettings baseline =
        ExtractLearningSettings(baseline_snapshot);
    LearningConfig edited_config;
    FillLearningConfig(baseline, &edited_config);
    edited_config.load(config, true);
    const LearningSettings edited = ReadLearningConfig(edited_config);
    has_changes = edited != baseline;
    apply_edited = [edited, baseline](mozc::config::Config* target) {
      return ApplyLearningSettings(edited, baseline, target);
    };
  } else {
    return;
  }
  if (!has_changes) {
    return;
  }

  std::unique_ptr<MozcClientInterface> client = createClient();
  if (!client) {
    FCITX_WARN() << "Failed to save Mozkey server settings for " << path
                 << ": no client";
    return;
  }
  for (int attempt = 0; attempt < kMaxCompareAndSetAttempts; ++attempt) {
    mozc::config::Config latest;
    if (!client->GetConfig(&latest)) {
      FCITX_WARN() << "Failed to save Mozkey server settings for " << path
                   << ": cannot read the current server config";
      return;
    }
    mozc::config::Config target = latest;
    if (!apply_edited(&target)) {
      // The latest server config already has the edited values (for
      // example the same change was made in the Qt dialog meanwhile).
      server_config_snapshot_ = latest;
      RefreshServerConfigSnapshot();
      return;
    }
    mozc::config::Config committed;
    const auto result = client->CompareAndSetConfig(latest, target, &committed);
    if (result == mozc::commands::Output::CONFIG_UPDATE_SUCCESS) {
      server_config_snapshot_ = committed;
      FillLiveConversionConfig(ExtractLiveConversionSettings(committed),
                               &live_conversion_config_);
      FillZenzConfig(ExtractZenzSettings(committed), &zenz_config_);
      FillLearningConfig(ExtractLearningSettings(committed), &learning_config_);
      return;
    }
    if (result != mozc::commands::Output::CONFIG_UPDATE_CONFLICT) {
      FCITX_WARN() << "Failed to save Mozkey server settings for " << path
                   << ": CompareAndSet result " << static_cast<int>(result);
      // The outcome may be unknown; resync the display with the server.
      RefreshServerConfigSnapshot();
      return;
    }
    // Conflict: another writer saved between our read and the
    // compare-and-set.  Loop to re-read and re-apply only the fields the
    // user edited here onto the newer config.
  }
  FCITX_WARN() << "Failed to save Mozkey server settings for " << path
               << ": repeated config conflicts";
  RefreshServerConfigSnapshot();
}
void MozcEngine::activate(const fcitx::InputMethodEntry& /*entry*/,
                          fcitx::InputContextEvent& event) {
  auto* ic = event.inputContext();
  auto* mozc_state = mozcState(ic);
  mozc_state->FocusIn(event);
  ic->statusArea().addAction(StatusGroup::InputMethod, &toolAction_);
}
void MozcEngine::deactivate(const fcitx::InputMethodEntry& /*entry*/,
                            fcitx::InputContextEvent& event) {
  auto* ic = event.inputContext();
  deactivating_ = true;
  auto* mozc_state = mozcState(ic);
  mozc_state->FocusOut(event);
  deactivating_ = false;
}
void MozcEngine::keyEvent(const InputMethodEntry& entry, KeyEvent& event) {
  auto* mozc_state = mozcState(event.inputContext());

  const auto& group = instance_->inputMethodManager().currentGroup();
  std::string layout = group.layoutFor(entry.uniqueName());
  if (layout.empty()) {
    layout = group.defaultLayout();
  }

  const bool isJP = (layout == "jp" || layout.starts_with("jp-"));

  if (mozc_state->ProcessKeyEvent(event.rawKey().sym(), event.rawKey().code(),
                                  event.rawKey().states(), isJP,
                                  event.isRelease())) {
    event.filterAndAccept();
  }
}

void MozcEngine::reset(const InputMethodEntry& /*entry*/,
                       InputContextEvent& event) {
  auto* mozc_state = mozcState(event.inputContext());
  mozc_state->Reset();
}

void MozcEngine::save() {
  // SyncData is not tied to an input domain.  Use a short-lived maintenance
  // client so no engine-global session can ever be shared by InputContexts.
  if (std::unique_ptr<MozcClientInterface> client = createClient()) {
    client->SyncData();
  }
}

std::string MozcEngine::subMode(const fcitx::InputMethodEntry& /*entry*/,
                                fcitx::InputContext& ic) {
  auto* mozc_state = mozcState(&ic);
  std::string sub_mode =
      _(kPropCompositionModes[mozc_state->GetCompositionMode()].description);
  if (mozc_state->IsSecureInput()) {
    // Windows draws a shield over the mode icon for private input.  The tray
    // icon of Fcitx is a themed icon name, so the mark goes into the sub mode
    // text (tray tooltip, input method information) instead.
    sub_mode += " (";
    sub_mode += _("Protected input");
    sub_mode += ")";
  }
  return sub_mode;
}

std::string MozcEngine::subModeIconImpl(
    const fcitx::InputMethodEntry& /*unused*/, fcitx::InputContext& ic) {
  auto* mozc_state = mozcState(&ic);
  return _(kPropCompositionModes[mozc_state->GetCompositionMode()].icon);
}

MozcState* MozcEngine::mozcState(InputContext* ic) {
  return ic->propertyFor(&factory_);
}

void MozcEngine::compositionModeUpdated(InputContext* ic) {
  for (const auto& modeAction : modeActions_) {
    modeAction->update(ic);
  }
  ic->updateUserInterface(UserInterfaceComponent::StatusArea);
}

AddonInstance* MozcEngine::clipboardAddon() { return clipboard(); }

}  // namespace fcitx
