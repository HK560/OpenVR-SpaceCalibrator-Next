#pragma once

#include <imgui/imgui.h>
#include "CalibrationController.h"
#include "Localization.h"

// 界面三档字体指针集合
struct UIFonts
{
	ImFont *regular = nullptr;
	ImFont *heading = nullptr;
	ImFont *small = nullptr;
};

UIFonts &GetUIFonts();

// 扁平精密深色主题色板
namespace UIColors
{
	// 层级底色
	const ImVec4 CanvasBg(0.067f, 0.075f, 0.090f, 1.0f);       // #111317 主画布
	const ImVec4 SurfaceBg(0.094f, 0.110f, 0.137f, 1.0f);      // #181C23 区块浅底
	const ImVec4 SurfaceElevated(0.118f, 0.137f, 0.173f, 1.0f);// #1E232C 选中行/悬浮底
	const ImVec4 ControlBg(0.133f, 0.157f, 0.200f, 1.0f);      // #222833 交互控件面
	const ImVec4 ControlHover(0.165f, 0.192f, 0.251f, 1.0f);   // #2A3140 悬停
	const ImVec4 ControlActive(0.196f, 0.231f, 0.302f, 1.0f);  // #323B4D 按下
	const ImVec4 Divider(0.173f, 0.204f, 0.259f, 1.0f);        // #2C3442 极细分割线

	// 文字色
	const ImVec4 TextPrimary(0.929f, 0.941f, 0.961f, 1.0f);    // #EDF0F5 主文字
	const ImVec4 TextSecondary(0.557f, 0.588f, 0.643f, 1.0f);  // #8E96A4 次要文字
	const ImVec4 TextDisabled(0.376f, 0.408f, 0.467f, 1.0f);   // #606877 禁用文字

	// 强调与语义色
	const ImVec4 Accent(0.184f, 0.608f, 1.000f, 1.0f);         // #2F9BFF 工业青蓝主强调
	const ImVec4 AccentHover(0.286f, 0.663f, 1.000f, 1.0f);    // #49A9FF 悬停
	const ImVec4 AccentActive(0.133f, 0.514f, 0.890f, 1.0f);   // #2283E3 按下
	const ImVec4 Success(0.180f, 0.761f, 0.494f, 1.0f);        // #2EC27E 正常/理想
	const ImVec4 Warning(0.941f, 0.647f, 0.188f, 1.0f);        // #F0A530 警告/调速
	const ImVec4 Danger(0.902f, 0.282f, 0.282f, 1.0f);         // #E64848 丢失/失败
}

// 字体加载与扁平主题应用
void LoadUIFonts(ImFontAtlas *fonts, Language language);
void ApplyFlatTheme();

// 文本截断与极简地球图标绘制
void DrawTruncatedText(
	ImDrawList *drawList,
	ImFont *font,
	float fontSize,
	const ImVec2 &pos,
	ImU32 color,
	const char *text,
	float maxWidth);
void DrawGlobeIcon(
	ImDrawList *drawList,
	const ImVec2 &center,
	float size,
	ImU32 color);

// 扁平设备图标类型
enum class UIDeviceIconType
{
	Hmd,
	LeftController,
	RightController,
	Controller,
	Tracker,
	Generic
};

// 顶栏页签（带激活态底部指示条）
bool DrawNavTab(const char *id, const char *label, bool active);

// 顶栏右侧轻量状态徽标（状态圆点 + 文案）
void DrawStatusBadge(const char *label, const ImVec4 &dotColor);

// 扁平分段选择器
bool DrawSegmentedControl(
	const char *id,
	const char *const *labels,
	int count,
	int *selectedIndex,
	float width,
	float height = 38.0f);

// 扁平圆角滑动开关
bool DrawToggleSwitch(const char *id, bool *value, bool disabled = false);

// 极简几何线框设备图标
void DrawDeviceIcon(
	ImDrawList *drawList,
	const ImVec2 &center,
	float size,
	UIDeviceIconType type,
	ImU32 color);

// 扁平设备列表行（图标 + 型号/序列号 + 实时追踪状态灯）
bool DrawDeviceRow(
	const char *id,
	UIDeviceIconType iconType,
	const char *model,
	const char *serial,
	bool selected,
	bool trackingValid,
	float width);

// 空间对齐方向示意条（目标空间 -> 参考空间）
void DrawAlignmentFlowBar(const char *refSystem, const char *targetSystem, float width);

// 未校准时的 3 步极简横向矢量图解
void DrawThreeStepGuide(float width);

// 扁平圆角进度条
void DrawFlatProgressBar(float fraction, float width, float height, const ImVec4 &fillColor);

// 实时角速度理想区间尺（0 ~ 240 °/s）
void DrawSpeedGauge(double angularSpeedDegPerSec, CalibrationSpeedState speedState, float width);

// 校准进行中的立体 8 字动态矢量引导图
void DrawFigureEightGuide(
	const CalibrationLiveTelemetry &telemetry,
	double timeSeconds,
	float width,
	float height);
