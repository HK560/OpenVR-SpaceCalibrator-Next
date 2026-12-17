#include "stdafx.h"
#include "UIStyle.h"
#include "EmbeddedFiles.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace
{
	UIFonts g_uiFonts;

	// ImFontAtlas::AddFontFromFileTTF 仅保存指针，必须在 Build() 之前保持有效
	ImVector<ImWchar> g_regularRanges;
	ImVector<ImWchar> g_compactRanges;
	ImVector<ImWchar> g_metricRanges;
	ImVector<ImWchar> g_nativeNameMergeRanges[static_cast<size_t>(Language::Count)];

	const char *FindFirstExistingWindowsFont(const char *const *candidates, size_t count, char *buffer, size_t bufferSize)
	{
		char windowsDir[MAX_PATH];
		const UINT len = GetWindowsDirectoryA(windowsDir, MAX_PATH);
		if (len == 0 || len >= MAX_PATH)
			return nullptr;

		for (size_t i = 0; i < count; ++i)
		{
			snprintf(buffer, bufferSize, "%s\\Fonts\\%s", windowsDir, candidates[i]);
			if (GetFileAttributesA(buffer) != INVALID_FILE_ATTRIBUTES)
				return buffer;
		}
		return nullptr;
	}

	const char *FindFontPathForLanguage(Language language, char *buffer, size_t bufferSize)
	{
		static const char *const kZhCnCandidates[] = { "msyh.ttc", "msyh.ttf", "simhei.ttf", "simsun.ttc", "segoeui.ttf" };
		static const char *const kZhTwCandidates[] = { "msjh.ttc", "msjh.ttf", "mingliub.ttc", "msyh.ttc", "segoeui.ttf" };
		static const char *const kJaCandidates[] = { "YuGothM.ttc", "YuGothR.ttc", "meiryo.ttc", "msgothic.ttc", "msyh.ttc", "segoeui.ttf" };
		static const char *const kKoCandidates[] = { "malgun.ttf", "gulim.ttc", "segoeui.ttf" };
		static const char *const kWesternCandidates[] = { "segoeui.ttf", "arial.ttf", "tahoma.ttf", "msyh.ttc" };

		switch (language)
		{
		case Language::ZhCn:
			return FindFirstExistingWindowsFont(kZhCnCandidates, sizeof(kZhCnCandidates) / sizeof(kZhCnCandidates[0]), buffer, bufferSize);
		case Language::ZhTw:
			return FindFirstExistingWindowsFont(kZhTwCandidates, sizeof(kZhTwCandidates) / sizeof(kZhTwCandidates[0]), buffer, bufferSize);
		case Language::Ja:
			return FindFirstExistingWindowsFont(kJaCandidates, sizeof(kJaCandidates) / sizeof(kJaCandidates[0]), buffer, bufferSize);
		case Language::Ko:
			return FindFirstExistingWindowsFont(kKoCandidates, sizeof(kKoCandidates) / sizeof(kKoCandidates[0]), buffer, bufferSize);
		case Language::En:
		case Language::Es:
		case Language::Fr:
		case Language::De:
		case Language::Ru:
		case Language::Pt:
		case Language::It:
		default:
			return FindFirstExistingWindowsFont(kWesternCandidates, sizeof(kWesternCandidates) / sizeof(kWesternCandidates[0]), buffer, bufferSize);
		}
	}

	// 西文正文优先选用 Semibold 字重，防止在 VR 头显内细笔画发虚
	const char *FindRegularBodyFontPathForLanguage(Language language, char *buffer, size_t bufferSize)
	{
		static const char *const kWesternSemiboldCandidates[] = { "seguisb.ttf", "segoeui.ttf", "arial.ttf", "tahoma.ttf", "msyh.ttc" };

		switch (language)
		{
		case Language::ZhCn:
		case Language::ZhTw:
		case Language::Ja:
		case Language::Ko:
			return FindFontPathForLanguage(language, buffer, bufferSize);
		case Language::En:
		case Language::Es:
		case Language::Fr:
		case Language::De:
		case Language::Ru:
		case Language::Pt:
		case Language::It:
		default:
			return FindFirstExistingWindowsFont(
				kWesternSemiboldCandidates,
				sizeof(kWesternSemiboldCandidates) / sizeof(kWesternSemiboldCandidates[0]),
				buffer,
				bufferSize);
		}
	}

	// 标题与指标大字优先选用 Bold 字重
	const char *FindBoldFontPathForLanguage(Language language, char *buffer, size_t bufferSize)
	{
		static const char *const kZhCnBold[] = { "msyhbd.ttc", "msyh.ttc", "simhei.ttf", "segoeuib.ttf", "segoeui.ttf" };
		static const char *const kZhTwBold[] = { "msjhbd.ttc", "msjh.ttc", "msyhbd.ttc", "segoeuib.ttf" };
		static const char *const kJaBold[] = { "YuGothB.ttc", "YuGothM.ttc", "meiryob.ttc", "meiryo.ttc", "segoeuib.ttf" };
		static const char *const kKoBold[] = { "malgunbd.ttf", "malgun.ttf", "segoeuib.ttf" };
		static const char *const kWesternBold[] = { "segoeuib.ttf", "seguisb.ttf", "arialbd.ttf", "segoeui.ttf" };

		switch (language)
		{
		case Language::ZhCn:
			return FindFirstExistingWindowsFont(kZhCnBold, sizeof(kZhCnBold) / sizeof(kZhCnBold[0]), buffer, bufferSize);
		case Language::ZhTw:
			return FindFirstExistingWindowsFont(kZhTwBold, sizeof(kZhTwBold) / sizeof(kZhTwBold[0]), buffer, bufferSize);
		case Language::Ja:
			return FindFirstExistingWindowsFont(kJaBold, sizeof(kJaBold) / sizeof(kJaBold[0]), buffer, bufferSize);
		case Language::Ko:
			return FindFirstExistingWindowsFont(kKoBold, sizeof(kKoBold) / sizeof(kKoBold[0]), buffer, bufferSize);
		case Language::En:
		case Language::Es:
		case Language::Fr:
		case Language::De:
		case Language::Ru:
		case Language::Pt:
		case Language::It:
		default:
			return FindFirstExistingWindowsFont(kWesternBold, sizeof(kWesternBold) / sizeof(kWesternBold[0]), buffer, bufferSize);
		}
	}

	void BuildMetricGlyphRanges(ImFontAtlas *fonts, ImVector<ImWchar> &outRanges)
	{
		outRanges.clear();
		ImFontAtlas::GlyphRangesBuilder builder;
		builder.AddRanges(fonts->GetGlyphRangesDefault());
		builder.AddText("°%+-/.ms");
		builder.BuildRanges(&outRanges);
	}

	void BuildLanguageGlyphRanges(ImFontAtlas *fonts, Language language, bool includeExtendedRange, ImVector<ImWchar> &outRanges)
	{
		outRanges.clear();
		ImFontAtlas::GlyphRangesBuilder builder;
		builder.AddRanges(fonts->GetGlyphRangesDefault());
		if (includeExtendedRange)
		{
			switch (language)
			{
			case Language::ZhCn:
			case Language::ZhTw:
				builder.AddRanges(fonts->GetGlyphRangesChineseSimplifiedCommon());
				break;
			case Language::Ja:
				builder.AddRanges(fonts->GetGlyphRangesJapanese());
				break;
			case Language::Ko:
				builder.AddRanges(fonts->GetGlyphRangesKorean());
				break;
			case Language::Ru:
				builder.AddRanges(fonts->GetGlyphRangesCyrillic());
				break;
			case Language::En:
			case Language::Es:
			case Language::Fr:
			case Language::De:
			case Language::Pt:
			case Language::It:
			default:
				break;
			}
		}
		const std::string glyphText = CollectGlyphTextForLanguage(language);
		builder.AddText(glyphText.c_str());
		builder.BuildRanges(&outRanges);
	}

	bool NeedsNativeNameGlyphMerge(Language lang)
	{
		return lang != Language::En && lang != Language::De && lang != Language::It;
	}

	void PrepareNativeNameMergeRanges()
	{
		for (size_t i = 0; i < static_cast<size_t>(Language::Count); ++i)
		{
			const Language lang = static_cast<Language>(i);
			g_nativeNameMergeRanges[i].clear();
			if (!NeedsNativeNameGlyphMerge(lang))
				continue;

			ImFontAtlas::GlyphRangesBuilder builder;
			const std::string nativeName = CollectLanguageNativeNameGlyphs(lang);
			builder.AddText(nativeName.c_str());
			builder.BuildRanges(&g_nativeNameMergeRanges[i]);
		}
	}

	void MergeOtherLanguageNativeNames(ImFontAtlas *fonts, Language activeLanguage, float pixelSize)
	{
		for (size_t i = 0; i < static_cast<size_t>(Language::Count); ++i)
		{
			const Language other = static_cast<Language>(i);
			if (other == activeLanguage || !NeedsNativeNameGlyphMerge(other))
				continue;
			if (g_nativeNameMergeRanges[i].empty())
				continue;

			char fontPath[MAX_PATH];
			const char *resolved = FindFontPathForLanguage(other, fontPath, sizeof(fontPath));
			if (!resolved || resolved[0] == '\0')
				continue;

			ImFontConfig mergeCfg;
			mergeCfg.MergeMode = true;
			mergeCfg.OversampleH = 2;
			mergeCfg.OversampleV = 1;
			fonts->AddFontFromFileTTF(resolved, pixelSize, &mergeCfg, g_nativeNameMergeRanges[i].Data);
		}
	}

	ImU32 ColorU32(const ImVec4 &color, float alphaScale = 1.0f)
	{
		ImVec4 c = color;
		c.w *= alphaScale;
		return ImGui::GetColorU32(c);
	}
}

