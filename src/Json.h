#pragma once

#include <cctype>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Minimal JSON reader for the language dictionaries (objects, arrays, strings,
// numbers, true/false/null). Not a validator: on malformed input it returns
// what it could read, and the loader treats a non-object root as a bad file.

namespace CinematicClash::Json
{
	struct Value
	{
		enum class Type
		{
			kNull,
			kBool,
			kNumber,
			kString,
			kArray,
			kObject
		};

		Type                                       type{ Type::kNull };
		bool                                       boolean{ false };
		double                                     number{ 0.0 };
		std::string                                string;
		std::vector<Value>                         array;
		std::vector<std::pair<std::string, Value>> object;

		const Value* Find(std::string_view a_key) const
		{
			if (type != Type::kObject) {
				return nullptr;
			}
			for (const auto& [key, value] : object) {
				if (key == a_key) {
					return &value;
				}
			}
			return nullptr;
		}

		std::optional<double> Number(std::string_view a_key) const
		{
			const Value* v = Find(a_key);
			return v && v->type == Type::kNumber ? std::optional<double>(v->number) : std::nullopt;
		}
	};

	class Parser
	{
	public:
		explicit Parser(std::string_view a_text) :
			_text(a_text) {}

		Value Parse()
		{
			Skip();
			return ParseValue(0);
		}

	private:
		void Skip()
		{
			while (_pos < _text.size()) {
				const char c = _text[_pos];
				if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
					++_pos;
				} else if (c == '/' && _pos + 1 < _text.size() && _text[_pos + 1] == '/') {
					while (_pos < _text.size() && _text[_pos] != '\n') {
						++_pos;
					}
				} else {
					break;
				}
			}
		}

		std::string ParseString()
		{
			std::string out;
			++_pos;  // opening quote
			while (_pos < _text.size()) {
				const char c = _text[_pos++];
				if (c == '"') {
					break;
				}
				if (c == '\\' && _pos < _text.size()) {
					const char e = _text[_pos++];
					switch (e) {
					case 'n': out += '\n'; break;
					case 't': out += '\t'; break;
					case 'r': out += '\r'; break;
					case 'b': out += '\b'; break;
					case 'f': out += '\f'; break;
					case 'u': {
						unsigned code = 0;
						int      digits = 0;
						while (digits < 4 && _pos < _text.size()) {
							const char digit = _text[_pos];
							unsigned   value = 16;
							if (digit >= '0' && digit <= '9') value = static_cast<unsigned>(digit - '0');
							else if (digit >= 'a' && digit <= 'f') value = static_cast<unsigned>(digit - 'a' + 10);
							else if (digit >= 'A' && digit <= 'F') value = static_cast<unsigned>(digit - 'A' + 10);
							if (value >= 16) break;
							code = code * 16 + value;
							++_pos;
							++digits;
						}
						if (code >= 0xD800 && code <= 0xDBFF && _pos + 1 < _text.size() && _text[_pos] == '\\' && _text[_pos + 1] == 'u') {
							_pos += 2;
							unsigned low = 0;
							int      lowDigits = 0;
							while (lowDigits < 4 && _pos < _text.size()) {
								const char digit = _text[_pos];
								unsigned   value = 16;
								if (digit >= '0' && digit <= '9') value = static_cast<unsigned>(digit - '0');
								else if (digit >= 'a' && digit <= 'f') value = static_cast<unsigned>(digit - 'a' + 10);
								else if (digit >= 'A' && digit <= 'F') value = static_cast<unsigned>(digit - 'A' + 10);
								if (value >= 16) break;
								low = low * 16 + value;
								++_pos;
								++lowDigits;
							}
							if (low >= 0xDC00 && low <= 0xDFFF) {
								code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
							}
						}
						if (code < 0x80) {
							out += static_cast<char>(code);
						} else if (code < 0x800) {
							out += static_cast<char>(0xC0 | (code >> 6));
							out += static_cast<char>(0x80 | (code & 0x3F));
						} else if (code < 0x10000) {
							out += static_cast<char>(0xE0 | (code >> 12));
							out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
							out += static_cast<char>(0x80 | (code & 0x3F));
						} else {
							out += static_cast<char>(0xF0 | (code >> 18));
							out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
							out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
							out += static_cast<char>(0x80 | (code & 0x3F));
						}
						break;
					}
					default: out += e; break;
					}
				} else {
					out += c;
				}
			}
			return out;
		}

		Value ParseValue(int a_depth)
		{
			Value v;
			if (_pos >= _text.size() || a_depth > 64) {
				return v;
			}
			const char c = _text[_pos];
			if (c == '{') {
				v.type = Value::Type::kObject;
				++_pos;
				for (;;) {
					Skip();
					if (_pos >= _text.size()) {
						break;
					}
					if (_text[_pos] == '}') {
						++_pos;
						break;
					}
					if (_text[_pos] == ',') {
						++_pos;
						continue;
					}
					if (_text[_pos] != '"') {
						++_pos;
						continue;
					}
					std::string key = ParseString();
					Skip();
					if (_pos < _text.size() && _text[_pos] == ':') {
						++_pos;
					}
					Skip();
					v.object.emplace_back(std::move(key), ParseValue(a_depth + 1));
				}
			} else if (c == '[') {
				v.type = Value::Type::kArray;
				++_pos;
				for (;;) {
					Skip();
					if (_pos >= _text.size()) {
						break;
					}
					if (_text[_pos] == ']') {
						++_pos;
						break;
					}
					if (_text[_pos] == ',') {
						++_pos;
						continue;
					}
					v.array.push_back(ParseValue(a_depth + 1));
				}
			} else if (c == '"') {
				v.type = Value::Type::kString;
				v.string = ParseString();
			} else if (_text.compare(_pos, 4, "true") == 0) {
				v.type = Value::Type::kBool;
				v.boolean = true;
				_pos += 4;
			} else if (_text.compare(_pos, 5, "false") == 0) {
				v.type = Value::Type::kBool;
				_pos += 5;
			} else if (_text.compare(_pos, 4, "null") == 0) {
				_pos += 4;
			} else {
				const std::size_t start = _pos;
				while (_pos < _text.size() && (std::isdigit(static_cast<unsigned char>(_text[_pos])) || _text[_pos] == '-' ||
												  _text[_pos] == '+' || _text[_pos] == '.' || _text[_pos] == 'e' || _text[_pos] == 'E')) {
					++_pos;
				}
				if (_pos == start) {
					++_pos;  // unknown character, skip it
					return v;
				}
				v.type = Value::Type::kNumber;
				v.number = std::strtod(std::string(_text.substr(start, _pos - start)).c_str(), nullptr);
			}
			return v;
		}

		std::string_view _text;
		std::size_t      _pos{ 0 };
	};

	inline Value Parse(std::string_view a_text)
	{
		return Parser(a_text).Parse();
	}
}
