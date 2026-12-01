#pragma once

// Cinematic Clash menu localization (SKSE Menu Framework).
//
// The English original sentence is the key: a translation file only overrides
// it, and a missing or empty value falls back to English, so the player never
// sees a bare key.
//
// Dictionaries: Data/SKSE/Plugins/CinematicClash/Languages/<code>.json (UTF-8,
// { "$name": "language name", "English sentence": "translation" }).
// The chosen language is saved to Data/SKSE/Plugins/CinematicClash/Language.txt
// with plain file I/O and read back after writing.
//
// All state is lazy (function-local statics): a namespace-scope
// std::atomic<std::shared_ptr<...>> makes the whole DLL fail to load under
// Skyrim (ERROR_DLL_INIT_FAILED), so nothing heavy may live at namespace scope.

#include <format>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace CinematicClash::Localization
{
	struct Language
	{
		std::string code;  // file stem: "en", "zh", "fr"
		std::string name;  // "$name" from the file, shown in the menu (e.g. "Simplified Chinese")
	};

	// Call once at startup, before ClashMenu::Register builds the framework menu tree.
	void Initialize();

	// English key -> current language. Never null; a missing key returns the English key itself.
	const char* Tr(const char* a_key);

	// std::format cannot take a runtime format string (its format string is
	// checked at compile time), so translated sentences with {} placeholders go
	// through this bridge.
	template <class... Args>
	std::string Fmt(std::string_view a_format, Args&&... a_args)
	{
		auto values = std::make_tuple(std::decay_t<Args>(std::forward<Args>(a_args))...);
		return std::apply([a_format](auto&... a_value) { return std::vformat(a_format, std::make_format_args(a_value...)); }, values);
	}

	bool                         SetLanguage(std::string_view a_code);
	std::string                  LanguageCode();
	std::string                  LanguageName();
	std::vector<Language>        Languages();  // rescans the folder at most once every two seconds

	// Saves the current choice to Data/SKSE/Plugins/CinematicClash/Language.txt and reads it back.
	bool        SaveLanguage();
	const char* LastError();  // empty when the last load/save was fine
}