void DrawTruncatedText(
	ImDrawList *drawList,
	ImFont *font,
	float fontSize,
	const ImVec2 &pos,
	ImU32 color,
	const char *text,
	float maxWidth)
{
	if (!text || text[0] == '\0' || maxWidth <= 8.0f)
		return;

	const ImVec2 fullSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text);
	if (fullSize.x <= maxWidth)
	{
		drawList->AddText(font, fontSize, pos, color, text);
		return;
	}

	const char *ellipsis = "...";
	const float ellipsisWidth = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, ellipsis).x;
	const float targetWidth = (std::max)(0.0f, maxWidth - ellipsisWidth);

	const char *end = text;
	while (*end != '\0')
	{
		// 按 UTF-8 字符边界步进，避免截断多字节字符
		const unsigned char c = static_cast<unsigned char>(*end);
		int charLen = 1;
		if ((c & 0xE0) == 0xC0) charLen = 2;
		else if ((c & 0xF0) == 0xE0) charLen = 3;
		else if ((c & 0xF8) == 0xF0) charLen = 4;

		const char *next = end;
		for (int i = 0; i < charLen && *next != '\0'; ++i)
			++next;

		const ImVec2 subSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text, next);
		if (subSize.x > targetWidth)
			break;
		end = next;
	}

	if (end > text)
		drawList->AddText(font, fontSize, pos, color, text, end);
	const ImVec2 prefixSize = (end > text) ? font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text, end) : ImVec2(0.0f, 0.0f);
	drawList->AddText(font, fontSize, ImVec2(pos.x + prefixSize.x, pos.y), color, ellipsis);
}

void DrawGlobeIcon(
	ImDrawList *drawList,
	const ImVec2 &center,
	float size,
	ImU32 color)
{
	const float r = size * 0.44f;
	const float stroke = 1.25f;
	drawList->AddCircle(center, r, color, 20, stroke);
	drawList->AddLine(ImVec2(center.x - r, center.y), ImVec2(center.x + r, center.y), color, stroke);
	drawList->AddLine(ImVec2(center.x, center.y - r), ImVec2(center.x, center.y + r), color, stroke);

	// 绘制左右对称椭圆经线
	const int segs = 12;
	ImVec2 leftPts[13];
	ImVec2 rightPts[13];
	for (int i = 0; i <= segs; ++i)
	{
		const float theta = -3.1415926f * 0.5f + (static_cast<float>(i) / static_cast<float>(segs)) * 3.1415926f;
		const float dx = std::cos(theta) * r * 0.48f;
		const float dy = std::sin(theta) * r;
		leftPts[i] = ImVec2(center.x - dx, center.y + dy);
		rightPts[i] = ImVec2(center.x + dx, center.y + dy);
	}
	drawList->AddPolyline(leftPts, segs + 1, color, false, stroke);
	drawList->AddPolyline(rightPts, segs + 1, color, false, stroke);
}

UIFonts &GetUIFonts()
{
	return g_uiFonts;
}

