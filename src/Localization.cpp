#include "Localization.h"

#include "Json.h"

#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace CinematicClash::Localization
{
	namespace
	{
		using Map = std::unordered_map<std::string, std::string>;
		constexpr const char* kFolder = "Data/SKSE/Plugins/CinematicClash/Languages";
		constexpr const char* kSavePath = "Data/SKSE/Plugins/CinematicClash/Language.txt";

		struct State
		{
			std::mutex                              mutex;
			std::shared_ptr<const Map>              map;  // null = English: the keys are the text
			std::string                             code{ "en" };
			std::string                             name{ "English" };
			std::vector<Language>                   languages;
			std::vector<std::shared_ptr<const Map>> graveyard;  // old tables stay alive: ImGui may hold their pointers
			std::string                             lastError;
			bool                                    initialized{ false };
			std::chrono::steady_clock::time_point   lastScan{};
		};

		State& S()
		{
			static State state;
			return state;
		}

		void Debug(const std::wstring& a_text)
		{
			OutputDebugStringW((L"[CinematicClash] " + a_text + L"\n").c_str());
		}

		std::string Lower(std::string a_text)
		{
			std::transform(a_text.begin(), a_text.end(), a_text.begin(), [](unsigned char a_char) { return static_cast<char>(std::tolower(a_char)); });
			return a_text;
		}

		std::string Trim(std::string a_text)
		{
			const auto notSpace = [](unsigned char a_char) { return !std::isspace(a_char); };
			a_text.erase(a_text.begin(), std::find_if(a_text.begin(), a_text.end(), notSpace));
			a_text.erase(std::find_if(a_text.rbegin(), a_text.rend(), notSpace).base(), a_text.end());
			return a_text;
		}

		std::string ReadTextFile(const std::filesystem::path& a_path)
		{
			std::ifstream file(a_path, std::ios::binary);
			if (!file) {
				return {};
			}
			std::string text{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
			if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF && static_cast<unsigned char>(text[1]) == 0xBB &&
				static_cast<unsigned char>(text[2]) == 0xBF) {
				text.erase(0, 3);  // UTF-8 BOM from a translator's editor
			}
			return text;
		}

		std::string LanguageNameOf(const Json::Value& a_root, const std::string& a_code)
		{
			if (const auto* name = a_root.Find("$name"); name && name->type == Json::Value::Type::kString && !name->string.empty()) {
				return name->string;
			}
			return a_code;
		}

		void ScanLanguagesLocked(State& a_state)
		{
			a_state.languages.clear();
			a_state.languages.push_back({ "en", "English" });

			std::error_code           error;
			std::filesystem::directory_iterator directory(kFolder, error);
			if (error) {
				return;
			}

			std::vector<Language> found;
			for (const auto& entry : directory) {
				std::error_code fileError;
				if (!entry.is_regular_file(fileError)) {
					continue;
				}
				const auto path = entry.path();
				if (Lower(path.extension().string()) != ".json") {
					continue;
				}
				const std::string code = path.stem().string();
				if (code.empty() || Lower(code) == "en") {
					continue;
				}
				const auto root = Json::Parse(ReadTextFile(path));
				found.push_back({ code, LanguageNameOf(root, code) });
			}
			std::sort(found.begin(), found.end(), [](const Language& a_left, const Language& a_right) { return a_left.name < a_right.name; });
			for (auto& language : found) {
				a_state.languages.push_back(std::move(language));
			}
		}

		std::string MatchLanguageLocked(const State& a_state, std::string a_code)
		{
			a_code = Lower(Trim(std::move(a_code)));
			if (a_code.empty()) {
				return {};
			}
			for (const auto& language : a_state.languages) {
				if (Lower(language.code) == a_code) {
					return language.code;
				}
			}
			if (const auto separator = a_code.find_first_of("_-"); separator != std::string::npos) {
				const std::string base = a_code.substr(0, separator);
				for (const auto& language : a_state.languages) {
					if (Lower(language.code) == base) {
						return language.code;
					}
				}
			}
			for (const auto& language : a_state.languages) {
				if (Lower(language.code).starts_with(a_code)) {
					return language.code;
				}
			}
			return {};
		}

		std::string ReadSavedLanguage(const State& a_state)
		{
			std::ifstream file(kSavePath, std::ios::binary);
			if (!file) {
				return {};
			}
			std::string line;
			std::getline(file, line);
			return MatchLanguageLocked(a_state, line);
		}

		std::string Environment(const char* a_name)
		{
			char*  value = nullptr;
			size_t size = 0;
			if (_dupenv_s(&value, &size, a_name) != 0 || value == nullptr) {
				return {};
			}
			std::string text(value);
			std::free(value);
			return text;
		}

		std::filesystem::path SkyrimIniPath()
		{
			std::vector<std::filesystem::path> roots;
			const std::string                   profile = Environment("USERPROFILE");
			if (!profile.empty()) {
				roots.emplace_back(std::filesystem::path(profile) / "Documents");
			}
			const std::string oneDrive = Environment("OneDrive");
			if (!oneDrive.empty()) {
				roots.emplace_back(std::filesystem::path(oneDrive) / "Documents");
			}
			for (const auto& root : roots) {
				const auto      ini = root / "My Games" / "Skyrim Special Edition" / "Skyrim.ini";
				std::error_code error;
				if (std::filesystem::exists(ini, error)) {
					return ini;
				}
			}
			return roots.empty() ? std::filesystem::path{} : roots.front() / "My Games" / "Skyrim Special Edition" / "Skyrim.ini";
		}

		std::string GameLanguageCode()
		{
			const auto ini = SkyrimIniPath();
			if (ini.empty()) {
				return {};
			}
			std::ifstream file(ini, std::ios::binary);
			if (!file) {
				return {};
			}
			bool        general = false;
			std::string line;
			while (std::getline(file, line)) {
				line = Trim(line);
				if (line.empty() || line.front() == ';' || line.front() == '#') {
					continue;
				}
				if (line.front() == '[') {
					general = Lower(Trim(line)) == "[general]";
					continue;
				}
				if (!general) {
					continue;
				}
				const auto equals = line.find('=');
				if (equals == std::string::npos || Lower(Trim(line.substr(0, equals))) != "slanguage") {
					continue;
				}
				const std::string language = Lower(Trim(line.substr(equals + 1)));
				if (language.starts_with("english")) return "en";
				if (language.starts_with("chinese")) return "zh";
				if (language.starts_with("french")) return "fr";
				if (language.starts_with("german")) return "de";
				if (language.starts_with("italian")) return "it";
				if (language.starts_with("japanese")) return "ja";
				if (language.starts_with("korean")) return "ko";
				if (language.starts_with("polish")) return "pl";
				if (language.starts_with("russian")) return "ru";
				if (language.starts_with("spanish")) return "es";
				if (language.starts_with("portuguese")) return "pt";
				if (language.starts_with("turkish")) return "tr";
				if (language.starts_with("czech")) return "cs";
				if (language.starts_with("hungarian")) return "hu";
				if (language.starts_with("danish")) return "da";
				if (language.starts_with("dutch")) return "nl";
				if (language.starts_with("finnish")) return "fi";
				if (language.starts_with("norwegian")) return "no";
				if (language.starts_with("swedish")) return "sv";
				return {};
			}
			return {};
		}

		bool ApplyLanguageLocked(State& a_state, const std::string& a_code)
		{
			if (Lower(a_code) == "en") {
				if (a_state.map) {
					a_state.graveyard.push_back(std::move(a_state.map));
				}
				a_state.map = nullptr;
				a_state.code = "en";
				a_state.name = "English";
				a_state.lastError.clear();
				return true;
			}

			const Language* found = nullptr;
			for (const auto& language : a_state.languages) {
				if (language.code == a_code) {
					found = &language;
					break;
				}
			}
			if (!found) {
				a_state.lastError = std::format("Language '{}' is not installed.", a_code);
				Debug(L"localization: language not installed");
				return false;
			}

			const auto path = std::filesystem::path(kFolder) / (found->code + ".json");
			const auto root = Json::Parse(ReadTextFile(path));
			if (root.type != Json::Value::Type::kObject) {
				a_state.lastError = std::format("Could not read {}.", path.string());
				Debug(L"localization: could not read " + path.wstring() + L"; English stays");
				return false;
			}

			auto loaded = std::make_shared<Map>();
			for (const auto& [key, value] : root.object) {
				if (key.empty() || key.front() == '$' || value.type != Json::Value::Type::kString || value.string.empty()) {
					continue;
				}
				(*loaded)[key] = value.string;
			}
			if (a_state.map) {
				a_state.graveyard.push_back(std::move(a_state.map));
			}
			a_state.map = std::move(loaded);
			a_state.code = found->code;
			a_state.name = found->name;
			a_state.lastError.clear();
			return true;
		}
	}

	void Initialize()
	{
		auto&       state = S();
		std::lock_guard lock(state.mutex);
		if (state.initialized) {
			return;
		}
		state.initialized = true;
		ScanLanguagesLocked(state);
		state.lastScan = std::chrono::steady_clock::now();

		std::string code = ReadSavedLanguage(state);
		if (code.empty()) {
			code = MatchLanguageLocked(state, GameLanguageCode());
		}
		if (code.empty() || !ApplyLanguageLocked(state, code)) {
			state.lastError.clear();
			ApplyLanguageLocked(state, "en");
		}
	}

	const char* Tr(const char* a_key)
	{
		if (!a_key || !*a_key) {
			return a_key ? a_key : "";
		}
		auto&                      state = S();
		std::shared_ptr<const Map> map;
		{
			std::lock_guard lock(state.mutex);
			map = state.map;
		}
		if (!map) {
			return a_key;
		}
		const auto found = map->find(a_key);
		return found == map->end() ? a_key : found->second.c_str();
	}

	bool SetLanguage(std::string_view a_code)
	{
		auto&       state = S();
		std::lock_guard lock(state.mutex);
		const std::string code = MatchLanguageLocked(state, std::string(a_code));
		if (code.empty()) {
			state.lastError = std::format("Language '{}' is not installed.", std::string(a_code));
			return false;
		}
		if (code == state.code) {
			state.lastError.clear();
			return true;
		}
		return ApplyLanguageLocked(state, code);
	}

	std::string LanguageCode()
	{
		auto&       state = S();
		std::lock_guard lock(state.mutex);
		return state.code;
	}

	std::string LanguageName()
	{
		auto&       state = S();
		std::lock_guard lock(state.mutex);
		return state.name;
	}

	std::vector<Language> Languages()
	{
		auto&       state = S();
		std::lock_guard lock(state.mutex);
		const auto  now = std::chrono::steady_clock::now();
		if (now - state.lastScan >= std::chrono::seconds(2)) {
			ScanLanguagesLocked(state);
			state.lastScan = now;
		}
		return state.languages;
	}

	bool SaveLanguage()
	{
		auto&             state = S();
		std::lock_guard   lock(state.mutex);
		const std::string code = state.code;
		const auto        path = std::filesystem::path(kSavePath);
		std::error_code   error;
		std::filesystem::create_directories(path.parent_path(), error);

		const auto write = [&](const std::filesystem::path& a_path) {
			std::ofstream file(a_path, std::ios::binary | std::ios::trunc);
			if (!file) {
				return false;
			}
			file << code << "\n";
			return file.good();
		};

		const auto temporary = std::filesystem::path(path).concat(".tmp");
		bool       written = write(temporary);
		if (written) {
			std::error_code renameError;
			std::filesystem::remove(path, renameError);
			std::filesystem::rename(temporary, path, renameError);
			if (renameError) {
				written = false;
			}
		}
		if (!written && !write(path)) {
			state.lastError = std::format("Language.txt: could not write {}", path.string());
			Debug(L"localization: could not write " + path.wstring());
			return false;
		}

		std::ifstream file(path, std::ios::binary);
		std::string   readBack;
		if (file) {
			std::getline(file, readBack);
		}
		if (Trim(readBack) != code) {
			state.lastError = std::format("Language.txt: read back '{}', wrote '{}' (the game may be running under a virtual file system)", readBack, code);
			Debug(L"localization: read back mismatch");
			return false;
		}
		state.lastError.clear();
		return true;
	}

	const char* LastError()
	{
		auto&       state = S();
		std::lock_guard lock(state.mutex);
		return state.lastError.c_str();
	}
}
