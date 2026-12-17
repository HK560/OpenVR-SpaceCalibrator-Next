#pragma once

#include <cstddef>
#include <string>
#include <vector>

// 支持的界面语言（En 作为默认回退语言）
enum class Language
{
	En = 0,
	ZhCn = 1,
	ZhTw = 2,
	Ja = 3,
	Ko = 4,
	Es = 5,
	Fr = 6,
	De = 7,
	Ru = 8,
	Pt = 9,
	It = 10,
	Count = 11
};

// 全量 UI 与诊断文案标识符
enum class TextId
{
	// 顶栏与语言选择器
	TabCalibration = 0,
	TabAdvanced,
	StatusUncalibrated,
	StatusCalibrating,
	StatusRefHmdMissing,
	StatusContinuousActive,
	StatusCalibrated,
	LangAutoOption,

	// 设备列表与空间对齐示意
	DeviceTrackingValid,
	DeviceTrackingOffline,
	UnknownDevice,
	Unselected,
	NotDetected,
	FlowRefPrefix,
	FlowTargetPrefix,
	FlowAlignTo,
	NoDevicesInSpace,
	RefSpaceCaption,
	TargetSpaceCaption,
	SelectRefSpace,
	NoSecondTrackingSpace,
	NoTrackedDevicesTitle,
	NoTrackedDevicesDesc,
	IdentifyButton,
	IdentifyingButton,
	BtnRefreshDevices,

	// 校准配置与主按钮
	SampleSpeedCaption,
	SpeedFast,
	SpeedSlow,
	SpeedVerySlow,
	AlgorithmCaption,
	AlgoStandard,
	AlgoTimeAligned,
	ContinuousCalibrationTitle,
	ContinuousHintNeedProfile,
	ContinuousHintSelected,
	ContinuousHintDefault,
	BtnCalibrating,
	BtnStartContinuous,
	BtnStartCalibration,
	ReadyHintSelectDevices,

	// 三步引导与上次校准摘要
	GuideStep1,
	GuideStep2,
	GuideStep3,
	LastQualityCaption,
	MetricRotationRms,
	MetricPositionRms,
	MetricInlierRatio,
	TimeAlignedDelayCorrected,
	TimeAlignedLeadCorrected,
	LastFailureCaption,

	// 高级与边界页
	ManualEditTitle,
	ManualEditSubtitle,
	ManualEditNeedProfile,
	YawLabelDeg,
	PitchLabelDeg,
	RollLabelDeg,
	GimbalLockWarning,
	OffsetXLabel,
	OffsetYLabel,
	OffsetZLabel,
	ScaleLabel,
	BtnSaveChanges,
	BtnRevert,
	ChaperoneTitle,
	ChaperoneSubtitle,
	BtnCopyChaperone,
	BtnPasteChaperone,
	AutoApplyChaperone,
	NoSavedChaperone,
	MaintenanceTitle,
	MaintenanceSubtitle,
	RememberLastDevicesTitle,
	RememberLastDevicesHint,
	BtnClearCalibration,
	BtnConfirmClear,

	// 校准进度弹窗与速度尺
	ModalCalibratingTitle,
	ModalCompletedTitle,
	ModalIncompleteTitle,
	TagReference,
	TagTarget,
	DefaultGuidanceTitle,
	DefaultGuidanceDetail,
	ValidSamplesCaption,
	LiveAngularSpeedCaption,
	SpeedStateGood,
	SpeedStateTooFast,
	SpeedStateTooSlow,
	SpeedStateIdle,
	SpeedGaugeIdealZone,
	OrientationCoverageCaption,
	CoveragePending,
	CoverageSufficient,
	CoverageProgressFmt,
	CalibrationResultsCaption,
	ValidInliersCaption,
	TemporalOffsetCaption,
	CalibrationFailedCaption,
	CalibrationFailedFallback,
	DetailLog,
	BtnCancelCalibration,
	BtnRetryCalibration,
	BtnClose,
	BtnDone,

	// 底部栏与离线预览
	FooterOverlayHint,
	FooterPreviewHint,
	PreviewStateLabel,
	PreviewUncalibrated,
	PreviewCalibrated,
	PreviewCalibratingGood,
	PreviewCalibratingTooFast,
	PreviewCalibratingNeedAngles,
	PreviewCalibratingTrackingLost,
	PreviewCalibratedModal,
	PreviewContinuousRunning,
	PreviewContinuousWarning,

	// 持续校准监控视图
	ContinuousViewTitle,
	ContinuousViewSubtitle,
	UptimeFmt,
	ContinuousWaitingStatus,
	BindingBannerFmt,
	SlidingWindowSamplesCaption,
	AutoSolveThresholdFmt,
	LastDeltaRotationCaption,
	LastDeltaTranslationCaption,
	DeltaRotationRmsCaption,
	DeltaPositionRmsCaption,
	StatSmoothUpdates,
	StatSolveCount,
	StatRejectedSpikes,
	StatAutoSaved,
	ActiveTransformCaption,
	YawShort,
	PitchShort,
	RollShort,
	ScaleShort,
	RealtimeLogCaption,
	RecentInliersFmt,
	WaitingFirstSolve,
	BtnExitContinuous,