void LoadUIFonts(ImFontAtlas *fonts, Language language, float supersample)
{
	if (!fonts)
		return;

	const float safeSupersample = (supersample > 0.1f) ? supersample : 1.0f;
	const float invScale = 1.0f / safeSupersample;

	// 四档逻辑字号：small=19 / regular=23.5 / heading=30 / metric=36
	constexpr float kSmallLogicalSize = 19.0f;
	constexpr float kRegularLogicalSize = 23.5f;
	constexpr float kHeadingLogicalSize = 30.0f;
	constexpr float kMetricLogicalSize = 36.0f;

	fonts->TexDesiredWidth = 4096;
	PrepareNativeNameMergeRanges();

	char baseFontPath[MAX_PATH];
	char regularFontPath[MAX_PATH];
	char boldFontPath[MAX_PATH];
	const char *resolvedBase = FindFontPathForLanguage(language, baseFontPath, sizeof(baseFontPath));
	const char *resolvedRegular = FindRegularBodyFontPathForLanguage(language, regularFontPath, sizeof(regularFontPath));
	const char *resolvedBold = FindBoldFontPathForLanguage(language, boldFontPath, sizeof(boldFontPath));

	if (resolvedBase != nullptr && resolvedBase[0] != '\0')
	{
		const char *regularPath = (resolvedRegular && resolvedRegular[0] != '\0') ? resolvedRegular : resolvedBase;
		const char *boldPath = (resolvedBold && resolvedBold[0] != '\0') ? resolvedBold : resolvedBase;

		BuildLanguageGlyphRanges(fonts, language, true, g_regularRanges);
		BuildLanguageGlyphRanges(fonts, language, false, g_compactRanges);
		BuildMetricGlyphRanges(fonts, g_metricRanges);

		const bool isCjk =
			language == Language::ZhCn ||
			language == Language::ZhTw ||
			language == Language::Ja ||
			language == Language::Ko;

		// 1. 正文字体：CJK 扩展字库配合 1.5x 超采样采用 1x oversample 控制图集大小
		ImFontConfig regularCfg;
		regularCfg.OversampleH = isCjk ? 1 : 2;
		regularCfg.OversampleV = 1;
		g_uiFonts.regular = fonts->AddFontFromFileTTF(regularPath, kRegularLogicalSize * safeSupersample, &regularCfg, g_regularRanges.Data);
		MergeOtherLanguageNativeNames(fonts, language, kRegularLogicalSize * safeSupersample);
		if (g_uiFonts.regular)
			g_uiFonts.regular->Scale = invScale;

		// 2. 标题字体（粗体）
		ImFontConfig compactCfg;
		compactCfg.OversampleH = 2;
		compactCfg.OversampleV = 1;
		g_uiFonts.heading = fonts->AddFontFromFileTTF(boldPath, kHeadingLogicalSize * safeSupersample, &compactCfg, g_compactRanges.Data);
		if (g_uiFonts.heading)
			g_uiFonts.heading->Scale = invScale;

		// 3. 辅助小字（19px 常规体）
		g_uiFonts.small = fonts->AddFontFromFileTTF(resolvedBase, kSmallLogicalSize * safeSupersample, &compactCfg, g_compactRanges.Data);
		MergeOtherLanguageNativeNames(fonts, language, kSmallLogicalSize * safeSupersample);
		if (g_uiFonts.small)
			g_uiFonts.small->Scale = invScale;

		// 4. 关键指标大字（36px 粗体，仅紧凑字符集）
		g_uiFonts.metric = fonts->AddFontFromFileTTF(boldPath, kMetricLogicalSize * safeSupersample, &compactCfg, g_metricRanges.Data);
		if (g_uiFonts.metric)
			g_uiFonts.metric->Scale = invScale;
	}
	else
	{
		// 未检测到系统字体时回退至内置字体，确保四档字号指针有效
		g_uiFonts.regular = fonts->AddFontFromMemoryCompressedTTF(DroidSans_compressed_data, DroidSans_compressed_size, kRegularLogicalSize * safeSupersample);
		MergeOtherLanguageNativeNames(fonts, Language::En, kRegularLogicalSize * safeSupersample);
		if (g_uiFonts.regular)
			g_uiFonts.regular->Scale = invScale;

		g_uiFonts.heading = fonts->AddFontFromMemoryCompressedTTF(DroidSans_compressed_data, DroidSans_compressed_size, kHeadingLogicalSize * safeSupersample);
		if (g_uiFonts.heading)
			g_uiFonts.heading->Scale = invScale;

		g_uiFonts.small = fonts->AddFontFromMemoryCompressedTTF(DroidSans_compressed_data, DroidSans_compressed_size, kSmallLogicalSize * safeSupersample);
		MergeOtherLanguageNativeNames(fonts, Language::En, kSmallLogicalSize * safeSupersample);
		if (g_uiFonts.small)
			g_uiFonts.small->Scale = invScale;

		g_uiFonts.metric = fonts->AddFontFromMemoryCompressedTTF(DroidSans_compressed_data, DroidSans_compressed_size, kMetricLogicalSize * safeSupersample);
		if (g_uiFonts.metric)
			g_uiFonts.metric->Scale = invScale;
	}

	ImGui::GetIO().FontDefault = g_uiFonts.regular;
}

float GetFontLogicalSize(const ImFont *font)
{
	if (!font)
		return ImGui::GetFontSize();
	return font->FontSize * font->Scale;
}

void ApplyFlatTheme()
{
	ImGui::StyleColorsDark();
	ImGuiStyle &style = ImGui::GetStyle();

	style.WindowPadding = ImVec2(20.0f, 16.0f);
	style.FramePadding = ImVec2(14.0f, 10.0f);
	style.ItemSpacing = ImVec2(12.0f, 10.0f);
	style.ItemInnerSpacing = ImVec2(10.0f, 8.0f);
	style.WindowRounding = 0.0f;
	style.ChildRounding = 8.0f;
	style.FrameRounding = 8.0f;
	style.PopupRounding = 8.0f;
	style.ScrollbarRounding = 6.0f;
	style.GrabRounding = 6.0f;

	style.WindowBorderSize = 0.0f;
	style.ChildBorderSize = 0.0f;
	style.FrameBorderSize = 0.0f;
	style.PopupBorderSize = 1.0f;
	style.ScrollbarSize = 12.0f;
	style.ButtonTextAlign = ImVec2(0.5f, 0.5f);
	style.AntiAliasedLines = true;
	style.AntiAliasedFill = true;

	ImVec4 *colors = style.Colors;
	colors[ImGuiCol_Text] = UIColors::TextPrimary;
	colors[ImGuiCol_TextDisabled] = UIColors::TextDisabled;
	colors[ImGuiCol_WindowBg] = UIColors::CanvasBg;
	colors[ImGuiCol_ChildBg] = UIColors::SurfaceBg;
	colors[ImGuiCol_PopupBg] = UIColors::SurfaceElevated;
	colors[ImGuiCol_Border] = UIColors::Divider;
	colors[ImGuiCol_BorderShadow] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
	colors[ImGuiCol_FrameBg] = UIColors::ControlBg;
	colors[ImGuiCol_FrameBgHovered] = UIColors::ControlHover;
	colors[ImGuiCol_FrameBgActive] = UIColors::ControlActive;
	colors[ImGuiCol_TitleBg] = UIColors::SurfaceBg;
	colors[ImGuiCol_TitleBgActive] = UIColors::SurfaceBg;
	colors[ImGuiCol_TitleBgCollapsed] = UIColors::SurfaceBg;
	colors[ImGuiCol_ScrollbarBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
	colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.28f, 0.32f, 0.40f, 0.70f);
	colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.36f, 0.41f, 0.50f, 0.90f);
	colors[ImGuiCol_ScrollbarGrabActive] = UIColors::Accent;
	colors[ImGuiCol_CheckMark] = UIColors::Accent;
	colors[ImGuiCol_SliderGrab] = UIColors::Accent;
	colors[ImGuiCol_SliderGrabActive] = UIColors::AccentActive;
	colors[ImGuiCol_Button] = UIColors::ControlBg;
	colors[ImGuiCol_ButtonHovered] = UIColors::ControlHover;
	colors[ImGuiCol_ButtonActive] = UIColors::ControlActive;
	colors[ImGuiCol_Header] = UIColors::SurfaceElevated;
	colors[ImGuiCol_HeaderHovered] = UIColors::ControlHover;
	colors[ImGuiCol_HeaderActive] = UIColors::ControlActive;
	colors[ImGuiCol_Separator] = UIColors::Divider;
	colors[ImGuiCol_SeparatorHovered] = UIColors::Accent;
	colors[ImGuiCol_SeparatorActive] = UIColors::AccentActive;
	colors[ImGuiCol_PlotHistogram] = UIColors::Accent;
	colors[ImGuiCol_PlotHistogramHovered] = UIColors::AccentHover;
	colors[ImGuiCol_ModalWindowDarkening] = ImVec4(0.03f, 0.04f, 0.05f, 0.85f);
	colors[ImGuiCol_NavHighlight] = UIColors::Accent;
}

