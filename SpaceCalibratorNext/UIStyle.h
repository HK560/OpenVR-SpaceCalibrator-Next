#pragma once

#include <imgui/imgui.h>
#include "CalibrationController.h"
#include "Localization.h"

// 界面四档字体指针集合（small / regular / heading / metric）
struct UIFonts
{
	ImFont *regular = nullptr;
	ImFont *heading = nullptr;
	ImFont *small = nullptr;
	ImFont *metric = nullptr;
};

UIFonts &GetUIFonts();

// 高对比度扁平精密深色主题色板（针对 SteamVR 光学显示优化）
namespace UIColors
{
	// 层级底色
	const ImVec4 CanvasBg(0.067f, 0.075f, 0.090f, 1.0f);        // #111317 主画布
	const ImVec4 SurfaceBg(0.098f, 0.118f, 0.149f, 1.0f);       // #191E26 区块浅底
	const ImVec4 SurfaceElevated(0.133f, 0.161f, 0.212f, 1.0f); // #222936 选中行/悬浮底
	const ImVec4 ControlBg(0.141f, 0.169f, 0.216f, 1.0f);       // #242B37 交互控件面
	const ImVec4 ControlHover(0.176f, 0.212f, 0.275f, 1.0f);    // #2D3646 悬停
	const ImVec4 ControlActive(0.212f, 0.255f, 0.329f, 1.0f);   // #364154 按下
	const ImVec4 Divider(0.188f, 0.224f, 0.286f, 1.0f);         // #303949 极细分割线

	// 文字色
	const ImVec4 TextPrimary(0.961f, 0.969f, 0.980f, 1.0f);     // #F5F7FA 主文字 (>16:1)
	const ImVec4 TextSecondary(0.663f, 0.698f, 0.761f, 1.0f);   // #A9B2C2 次要文字 (>7.5:1)
	const ImVec4 TextDisabled(0.467f, 0.506f, 0.580f, 1.0f);    // #778194 禁用文字 (>4.5:1)

	// 强调与语义色
	const ImVec4 Accent(0.220f, 0.627f, 1.000f, 1.0f);          // #38A0FF 工业青蓝主强调
	const ImVec4 AccentHover(0.341f, 0.690f, 1.000f, 1.0f);     // #57B0FF 悬停
	const ImVec4 AccentActive(0.141f, 0.533f, 0.910f, 1.0f);    // #2488E8 按下
	const ImVec4 Success(0.204f, 0.827f, 0.545f, 1.0f);         // #34D38B 正常/理想
	const ImVec4 Warning(0.961f, 0.690f, 0.255f, 1.0f);         // #F5B041 警告/调速
	const ImVec4 Danger(0.941f, 0.337f, 0.337f, 1.0f);          // #F05656 丢失/失败
}

// 统一交互控件尺寸常量（逻辑像素）
namespace UIMetrics
{
	constexpr float kToggleSwitchWidth = 56.0f;
	constexpr float kToggleSwitchHeight = 30.0f;
	constexpr float kNavTabHeight = 46.0f;
	constexpr float kTopPillHeight = 38.0f;
}

// 字体加载、逻辑字号查询与扁平主题应用
void LoadUIFonts(ImFontAtlas *fonts, Language language, float supersample = 1.0f);
float GetFontLogicalSize(const ImFont *font);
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
float CalcStatusBadgeWidth(const char *label);
void DrawStatusBadge(const char *label, const ImVec4 &dotColor);

// 扁平分段选择器
bool DrawSegmentedControl(
	const char *id,
	const char *const *labels,
	int count,
	int *selectedIndex,
	float width,
	float height = 46.0f);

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
void DrawThreeStepGuide(float width, float height = 148.0f);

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