	// 校准失败原因
	FailureNotEnoughSamples,
	FailureNoValidPairs,
	FailureRotationSolveFailed,
	FailureLowCoverage,
	FailureIllConditionedTranslation,
	FailureTooManyOutliers,
	FailureNonFiniteResult,
	FailureExcessiveResidual,

	// 实时引导与控制日志
	GuidanceTrackingLostBothTitle,
	GuidanceTrackingLostRefTitle,
	GuidanceTrackingLostTargetTitle,
	GuidanceTrackingLostDetail,
	GuidancePreparingTitle,
	GuidancePreparingDetail,
	GuidanceCheckingTrackingDetail,
	GuidanceTooFastTitle,
	GuidanceTooFastDetail,
	GuidanceSingleAxisTitle,
	GuidanceSingleAxisDetail,
	GuidanceRetryingDetail,
	GuidanceSmallMotionTitle,
	GuidanceSmallMotionDetail,
	GuidanceTooSlowTitle,
	GuidanceTooSlowDetail,
	GuidanceGoodTitle,
	GuidanceGoodDetail,
	GuidanceCancelledTitle,
	GuidanceCancelledDetail,
	GuidanceDevicesNotReadyTitle,
	GuidanceDevicesNotReadyDetail,
	GuidanceTrackingLostTimeoutTitle,
	GuidanceTrackingLostTimeoutDetail,
	GuidanceTimeoutTitle,
	GuidanceTimeoutDetail,
	GuidanceSucceededTitle,
	GuidanceSucceededDetail,

	LogRefDeviceInfoFmt,
	LogTargetDeviceInfoFmt,
	LogMissingRefDevice,
	LogRefNotTracking,
	LogMissingTargetDevice,
	LogTargetNotTracking,
	LogCalibrationAborted,
	LogStartTimeAligned,
	LogStartOriginal,
	LogMoveSlowlyTip,
	LogTrackingTemporarilyLost,
	LogTrackingLostAborted,
	LogTimeoutInsufficientCoverage,
	LogCalibrationCompleteMetricsFmt,
	LogTimeOffsetLagFmt,
	LogTimeOffsetLeadFmt,
	LogTimeOffsetFallback,
	LogCalibrationSaved,
	LogRetryCollectingFmt,
	LogCalibrationCancelled,
	LogCollectingSamples,

	// 持续校准状态与日志
	ContStatusPausedHmd,
	ContStatusPausedMissingSerial,
	ContStatusPausedDeviceNotFound,
	ContStatusRunning,
	ContStatusWaiting,
	ContStatusUpdated,
	ContStatusRejected,
	ContStatusInvalid,
	ContLogEntered,
	ContLogStarted,
	ContLogUpdatedFmt,
	ContLogRejectedFmt,
	ContLogInvalid,
	ContLogPersisted,
	ContLogPreviewTargetLost,

	// 系统与 IPC 错误弹窗
	ErrRuntimeTitle,
	ErrGlfwInitFailed,
	ErrWindowCreateFailed,
	ErrFramebufferIncomplete,
	ErrAnotherInstanceRunning,
	ErrCreateOverlayFailedFmt,
	ErrReadSteamVRSettingFmt,
	ErrWriteSteamVRSettingFmt,
	ErrOpenVRInitFmt,
	ErrOpenVRInterfaceOutdatedFmt,
	ErrDriverUnavailable,
	ErrSetPipeModeFmt,
	ErrDriverVersionMismatchFmt,
	ErrWriteIPCRequestFmt,
	ErrReadIPCResponseFmt,
	ErrInvalidIPCResponseSizeFmt,

	Count
};

// 语言元数据查询
const char *LanguageCode(Language lang);
const char *LanguageNativeName(Language lang);

// 语言偏好规范化与解析（合法值："auto", "en", "zh-CN", "zh-TW", "ja", "ko"）
std::string NormalizeLanguagePreference(const std::string &pref);
bool TryParseExplicitLanguage(const std::string &pref, Language &outLang);

// BCP-47 语言标签匹配与系统语言检测
Language ResolveLanguageFromTag(const std::string &bcp47Tag, bool *outMatched = nullptr);
Language ResolveLanguageFromPreferredTags(const std::vector<std::string> &tags);
Language DetectSystemLanguage();
Language GetDetectedSystemLanguage();

// 运行时语言状态管理
void SetLanguagePreference(const std::string &pref);
const std::string &GetLanguagePreference();
Language GetActiveLanguage();
bool ConsumeLocalizationFontsDirty();

// 本地化文案查询与格式化
const char *Tr(TextId id);
const char *TrFor(Language lang, TextId id);
std::string TrFormat(TextId id, ...);

// 字形收集辅助，用于 ImGui 按需构建字体图集
std::string CollectGlyphTextForLanguage(Language lang);
std::string CollectLanguageNativeNameGlyphs(Language lang);