bool DrawNavTab(const char *id, const char *label, bool active)
{
	ImFont *font = ImGui::GetFont();
	const float fontSize = ImGui::GetFontSize();
	const ImVec2 textSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, label);
	const float tabWidth = textSize.x + 32.0f;
	const float tabHeight = UIMetrics::kNavTabHeight;

	const ImVec2 pos = ImGui::GetCursorScreenPos();
	const bool clicked = ImGui::InvisibleButton(id, ImVec2(tabWidth, tabHeight));
	const bool hovered = ImGui::IsItemHovered();

	ImDrawList *drawList = ImGui::GetWindowDrawList();
	if (hovered && !active)
	{
		drawList->AddRectFilled(
			pos,
			ImVec2(pos.x + tabWidth, pos.y + tabHeight),
			ColorU32(UIColors::SurfaceBg),
			8.0f);
	}

	const ImVec4 textColor = active
		? UIColors::TextPrimary
		: (hovered ? UIColors::TextPrimary : UIColors::TextSecondary);
	const ImVec2 textPos(pos.x + (tabWidth - textSize.x) * 0.5f, pos.y + (tabHeight - textSize.y) * 0.5f - 1.5f);
	drawList->AddText(font, fontSize, textPos, ColorU32(textColor), label);

	if (active)
	{
		drawList->AddRectFilled(
			ImVec2(pos.x + 8.0f, pos.y + tabHeight - 3.5f),
			ImVec2(pos.x + tabWidth - 8.0f, pos.y + tabHeight),
			ColorU32(UIColors::Accent),
			1.75f);
	}

	return clicked;
}

float CalcStatusBadgeWidth(const char *label)
{
	ImFont *font = g_uiFonts.small ? g_uiFonts.small : ImGui::GetFont();
	const float fontSize = GetFontLogicalSize(font);
	const ImVec2 textSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, label);
	const float padX = 14.0f;
	const float dotRadius = 5.5f;
	const float gap = 9.0f;
	return padX * 2.0f + dotRadius * 2.0f + gap + textSize.x;
}

void DrawStatusBadge(const char *label, const ImVec4 &dotColor)
{
	ImFont *font = g_uiFonts.small ? g_uiFonts.small : ImGui::GetFont();
	const float fontSize = GetFontLogicalSize(font);
	const ImVec2 textSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, label);

	const float padX = 14.0f;
	const float dotRadius = 5.5f;
	const float gap = 9.0f;
	const float height = UIMetrics::kTopPillHeight;
	const float width = padX * 2.0f + dotRadius * 2.0f + gap + textSize.x;

	const ImVec2 pos = ImGui::GetCursorScreenPos();
	ImGui::Dummy(ImVec2(width, height));

	ImDrawList *drawList = ImGui::GetWindowDrawList();
	drawList->AddRectFilled(
		pos,
		ImVec2(pos.x + width, pos.y + height),
		ColorU32(UIColors::SurfaceBg),
		height * 0.5f);

	const ImVec2 dotCenter(pos.x + padX + dotRadius, pos.y + height * 0.5f);
	drawList->AddCircleFilled(dotCenter, dotRadius, ColorU32(dotColor), 16);

	const ImVec2 textPos(dotCenter.x + dotRadius + gap, pos.y + (height - textSize.y) * 0.5f);
	drawList->AddText(font, fontSize, textPos, ColorU32(UIColors::TextPrimary), label);
}

bool DrawSegmentedControl(
	const char *id,
	const char *const *labels,
	int count,
	int *selectedIndex,
	float width,
	float height)
{
	if (count <= 0 || !labels || !selectedIndex)
		return false;

	const ImVec2 origin = ImGui::GetCursorScreenPos();
	ImDrawList *drawList = ImGui::GetWindowDrawList();

	drawList->AddRectFilled(
		origin,
		ImVec2(origin.x + width, origin.y + height),
		ColorU32(UIColors::ControlBg),
		8.0f);

	const float pad = 4.0f;
	const float segWidth = (width - pad * 2.0f) / static_cast<float>(count);
	const float segHeight = height - pad * 2.0f;

	bool changed = false;
	ImFont *regularFont = ImGui::GetFont();
	const float regularSize = ImGui::GetFontSize();
	ImFont *smallFont = g_uiFonts.small ? g_uiFonts.small : regularFont;
	const float smallSize = GetFontLogicalSize(smallFont);

	ImGui::PushID(id);
	for (int i = 0; i < count; ++i)
	{
		const ImVec2 segPos(origin.x + pad + segWidth * static_cast<float>(i), origin.y + pad);
		ImGui::SetCursorScreenPos(segPos);

		ImGui::PushID(i);
		if (ImGui::InvisibleButton("##seg", ImVec2(segWidth, segHeight)))
		{
			if (*selectedIndex != i)
			{
				*selectedIndex = i;
				changed = true;
			}
		}
		const bool hovered = ImGui::IsItemHovered();
		ImGui::PopID();

		const bool isSelected = (*selectedIndex == i);
		if (isSelected)
		{
			drawList->AddRectFilled(
				segPos,
				ImVec2(segPos.x + segWidth, segPos.y + segHeight),
				ColorU32(UIColors::Accent),
				6.0f);
		}
		else if (hovered)
		{
			drawList->AddRectFilled(
				segPos,
				ImVec2(segPos.x + segWidth, segPos.y + segHeight),
				ColorU32(UIColors::ControlHover),
				6.0f);
		}

		const ImVec4 textColor = isSelected
			? ImVec4(1.0f, 1.0f, 1.0f, 1.0f)
			: (hovered ? UIColors::TextPrimary : UIColors::TextSecondary);

		ImFont *drawFont = regularFont;
		float drawSize = regularSize;
		ImVec2 textSize = drawFont->CalcTextSizeA(drawSize, FLT_MAX, 0.0f, labels[i]);
		if (textSize.x > segWidth - 10.0f && smallFont != regularFont)
		{
			// 仅当超长词条放不下时回退到 19px 辅字号，尽量完整展示
			drawFont = smallFont;
			drawSize = smallSize;
			textSize = drawFont->CalcTextSizeA(drawSize, FLT_MAX, 0.0f, labels[i]);
		}

		if (textSize.x <= segWidth - 8.0f)
		{
			const ImVec2 textPos(
				segPos.x + (segWidth - textSize.x) * 0.5f,
				segPos.y + (segHeight - textSize.y) * 0.5f);
			drawList->AddText(drawFont, drawSize, textPos, ColorU32(textColor), labels[i]);
		}
		else
		{
			const ImVec2 textPos(segPos.x + 4.0f, segPos.y + (segHeight - textSize.y) * 0.5f);
			DrawTruncatedText(drawList, drawFont, drawSize, textPos, ColorU32(textColor), labels[i], segWidth - 8.0f);
		}
	}
	ImGui::PopID();

	ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + height));
	ImGui::Dummy(ImVec2(width, 0.0f));
	return changed;
}

