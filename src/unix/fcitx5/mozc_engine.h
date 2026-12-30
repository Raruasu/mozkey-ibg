/*
 * Copyright (C) 2017~2017 by CSSlayer
 * wengxt@gmail.com
 * Modified by the Mozkey contributors on 2026-07-17 for the Grimodex Linux
 * integration and per-input-context session ownership.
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
#ifndef _FCITX_UNIX_FCITX5_MOZC_ENGINE_H_
#define _FCITX_UNIX_FCITX5_MOZC_ENGINE_H_

#include <fcitx-config/configuration.h>
#include <fcitx-config/enum.h>
#include <fcitx-config/option.h>
#include <fcitx-config/rawconfig.h>
#include <fcitx-utils/handlertable.h>
#include <fcitx-utils/key.h>
#include <fcitx-utils/stringutils.h>
#include <fcitx/action.h>
#include <fcitx/addonfactory.h>
#include <fcitx/addoninstance.h>
#include <fcitx/addonmanager.h>
#include <fcitx/event.h>
#include <fcitx/inputcontextmanager.h>
#include <fcitx/inputcontextproperty.h>
#include <fcitx/inputmethodengine.h>
#include <fcitx/instance.h>
#include <fcitx/menu.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/file_util.h"
#include "base/system_util.h"
#include "protocol/commands.pb.h"
#include "protocol/config.pb.h"
#include "unix/fcitx5/grimodex_consumer_registrar.h"
#include "unix/fcitx5/i18nwrapper.h"
#include "unix/fcitx5/mozc_client_interface.h"
#include "unix/fcitx5/mozc_client_pool.h"
#include "unix/fcitx5/mozc_state.h"
#include "unix/fcitx5/server_config_bridge.h"

namespace fcitx {

class MozcResponseParser;
class MozcEngine;

enum class ExpandMode { Always, OnFocus, Hotkey };

using CompositionMode = mozc::commands::CompositionMode;

FCITX_CONFIG_ENUM_NAME_WITH_I18N(ExpandMode, N_("Always"), N_("On Focus"),
                                 N_("Hotkey"));

FCITX_CONFIG_ENUM_NAME_WITH_I18N(CompositionMode, N_("Direct"), N_("Hiragana"),
                                 N_("Full Katakana"), N_("Half ASCII"),
                                 N_("Full ASCII"), N_("Half Katakana"));

// Server settings (mozc_server config1.db) exposed as sub-config pages.
// The values are filled from the server config when a page is opened and
// saved back with CompareAndSet; they are never stored in the fcitx5 INI
// file.  Defaults below are the Mozkey product defaults, shown only
// until the first successful read from the server.  Integer ranges mirror
// the Qt configuration dialog; keep them in sync with
// server_config_bridge.cc.

using MozkeyHistoryLearningLevel = mozc::config::Config::HistoryLearningLevel;

FCITX_CONFIG_ENUM_NAME_WITH_I18N(MozkeyHistoryLearningLevel,
                                 N_("Learn from history"),
                                 N_("Use history without recording"),
                                 N_("Do not use history"));

FCITX_CONFIGURATION(
    LiveConversionConfig,
    Option<bool> useLiveConversion{this, "UseLiveConversion",
                                   _("Use live conversion"), true};
    Option<int, IntConstrain> liveConversionDelay{
        this, "LiveConversionDelay", _("Live conversion delay (ms)"), 228,
        IntConstrain(0, 1000)};
    Option<int, IntConstrain> liveConversionMinKeyLength{
        this, "LiveConversionMinKeyLength",
        _("Minimum reading length for live conversion"), 2,
        IntConstrain(1, 20)};
    Option<bool> showLiveConversionReading{
        this, "ShowLiveConversionReading",
        _("Show the reading during live conversion"), true};
    Option<bool> showCandidateWindowOnInitialConversion{
        this, "ShowCandidateWindowOnInitialConversion",
        _("Show candidate window on first conversion"), true};
    Option<bool> deferLiveConversionDisplayUntilZenzResult{
        this, "DeferLiveConversionDisplayUntilZenzResult",
        _("Wait for Zenz result before showing live conversion"), false};
    Option<int, IntConstrain> zenzDeferredPresentationTimeout{
        this, "ZenzDeferredPresentationTimeout",
        _("Maximum wait for Zenz result (ms)"), 250, IntConstrain(0, 3000)};);

FCITX_CONFIGURATION(
    ZenzConfig,
    Option<bool> useZenzLiveCorrection{this, "UseZenzLiveCorrection",
                                       _("Use Zenz live correction"), true};
    Option<int, IntConstrain> zenzLiveCorrectionDelay{
        this, "ZenzLiveCorrectionDelay", _("Zenz correction delay (ms)"), 700,
        IntConstrain(0, 5000)};
    Option<int, IntConstrain> zenzLiveCorrectionTimeout{
        this, "ZenzLiveCorrectionTimeout", _("Zenz correction timeout (ms)"),
        180, IntConstrain(0, 1000)};
    Option<int, IntConstrain> zenzLiveCorrectionMinKeyLength{
        this, "ZenzLiveCorrectionMinKeyLength",
        _("Minimum reading length for Zenz correction"), 2,
        IntConstrain(2, 20)};
    Option<int, IntConstrain> zenzLiveCorrectionLeftContextLength{
        this, "ZenzLiveCorrectionLeftContextLength",
        _("Left context length for Zenz (characters)"), 24,
        IntConstrain(0, 128)};
    Option<bool> useZenzLiveCorrectionRightContext{
        this, "UseZenzLiveCorrectionRightContext",
        _("Use right context for Zenz correction"), true};
    Option<int, IntConstrain> zenzLiveCorrectionRightContextLength{
        this, "ZenzLiveCorrectionRightContextLength",
        _("Right context length for Zenz (characters)"), 6,
        IntConstrain(0, 128)};
    Option<bool> useZenzSyntheticCandidate{
        this, "UseZenzSyntheticCandidate",
        _("Allow Zenz candidates not in the Mozc candidate list"), true};
    Option<std::string> zenzLiveCorrectionProfile{
        this, "ZenzLiveCorrectionProfile", _("Zenz profile"), ""};
    Option<std::string> zenzLiveCorrectionTopic{this, "ZenzLiveCorrectionTopic",
                                                _("Zenz topic"), ""};
    Option<std::string> zenzLiveCorrectionStyle{this, "ZenzLiveCorrectionStyle",
                                                _("Zenz style"), ""};
    Option<std::string> zenzLiveCorrectionSettings{
        this, "ZenzLiveCorrectionSettings", _("Zenz settings"), ""};
    Option<bool> useZenzAutoBlockRejectedCorrection{
        this, "UseZenzAutoBlockRejectedCorrection",
        _("Automatically block repeatedly rejected Zenz corrections"), true};
    Option<int, IntConstrain> zenzAutoBlockRejectThreshold{
        this, "ZenzAutoBlockRejectThreshold",
        _("Rejected corrections needed to block"), 1, IntConstrain(1, 999)};
    Option<int, IntConstrain> zenzAutoBlockMinimumRejectPercentage{
        this, "ZenzAutoBlockMinimumRejectPercentage",
        _("Minimum rejection rate to block (%)"), 50, IntConstrain(1, 100)};
    Option<bool> allowZenzEmojiChanges{this, "AllowZenzEmojiChanges",
                                       _("Allow Zenz to change emoji"), false};
    Option<bool> useZenzStrictReadingPreservation{
        this, "UseZenzStrictReadingPreservation",
        _("Strictly preserve the reading in Zenz corrections"), false};);

FCITX_CONFIGURATION(
    LearningConfig,
    Option<bool> useZenzFeedbackRecording{this, "UseZenzFeedbackRecording",
                                          _("Record Zenz feedback"), true};
    Option<bool> useZenzFeedbackReuse{this, "UseZenzFeedbackReuse",
                                      _("Reuse recorded Zenz feedback"), true};
    Option<bool> useZenzMozcHistoryLearning{
        this, "UseZenzMozcHistoryLearning",
        _("Learn Mozc history from accepted Zenz corrections"), true};
    Option<bool> preserveLearningOnCommitUndo{
        this, "PreserveLearningOnCommitUndo",
        _("Keep learning when a commit is undone"), false};
    Option<bool> useDirectCommit{this, "UseDirectCommit",
                                 _("Use direct commit"), false};
    OptionWithAnnotation<MozkeyHistoryLearningLevel,
                         MozkeyHistoryLearningLevelI18NAnnotation>
        historyLearningLevel{this, "HistoryLearningLevel",
                             _("History learning"),
                             mozc::config::Config::DEFAULT_HISTORY};
    Option<bool> useHistorySuggest{this, "UseHistorySuggest",
                                   _("Use history suggestions"), true};
    Option<bool> useDictionarySuggest{this, "UseDictionarySuggest",
                                      _("Use dictionary suggestions"), true};
    Option<int, IntConstrain> suggestionsSize{this, "SuggestionsSize",
                                              _("Number of suggestions"), 3,
                                              IntConstrain(1, 9)};
    Option<bool> showConversionStatusIndicator{
        this, "ShowConversionStatusIndicator",
        _("Show conversion status indicator"), true};
    Option<bool> useModeIndicator{this, "UseModeIndicator",
                                  _("Show mode indicator"), true};);

FCITX_CONFIGURATION(
    MozcEngineConfig, const std::string toolPath_ = mozc::FileUtil::JoinPath(
                          mozc::SystemUtil::GetServerDirectory(), "mozc_tool");
    std::string toolCommand(const char* arg) {
      return stringutils::concat(toolPath_, " ", arg);
    }

    OptionWithAnnotation<CompositionMode, CompositionModeI18NAnnotation>
        initialMode{this, "InitialMode", _("Initial Mode"),
                    mozc::commands::HIRAGANA};
    Option<bool> verticalList{this, "Vertical", _("Vertical candidate list"),
                              true};
    OptionWithAnnotation<ExpandMode, ExpandModeI18NAnnotation> expandMode{
        this, "ExpandMode",
        _("Expand Usage (Requires vertical candidate list)"),
        ExpandMode::OnFocus};
    Option<bool> preeditCursorPositionAtBeginning{
        this, "PreeditCursorPositionAtBeginning",
        _("Fix embedded preedit cursor at the beginning of the preedit"),
        false};
    Option<Key> expand{this, "ExpandKey", _("Hotkey to expand usage"),
                       Key("Control+Alt+H")};
    Option<bool> showConversionStatus{
        this, "ShowConversionStatus",
        _("Show conversion status (Mozc / Zenz) next to the reading"), true};
    Option<bool> showConversionStatusAlone{
        this, "ShowConversionStatusAlone",
        _("Show conversion status even when nothing else is displayed"), false};
    // Not Control+Alt+P: that is Fcitx's own default hotkey for toggling the
    // embedded preedit, which Fcitx handles before the input method sees it.
    Option<Key> pinCandidateKey{
        this, "PinCandidateKey",
        _("Hotkey to pin the focused candidate to the top, or to unpin it"),
        Key("Control+Shift+P")};

    SubConfigOption liveConversionSettings{
        this, "LiveConversionSettings", _("Live Conversion Settings"),
        "fcitx://config/addon/mozkey-ibg/live-conversion"};
    SubConfigOption zenzSettings{this, "ZenzSettings", _("Zenz Settings"),
                                 "fcitx://config/addon/mozkey-ibg/zenz"};
    SubConfigOption learningSettings{
        this, "LearningSettings", _("Learning and Suggestions Settings"),
        "fcitx://config/addon/mozkey-ibg/learning"};

    ExternalOption configTool{this, "ConfigTool", _("Configuration Tool"),
                              toolCommand("--mode=config_dialog")};
    ExternalOption dictTool{this, "Dictionary Tool", _("Dictionary Tool"),
                            toolCommand("--mode=dictionary_tool")};
    ExternalOption addTool{this, "Add Word", _("Add Word"),
                           toolCommand("--mode=word_register_dialog")};
    ExternalOption aboutTool{this, "About Mozkey", _("About Mozkey"),
                             toolCommand("--mode=about_dialog")};);

class MozcModeSubAction : public SimpleAction {
 public:
  MozcModeSubAction(MozcEngine* engine, mozc::commands::CompositionMode mode);
  bool isChecked(fcitx::InputContext* ic) const override;
  void activate(fcitx::InputContext* ic) override;

 private:
  MozcEngine* engine_;
  mozc::commands::CompositionMode mode_;
};

class MozcEngine final : public InputMethodEngineV2 {
 public:
  MozcEngine(Instance* instance);
  ~MozcEngine();
  Instance* instance() { return instance_; }
  void activate(const InputMethodEntry& entry,
                InputContextEvent& event) override;
  void deactivate(const fcitx::InputMethodEntry& entry,
                  fcitx::InputContextEvent& event) override;
  void keyEvent(const InputMethodEntry& entry, KeyEvent& keyEvent) override;
  void reloadConfig() override;
  void reset(const InputMethodEntry& entry, InputContextEvent& event) override;
  void save() override;
  std::string subMode(const fcitx::InputMethodEntry& /*entry*/,
                      fcitx::InputContext& ic) override;
  std::string subModeIconImpl(const InputMethodEntry& entry,
                              InputContext& ic) override;

  const Configuration* getConfig() const override { return &config_; }
  void setConfig(const RawConfig& config) override;
  const Configuration* getSubConfig(const std::string& path) const override;
  void setSubConfig(const std::string& path, const RawConfig& config) override;

  auto& config() const { return config_; }
  auto factory() const { return &factory_; }

  MozcState* mozcState(InputContext* ic);
  AddonInstance* clipboardAddon();

  void compositionModeUpdated(InputContext* ic);

  void SyncData(bool force);

  bool deactivating() const { return deactivating_; }
  auto* parser() const { return parser_.get(); }
  auto* pool() const { return pool_.get(); }

 private:
  Instance* instance_;
  const std::unique_ptr<MozcResponseParser> parser_;
  std::unique_ptr<MozcClientPool> pool_;
  FactoryFor<MozcState> factory_;
  SimpleAction toolAction_;
  std::vector<std::unique_ptr<MozcModeSubAction>> modeActions_;
  std::unique_ptr<HandlerTableEntry<EventHandler>>
      capabilityAboutToChangeHandle_;
  std::unique_ptr<HandlerTableEntry<EventHandler>> capabilityChangedHandle_;
  std::unique_ptr<mozc::fcitx5::GrimodexConsumerRegistrar>
      grimodex_consumer_registrar_;
  std::unique_ptr<fcitx::EventSourceTime> grimodex_consumer_heartbeat_;

  SimpleAction configToolAction_, dictionaryToolAction_, addWordAction_,
      aboutAction_;
  SimpleAction separatorAction_;
  Menu toolMenu_;
  MozcEngineConfig config_;
  // Server settings pages.  Mutable because getSubConfig() is const
  // but refreshes them (and the snapshot) from the server.
  mutable LiveConversionConfig live_conversion_config_;
  mutable ZenzConfig zenz_config_;
  mutable LearningConfig learning_config_;
  // Last server config snapshot the pages were filled from.  Empty
  // until the first successful read; saving is refused while empty.
  mutable std::optional<mozc::config::Config> server_config_snapshot_;
  mutable bool server_config_unavailable_logged_ = false;
  bool deactivating_ = false;

  bool RefreshServerConfigSnapshot() const;

  FCITX_ADDON_DEPENDENCY_LOADER(clipboard, instance_->addonManager());
};

}  // namespace fcitx

#endif  // _FCITX_UNIX_FCITX5_MOZC_ENGINE_H_
