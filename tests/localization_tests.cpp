#include "Localization.h"

#include <cctype>
#include <iostream>
#include <string>
#include <vector>

namespace
{
	int g_failures = 0;

	void Check(bool condition, const std::string &message)
	{
		if (!condition)
		{
			std::cerr << "FAIL: " << message << "\n";
			++g_failures;
		}
	}

	// 提取 printf 格式占位符序列（忽略 %%，保留 %s/%d/%u/%f 等转换说明）
	std::vector<std::string> ExtractPrintfPlaceholders(const char *text)
	{
		std::vector<std::string> tokens;
		if (!text)
			return tokens;

		for (size_t i = 0; text[i] != '\0'; ++i)
		{
			if (text[i] != '%')
				continue;
			if (text[i + 1] == '%')
			{
				++i;
				continue;
			}
			std::string spec = "%";
			size_t j = i + 1;
			while (text[j] != '\0' && (text[j] == '+' || text[j] == '-' || text[j] == ' ' || text[j] == '#' || text[j] == '0'))
			{
				spec.push_back(text[j]);
				++j;
			}
			while (text[j] != '\0' && std::isdigit(static_cast<unsigned char>(text[j])))
			{
				spec.push_back(text[j]);
				++j;
			}
			if (text[j] == '.')
			{
				spec.push_back(text[j]);
				++j;
				while (text[j] != '\0' && std::isdigit(static_cast<unsigned char>(text[j])))
				{
					spec.push_back(text[j]);
					++j;
				}
			}
			if (text[j] != '\0')
			{
				spec.push_back(text[j]);
				i = j;
			}
			tokens.push_back(spec);
		}
		return tokens;
	}

	void TestNormalizationAndTagMatching()
	{
		Check(NormalizeLanguagePreference("") == "auto", "empty preference normalizes to auto");
		Check(NormalizeLanguagePreference("AUTO") == "auto", "AUTO normalizes to auto");
		Check(NormalizeLanguagePreference("system") == "auto", "system normalizes to auto");
		Check(NormalizeLanguagePreference("unknown-xx") == "auto", "unknown tag normalizes to auto");
		Check(NormalizeLanguagePreference("zh_cn") == "zh-CN", "zh_cn normalizes to zh-CN");
		Check(NormalizeLanguagePreference("ZH-HANS-CN") == "zh-CN", "ZH-HANS-CN normalizes to zh-CN");
		Check(NormalizeLanguagePreference("zh_tw") == "zh-TW", "zh_tw normalizes to zh-TW");
		Check(NormalizeLanguagePreference("zh-HK") == "zh-TW", "zh-HK normalizes to zh-TW");
		Check(NormalizeLanguagePreference("zh-Hant") == "zh-TW", "zh-Hant normalizes to zh-TW");
		Check(NormalizeLanguagePreference("ja-JP") == "ja", "ja-JP normalizes to ja");
		Check(NormalizeLanguagePreference("ko_KR") == "ko", "ko_KR normalizes to ko");
		Check(NormalizeLanguagePreference("es_MX") == "es", "es_MX normalizes to es");
		Check(NormalizeLanguagePreference("fr-CA") == "fr", "fr-CA normalizes to fr");
		Check(NormalizeLanguagePreference("de_AT") == "de", "de_AT normalizes to de");
		Check(NormalizeLanguagePreference("ru_RU") == "ru", "ru_RU normalizes to ru");
		Check(NormalizeLanguagePreference("pt-BR") == "pt", "pt-BR normalizes to pt");
		Check(NormalizeLanguagePreference("it_IT") == "it", "it_IT normalizes to it");
		Check(NormalizeLanguagePreference("en-US") == "en", "en-US normalizes to en");

		Language parsed = Language::En;
		Check(!TryParseExplicitLanguage("auto", parsed), "auto is not an explicit language");
		Check(TryParseExplicitLanguage("zh-TW", parsed) && parsed == Language::ZhTw, "explicit zh-TW parses");
		Check(TryParseExplicitLanguage("ja", parsed) && parsed == Language::Ja, "explicit ja parses");
		Check(TryParseExplicitLanguage("ru", parsed) && parsed == Language::Ru, "explicit ru parses");
		Check(TryParseExplicitLanguage("fr", parsed) && parsed == Language::Fr, "explicit fr parses");

		bool matched = false;
		Check(ResolveLanguageFromTag("zh-MO", &matched) == Language::ZhTw && matched, "zh-MO resolves to Traditional Chinese");
		Check(ResolveLanguageFromTag("zh-SG", &matched) == Language::ZhCn && matched, "zh-SG resolves to Simplified Chinese");
		Check(ResolveLanguageFromTag("es-419", &matched) == Language::Es && matched, "es-419 resolves to Spanish");
		Check(ResolveLanguageFromTag("pt-PT", &matched) == Language::Pt && matched, "pt-PT resolves to Portuguese");
		Check(ResolveLanguageFromTag("pl-PL", &matched) == Language::En && !matched, "unsupported Polish falls back to En with matched=false");

		// 多语言候选列表按优先级匹配首个受支持语言
		Check(
			ResolveLanguageFromPreferredTags({ "pl-PL", "de-DE", "ja-JP", "zh-CN" }) == Language::De,
			"preferred list skips unsupported languages and selects German");
		Check(
			ResolveLanguageFromPreferredTags({ "pl-PL", "fr-CA", "en-US" }) == Language::Fr,
			"preferred list selects French before English");
		Check(
			ResolveLanguageFromPreferredTags({ "pl-PL", "uk-UA" }) == Language::En,
			"preferred list with no supported tags falls back to En");
	}