bool DrawToggleSwitch(const char *id, bool *value, bool disabled)
{
	if (!value)
		return false;

	const float width = UIMetrics::kToggleSwitchWidth;
	const float height = UIMetrics::kToggleSwitchHeight;
	const ImVec2 pos = ImGui::GetCursorScreenPos();

	bool toggled = false;
	if (ImGui::InvisibleButton(id, ImVec2(width, height)) && !disabled)
	{
		*value = !(*value);
		toggled = true;
	}
	const bool hovered = ImGui::IsItemHovered() && !disabled;

	ImDrawList *drawList = ImGui::GetWindowDrawList();
	ImVec4 trackColor = *value ? UIColors::Accent : UIColors::ControlBg;
	if (disabled)
		trackColor = ImVec4(0.14f, 0.16f, 0.20f, 0.65f);
	else if (hovered)
		trackColor = *value ? UIColors::AccentHover : UIColors::ControlHover;

	drawList->AddRectFilled(
		pos,
		ImVec2(pos.x + width, pos.y + height),
		ColorU32(trackColor),
		height * 0.5f);

	const float knobRadius = 11.0f;
	const float knobX = *value ? (pos.x + width - height * 0.5f) : (pos.x + height * 0.5f);
	const ImVec2 knobCenter(knobX, pos.y + height * 0.5f);
	const ImVec4 knobColor = disabled ? UIColors::TextDisabled : ImVec4(0.96f, 0.97f, 0.99f, 1.0f);
	drawList->AddCircleFilled(knobCenter, knobRadius, ColorU32(knobColor), 18);

	return toggled;
}

void DrawDeviceIcon(
	ImDrawList *drawList,
	const ImVec2 &center,
	float size,
	UIDeviceIconType type,
	ImU32 color)
{
	const float r = size * 0.5f;
	const float stroke = 2.2f;

	switch (type)
	{
	case UIDeviceIconType::Hmd:
	{
		// 极简头显护目镜轮廓 + 鼻梁缺口
		const ImVec2 tl(center.x - r * 0.9f, center.y - r * 0.52f);
		const ImVec2 br(center.x + r * 0.9f, center.y + r * 0.52f);
		drawList->AddRect(tl, br, color, 4.5f, ImDrawCornerFlags_All, stroke);
		drawList->AddLine(
			ImVec2(center.x - r * 0.9f, center.y - r * 0.1f),
			ImVec2(center.x - r * 1.08f, center.y - r * 0.1f),
			color,
			stroke);
		drawList->AddLine(
			ImVec2(center.x + r * 0.9f, center.y - r * 0.1f),
			ImVec2(center.x + r * 1.08f, center.y - r * 0.1f),
			color,
			stroke);
		drawList->AddLine(
			ImVec2(center.x - r * 0.25f, br.y),
			ImVec2(center.x, center.y + r * 0.2f),
			color,
			stroke);
		drawList->AddLine(
			ImVec2(center.x + r * 0.25f, br.y),
			ImVec2(center.x, center.y + r * 0.2f),
			color,
			stroke);
		break;
	}
	case UIDeviceIconType::LeftController:
	case UIDeviceIconType::RightController:
	case UIDeviceIconType::Controller:
	{
		// 追踪环 + 手柄握把
		const ImVec2 ringCenter(center.x, center.y - r * 0.30f);
		drawList->AddCircle(ringCenter, r * 0.48f, color, 20, stroke);
		drawList->AddLine(
			ImVec2(center.x, center.y + r * 0.18f),
			ImVec2(center.x, center.y + r * 0.88f),
			color,
			stroke + 0.6f);

		if (type == UIDeviceIconType::LeftController || type == UIDeviceIconType::RightController)
		{
			ImFont *font = g_uiFonts.small ? g_uiFonts.small : ImGui::GetFont();
			const char *tag = (type == UIDeviceIconType::LeftController) ? "L" : "R";
			const float tagSize = 15.0f;
			const ImVec2 sz = font->CalcTextSizeA(tagSize, FLT_MAX, 0.0f, tag);
			drawList->AddText(
				font,
				tagSize,
				ImVec2(ringCenter.x - sz.x * 0.5f, ringCenter.y - sz.y * 0.5f),
				color,
				tag);
		}
		break;
	}
	case UIDeviceIconType::Tracker:
	{
		// 六边形追踪器轮廓 + 中心圆点
		ImVec2 pts[6];
		for (int i = 0; i < 6; ++i)
		{
			const float angle = (3.1415926f / 3.0f) * static_cast<float>(i) - 3.1415926f * 0.5f;
			pts[i] = ImVec2(center.x + std::cos(angle) * r * 0.78f, center.y + std::sin(angle) * r * 0.78f);
		}
		drawList->AddPolyline(pts, 6, color, true, stroke);
		drawList->AddCircleFilled(center, 2.8f, color, 12);
		break;
	}
	case UIDeviceIconType::Generic:
	default:
		drawList->AddCircle(center, r * 0.65f, color, 18, stroke);
		drawList->AddCircleFilled(center, 2.6f, color, 12);
		break;
	}
}

bool DrawDeviceRow(
	const char *id,
	UIDeviceIconType iconType,
	const char *model,
	const char *serial,
	bool selected,
	bool trackingValid,
	float width)
{
	const float rowHeight = 70.0f;
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	const bool clicked = ImGui::InvisibleButton(id, ImVec2(width, rowHeight));
	const bool hovered = ImGui::IsItemHovered();

	ImDrawList *drawList = ImGui::GetWindowDrawList();
	if (selected)
	{
		drawList->AddRectFilled(
			pos,
			ImVec2(pos.x + width, pos.y + rowHeight),
			ColorU32(UIColors::SurfaceElevated),
			8.0f);
		drawList->AddRectFilled(
			ImVec2(pos.x, pos.y + 10.0f),
			ImVec2(pos.x + 4.5f, pos.y + rowHeight - 10.0f),
			ColorU32(UIColors::Accent),
			2.0f);
	}
	else if (hovered)
	{
		drawList->AddRectFilled(
			pos,
			ImVec2(pos.x + width, pos.y + rowHeight),
			ColorU32(UIColors::ControlBg, 0.75f),
			8.0f);
	}

	const ImVec2 iconCenter(pos.x + 28.0f, pos.y + rowHeight * 0.5f);
	const ImU32 iconColor = ColorU32(selected ? UIColors::Accent : UIColors::TextSecondary);
	DrawDeviceIcon(drawList, iconCenter, 28.0f, iconType, iconColor);

	ImFont *regularFont = g_uiFonts.regular ? g_uiFonts.regular : ImGui::GetFont();
	ImFont *smallFont = g_uiFonts.small ? g_uiFonts.small : regularFont;
	const float regularSize = GetFontLogicalSize(regularFont);
	const float smallSize = GetFontLogicalSize(smallFont);

	const float textX = pos.x + 54.0f;
	const float rightPad = 14.0f;
	const float lineGap = 4.0f;
	const float blockHeight = regularSize + smallSize + lineGap;
	const float textTop = pos.y + (rowHeight - blockHeight) * 0.5f;

	const char *displayModel = (model && model[0] != '\0') ? model : Tr(TextId::UnknownDevice);
	const char *displaySerial = (serial && serial[0] != '\0') ? serial : "-";

	// 第一行：设备型号独占整行宽度，避免大字号下被右侧状态挤占截断
	const float modelMaxWidth = (std::max)(60.0f, width - 54.0f - rightPad);
	DrawTruncatedText(
		drawList,
		regularFont,
		regularSize,
		ImVec2(textX, textTop),
		ColorU32(selected ? UIColors::TextPrimary : ImVec4(0.90f, 0.92f, 0.96f, 1.0f)),
		displayModel,
		modelMaxWidth);

	// 第二行：左侧序列号 + 右侧追踪状态灯
	const float secondLineY = textTop + regularSize + lineGap;
	const char *statusText = trackingValid ? Tr(TextId::DeviceTrackingValid) : Tr(TextId::DeviceTrackingOffline);
	const ImVec2 statusSize = smallFont->CalcTextSizeA(smallSize, FLT_MAX, 0.0f, statusText);
	const float dotRadius = 4.5f;
	const float dotCenterX = pos.x + width - rightPad - dotRadius;
	const float dotCenterY = secondLineY + smallSize * 0.52f;
	const ImVec4 dotColor = trackingValid ? UIColors::Success : UIColors::TextDisabled;
	drawList->AddCircleFilled(ImVec2(dotCenterX, dotCenterY), dotRadius, ColorU32(dotColor), 12);

	const float statusTextX = dotCenterX - dotRadius - 7.0f - statusSize.x;
	drawList->AddText(
		smallFont,
		smallSize,
		ImVec2(statusTextX, secondLineY),
		ColorU32(trackingValid ? UIColors::TextSecondary : UIColors::TextDisabled),
		statusText);

	const float serialMaxWidth = (std::max)(40.0f, statusTextX - textX - 10.0f);
	DrawTruncatedText(
		drawList,
		smallFont,
		smallSize,
		ImVec2(textX, secondLineY),
		ColorU32(UIColors::TextSecondary),
		displaySerial,
		serialMaxWidth);

	return clicked;
}

void DrawAlignmentFlowBar(const char *refSystem, const char *targetSystem, float width)
{
	const float barHeight = 50.0f;
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	ImGui::Dummy(ImVec2(width, barHeight));

	ImDrawList *drawList = ImGui::GetWindowDrawList();
	drawList->AddRectFilled(
		pos,
		ImVec2(pos.x + width, pos.y + barHeight),
		ColorU32(UIColors::SurfaceBg),
		8.0f);

	ImFont *smallFont = g_uiFonts.small ? g_uiFonts.small : ImGui::GetFont();
	const float smallSize = GetFontLogicalSize(smallFont);
	const float midY = pos.y + barHeight * 0.5f;

	const char *refDisplay = (refSystem && refSystem[0] != '\0') ? refSystem : Tr(TextId::Unselected);
	const char *tgtDisplay = (targetSystem && targetSystem[0] != '\0') ? targetSystem : Tr(TextId::NotDetected);

	const std::string leftStr = TrFormat(TextId::FlowRefPrefix, refDisplay);
	const std::string rightStr = TrFormat(TextId::FlowTargetPrefix, tgtDisplay);

	// 中央扁平左向箭头（表示目标空间对齐到参考基准）
	const char *midTag = Tr(TextId::FlowAlignTo);
	const ImVec2 midTagSize = smallFont->CalcTextSizeA(smallSize, FLT_MAX, 0.0f, midTag);
	const float halfWidth = width * 0.5f;
	const float midReserve = (std::max)(80.0f, midTagSize.x * 0.5f + 22.0f);
	const float sideMaxW = (std::max)(48.0f, halfWidth - midReserve - 12.0f);

	DrawTruncatedText(
		drawList,
		smallFont,
		smallSize,
		ImVec2(pos.x + 16.0f, midY - smallSize * 0.5f),
		ColorU32(UIColors::TextPrimary),
		leftStr.c_str(),
		sideMaxW);

	const float centerX = pos.x + halfWidth;

	drawList->AddText(
		smallFont,
		smallSize,
		ImVec2(centerX - midTagSize.x * 0.5f, pos.y + 5.0f),
		ColorU32(UIColors::Accent),
		midTag);

	const float arrowY = pos.y + 35.0f;
	const float arrowHalf = 34.0f;
	drawList->AddLine(
		ImVec2(centerX - arrowHalf + 7.0f, arrowY),
		ImVec2(centerX + arrowHalf, arrowY),
		ColorU32(UIColors::Accent),
		2.4f);
	drawList->AddTriangleFilled(
		ImVec2(centerX - arrowHalf, arrowY),
		ImVec2(centerX - arrowHalf + 10.0f, arrowY - 5.0f),
		ImVec2(centerX - arrowHalf + 10.0f, arrowY + 5.0f),
		ColorU32(UIColors::Accent));

	const ImVec2 rightSize = smallFont->CalcTextSizeA(smallSize, FLT_MAX, 0.0f, rightStr.c_str());
	const float rightStartX = (rightSize.x < sideMaxW)
		? (pos.x + width - 16.0f - rightSize.x)
		: (centerX + midReserve);

	DrawTruncatedText(
		drawList,
		smallFont,
		smallSize,
		ImVec2(rightStartX, midY - smallSize * 0.5f),
		ColorU32(UIColors::TextPrimary),
		rightStr.c_str(),
		sideMaxW);
}