	void TestAllTranslationsAndPlaceholders()
	{
		const size_t langCount = static_cast<size_t>(Language::Count);
		const size_t textCount = static_cast<size_t>(TextId::Count);

		for (size_t idIdx = 0; idIdx < textCount; ++idIdx)
		{
			const TextId id = static_cast<TextId>(idIdx);
			const char *enText = TrFor(Language::En, id);
			Check(enText != nullptr && enText[0] != '\0', "English text non-empty for id=" + std::to_string(idIdx));
			const std::vector<std::string> enSpecs = ExtractPrintfPlaceholders(enText);

			for (size_t langIdx = 0; langIdx < langCount; ++langIdx)
			{
				const Language lang = static_cast<Language>(langIdx);
				const char *localized = TrFor(lang, id);
				Check(
					localized != nullptr && localized[0] != '\0',
					std::string("non-empty translation for lang=") + LanguageCode(lang) + " id=" + std::to_string(idIdx));

				const std::vector<std::string> specs = ExtractPrintfPlaceholders(localized);
				Check(
					specs == enSpecs,
					std::string("format placeholders match English for lang=") + LanguageCode(lang) + " id=" + std::to_string(idIdx));
			}
		}
	}

	void TestRuntimeStateAndGlyphCollection()
	{
		SetLanguagePreference("en");
		ConsumeLocalizationFontsDirty();
		Check(GetActiveLanguage() == Language::En, "active language is English");
		Check(std::string(Tr(TextId::TabCalibration)) == "Space Calibration", "Tr returns English label");

		SetLanguagePreference("ko");
		Check(GetActiveLanguage() == Language::Ko, "active language switched to Korean");
		Check(ConsumeLocalizationFontsDirty(), "switching active language marks fonts dirty");
		Check(!ConsumeLocalizationFontsDirty(), "ConsumeLocalizationFontsDirty clears dirty flag");

		SetLanguagePreference("ko-KR");
		Check(!ConsumeLocalizationFontsDirty(), "same resolved language does not mark fonts dirty");

		const std::string koGlyphs = CollectGlyphTextForLanguage(Language::Ko);
		Check(koGlyphs.find(TrFor(Language::Ko, TextId::TabCalibration)) != std::string::npos, "glyph text includes Korean strings");
		for (size_t langIdx = 0; langIdx < static_cast<size_t>(Language::Count); ++langIdx)
		{
			const Language lang = static_cast<Language>(langIdx);
			Check(
				CollectGlyphTextForLanguage(lang).find(LanguageNativeName(lang)) != std::string::npos,
				std::string("glyph text includes native language name for ") + LanguageCode(lang));
		}
		SetLanguagePreference("ru-RU");
		Check(GetActiveLanguage() == Language::Ru, "active language switched to Russian");
		Check(ConsumeLocalizationFontsDirty(), "switching to Russian marks fonts dirty");
		Check(CollectLanguageNativeNameGlyphs(Language::Ru) == "Русский", "Russian native name matches");
		Check(CollectLanguageNativeNameGlyphs(Language::Es) == "Español", "Spanish native name matches");
		Check(CollectLanguageNativeNameGlyphs(Language::Fr) == "Français", "French native name matches");
		Check(CollectLanguageNativeNameGlyphs(Language::Pt) == "Português", "Portuguese native name matches");
		Check(CollectLanguageNativeNameGlyphs(Language::Ja) == "日本語", "Japanese native name matches");
		Check(CollectLanguageNativeNameGlyphs(Language::ZhTw) == "繁體中文", "Traditional Chinese native name matches");
	}
}

int main()
{
	TestNormalizationAndTagMatching();
	TestAllTranslationsAndPlaceholders();
	TestRuntimeStateAndGlyphCollection();

	if (g_failures != 0)
	{
		std::cerr << g_failures << " localization test(s) failed\n";
		return 1;
	}
	std::cout << "All localization tests passed\n";
	return 0;
}