void DrawThreeStepGuide(float width, float height)
{
	const float boxHeight = (std::max)(112.0f, height);
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	ImGui::Dummy(ImVec2(width, boxHeight));

	ImDrawList *drawList = ImGui::GetWindowDrawList();
	drawList->AddRectFilled(
		pos,
		ImVec2(pos.x + width, pos.y + boxHeight),
		ColorU32(UIColors::SurfaceBg),
		8.0f);

	ImFont *smallFont = g_uiFonts.small ? g_uiFonts.small : ImGui::GetFont();
	const float smallSize = GetFontLogicalSize(smallFont);

	const char *titles[3] = {
		Tr(TextId::GuideStep1),
		Tr(TextId::GuideStep2),
		Tr(TextId::GuideStep3)
	};
	const float colW = width / 3.0f;
	const float cy = pos.y + boxHeight * 0.36f;
	const float labelY = pos.y + boxHeight * 0.64f;

	for (int i = 0; i < 3; ++i)
	{
		const float cx = pos.x + colW * (static_cast<float>(i) + 0.5f);
		const ImU32 iconCol = ColorU32(UIColors::Accent);

		if (i == 0)
		{
			// 双设备紧贴图标
			drawList->AddRect(ImVec2(cx - 19.0f, cy - 14.0f), ImVec2(cx + 3.0f, cy + 10.0f), iconCol, 4.0f, ImDrawCornerFlags_All, 2.4f);
			drawList->AddRectFilled(ImVec2(cx - 3.0f, cy - 8.0f), ImVec2(cx + 19.0f, cy + 16.0f), ColorU32(UIColors::Accent, 0.25f), 4.0f);
			drawList->AddRect(ImVec2(cx - 3.0f, cy - 8.0f), ImVec2(cx + 19.0f, cy + 16.0f), iconCol, 4.0f, ImDrawCornerFlags_All, 2.4f);
		}
		else if (i == 1)
		{
			// 极简 ∞ 字曲线图标
			ImVec2 pts[33];
			for (int k = 0; k <= 32; ++k)
			{
				const float t = (static_cast<float>(k) / 32.0f) * 2.0f * 3.1415926f;
				const float s = std::sin(t);
				const float c = std::cos(t);
				const float denom = 1.0f + s * s;
				const float x = (c / denom) * 22.0f;
				const float y = (s * c / denom) * 22.0f;
				pts[k] = ImVec2(cx + x, cy + y);
			}
			drawList->AddPolyline(pts, 33, iconCol, false, 2.6f);
		}
		else
		{
			// 极简圆圈对勾图标
			drawList->AddCircle(ImVec2(cx, cy), 16.0f, ColorU32(UIColors::Success), 24, 2.4f);
			ImVec2 check[3] = {
				ImVec2(cx - 7.5f, cy + 0.5f),
				ImVec2(cx - 2.0f, cy + 6.0f),
				ImVec2(cx + 8.0f, cy - 5.5f)
			};
			drawList->AddPolyline(check, 3, ColorU32(UIColors::Success), false, 2.6f);
		}

		const float maxLabelW = (std::max)(40.0f, colW - 14.0f);
		const ImVec2 labelSize = smallFont->CalcTextSizeA(smallSize, FLT_MAX, 0.0f, titles[i]);
		if (labelSize.x <= maxLabelW)
		{
			drawList->AddText(
				smallFont,
				smallSize,
				ImVec2(cx - labelSize.x * 0.5f, labelY),
				ColorU32(UIColors::TextSecondary),
				titles[i]);
		}
		else
		{
			DrawTruncatedText(
				drawList,
				smallFont,
				smallSize,
				ImVec2(cx - maxLabelW * 0.5f, labelY),
				ColorU32(UIColors::TextSecondary),
				titles[i],
				maxLabelW);
		}

		if (i < 2)
		{
			const float arrowX = pos.x + colW * static_cast<float>(i + 1);
			drawList->AddLine(
				ImVec2(arrowX - 11.0f, cy),
				ImVec2(arrowX + 5.0f, cy),
				ColorU32(UIColors::TextDisabled),
				2.0f);
			drawList->AddTriangleFilled(
				ImVec2(arrowX + 11.0f, cy),
				ImVec2(arrowX + 3.5f, cy - 4.5f),
				ImVec2(arrowX + 3.5f, cy + 4.5f),
				ColorU32(UIColors::TextDisabled));
		}
	}
}

void DrawFlatProgressBar(float fraction, float width, float height, const ImVec4 &fillColor)
{
	const float clamped = (std::max)(0.0f, (std::min)(1.0f, fraction));
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	ImGui::Dummy(ImVec2(width, height));

	ImDrawList *drawList = ImGui::GetWindowDrawList();
	const float radius = height * 0.5f;
	drawList->AddRectFilled(
		pos,
		ImVec2(pos.x + width, pos.y + height),
		ColorU32(UIColors::ControlBg),
		radius);

	const float fillWidth = width * clamped;
	if (fillWidth > 1.5f)
	{
		drawList->AddRectFilled(
			pos,
			ImVec2(pos.x + (std::max)(fillWidth, height), pos.y + height),
			ColorU32(fillColor),
			radius);
	}
}

void DrawSpeedGauge(double angularSpeedDegPerSec, CalibrationSpeedState speedState, float width)
{
	const float height = 64.0f;
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	ImGui::Dummy(ImVec2(width, height));

	ImDrawList *drawList = ImGui::GetWindowDrawList();
	const float barY = pos.y + 16.0f;
	const float barHeight = 14.0f;
	const double maxDeg = 240.0;

	const float slowFrac = static_cast<float>(18.0 / maxDeg);
	const float fastFrac = static_cast<float>(180.0 / maxDeg);
	const float x0 = pos.x;
	const float x1 = pos.x + width * slowFrac;
	const float x2 = pos.x + width * fastFrac;
	const float x3 = pos.x + width;

	// 三段区间：过慢 / 理想绿区 / 过快
	drawList->AddRectFilled(ImVec2(x0, barY), ImVec2(x1, barY + barHeight), ColorU32(UIColors::Warning, 0.40f), 7.0f, ImDrawCornerFlags_Left);
	drawList->AddRectFilled(ImVec2(x1, barY), ImVec2(x2, barY + barHeight), ColorU32(UIColors::Success, 0.50f), 0.0f);
	drawList->AddRectFilled(ImVec2(x2, barY), ImVec2(x3, barY + barHeight), ColorU32(UIColors::Danger, 0.45f), 7.0f, ImDrawCornerFlags_Right);

	// 实时指针
	const double clampedDeg = (std::max)(0.0, (std::min)(maxDeg, angularSpeedDegPerSec));
	const float markerX = pos.x + width * static_cast<float>(clampedDeg / maxDeg);
	ImVec4 markerColor = UIColors::TextSecondary;
	if (speedState == CalibrationSpeedState::Good) markerColor = UIColors::Success;
	else if (speedState == CalibrationSpeedState::TooSlow) markerColor = UIColors::Warning;
	else if (speedState == CalibrationSpeedState::TooFast) markerColor = UIColors::Danger;

	drawList->AddTriangleFilled(
		ImVec2(markerX, barY - 1.5f),
		ImVec2(markerX - 8.0f, barY - 13.5f),
		ImVec2(markerX + 8.0f, barY - 13.5f),
		ColorU32(markerColor));
	drawList->AddRectFilled(
		ImVec2(markerX - 2.0f, barY - 1.5f),
		ImVec2(markerX + 2.0f, barY + barHeight + 1.5f),
		ColorU32(markerColor),
		1.0f);

	// 底部简洁刻度说明
	ImFont *smallFont = g_uiFonts.small ? g_uiFonts.small : ImGui::GetFont();
	const float smallSize = GetFontLogicalSize(smallFont);
	const float labelY = barY + barHeight + 8.0f;

	const char *slowText = Tr(TextId::SpeedStateTooSlow);
	drawList->AddText(smallFont, smallSize, ImVec2(x0, labelY), ColorU32(UIColors::TextSecondary), slowText);
	const char *goodText = Tr(TextId::SpeedGaugeIdealZone);
	const ImVec2 goodSize = smallFont->CalcTextSizeA(smallSize, FLT_MAX, 0.0f, goodText);
	drawList->AddText(smallFont, smallSize, ImVec2((x1 + x2) * 0.5f - goodSize.x * 0.5f, labelY), ColorU32(UIColors::Success), goodText);
	const char *fastText = Tr(TextId::SpeedStateTooFast);
	const ImVec2 fastSize = smallFont->CalcTextSizeA(smallSize, FLT_MAX, 0.0f, fastText);
	drawList->AddText(smallFont, smallSize, ImVec2(x3 - fastSize.x, labelY), ColorU32(UIColors::TextSecondary), fastText);
}

void DrawFigureEightGuide(
	const CalibrationLiveTelemetry &telemetry,
	double timeSeconds,
	float width,
	float height)
{
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	ImGui::Dummy(ImVec2(width, height));

	ImDrawList *drawList = ImGui::GetWindowDrawList();
	drawList->AddRectFilled(
		pos,
		ImVec2(pos.x + width, pos.y + height),
		ColorU32(UIColors::SurfaceBg),
		8.0f);

	const ImVec2 center(pos.x + width * 0.5f, pos.y + height * 0.5f);
	const bool isLost = telemetry.guidance == CalibrationGuidance::TrackingLost || !telemetry.referenceTracking || !telemetry.targetTracking;
	const bool isSucceeded = telemetry.guidance == CalibrationGuidance::Succeeded;

	if (isSucceeded)
	{
		// 校准完成：中央极简大号绿色对勾
		const float r = (std::min)(width, height) * 0.24f;
		drawList->AddCircleFilled(center, r, ColorU32(UIColors::Success, 0.16f), 44);
		drawList->AddCircle(center, r, ColorU32(UIColors::Success), 44, 3.4f);
		ImVec2 check[3] = {
			ImVec2(center.x - r * 0.42f, center.y + r * 0.04f),
			ImVec2(center.x - r * 0.08f, center.y + r * 0.38f),
			ImVec2(center.x + r * 0.46f, center.y - r * 0.32f)
		};
		drawList->AddPolyline(check, 3, ColorU32(UIColors::Success), false, 5.0f);
		return;
	}

	const float ampX = (std::min)(width * 0.38f, 225.0f);
	const float ampY = (std::min)(height * 0.30f, 120.0f);

	auto evalFigureEight = [&](float t) -> ImVec2
	{
		const float s = std::sin(t);
		const float c = std::cos(t);
		const float denom = 1.0f + s * s;
		const float x = (c / denom) * ampX;
		const float y = (s * c / denom) * ampY * 2.0f;
		return ImVec2(center.x + x, center.y + y);
	};

	ImVec4 pathColor = UIColors::Accent;
	if (isLost) pathColor = UIColors::Danger;
	else if (telemetry.guidance == CalibrationGuidance::MoveTooFast) pathColor = UIColors::Danger;
	else if (telemetry.guidance == CalibrationGuidance::NeedMoreAngles || telemetry.guidance == CalibrationGuidance::MoveTooSlow)
		pathColor = UIColors::Warning;
	else if (telemetry.guidance == CalibrationGuidance::CollectingSamples)
		pathColor = UIColors::Success;

	// 参考立体 ∞ 字轨迹
	const int segs = 96;
	ImVec2 trackPts[97];
	for (int i = 0; i <= segs; ++i)
	{
		const float t = (static_cast<float>(i) / static_cast<float>(segs)) * 2.0f * 3.1415926f;
		trackPts[i] = evalFigureEight(t);
	}
	drawList->AddPolyline(trackPts, segs + 1, ColorU32(pathColor, isLost ? 0.25f : 0.35f), false, 4.0f);

	// 当角度覆盖单一时，叠加柔和翻转弧线提示多方向转动
	if (!isLost && telemetry.guidance == CalibrationGuidance::NeedMoreAngles)
	{
		const float arcR = (std::min)(ampX, ampY) * 0.72f;
		drawList->PathClear();
		drawList->PathArcTo(center, arcR, -2.5f, -0.6f, 24);
		drawList->PathStroke(ColorU32(UIColors::Warning, 0.82f), false, 3.0f);
		drawList->PathClear();
		drawList->PathArcTo(center, arcR, 0.6f, 2.5f, 24);
		drawList->PathStroke(ColorU32(UIColors::Warning, 0.82f), false, 3.0f);
	}

	if (isLost)
	{
		// 丢追踪时在中心绘制断连警示圆环与感叹号
		drawList->AddCircleFilled(center, 36.0f, ColorU32(UIColors::Danger, 0.18f), 32);
		drawList->AddCircle(center, 36.0f, ColorU32(UIColors::Danger), 32, 3.0f);
		drawList->AddLine(ImVec2(center.x, center.y - 16.0f), ImVec2(center.x, center.y + 4.0f), ColorU32(UIColors::Danger), 4.2f);
		drawList->AddCircleFilled(ImVec2(center.x, center.y + 14.0f), 3.2f, ColorU32(UIColors::Danger), 12);
		return;
	}

	// 按理想节奏匀速运动的光点 + 拖尾
	const float speedRadPerSec = (telemetry.guidance == CalibrationGuidance::MoveTooFast) ? 1.4f : 2.1f;
	const float phase = static_cast<float>(std::fmod(timeSeconds * speedRadPerSec, 2.0 * 3.1415926535));

	const int trailCount = 14;
	for (int i = trailCount; i >= 1; --i)
	{
		const float dt = static_cast<float>(i) * 0.045f;
		const float alpha = 0.45f * (1.0f - static_cast<float>(i) / static_cast<float>(trailCount + 1));
		const float radius = 7.5f * (1.0f - static_cast<float>(i) / static_cast<float>(trailCount + 4));
		drawList->AddCircleFilled(evalFigureEight(phase - dt), radius, ColorU32(pathColor, alpha), 16);
	}

	const ImVec2 headPos = evalFigureEight(phase);
	drawList->AddCircleFilled(headPos, 14.0f, ColorU32(pathColor, 0.28f), 24);
	drawList->AddCircleFilled(headPos, 8.0f, ColorU32(pathColor), 24);
	drawList->AddCircleFilled(headPos, 3.5f, ColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.96f)), 14);
}
