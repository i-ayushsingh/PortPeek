#pragma once

#include <string_view>

namespace PortPeekCore {

// Validates a bounded JSON object and reports its top-level member slices.
// Consumers inspect only the keys needed for their format.
class JsonObjectReader {
public:
    explicit JsonObjectReader(std::wstring_view text) : m_text(text) {}

    template<class Member>
    bool Read(Member member) {
        if (!Take(L'{')) return false;
        if (!Take(L'}')) {
            do {
                Space();
                const auto keyStart = m_pos;
                if (!String()) return false;
                const auto key = m_text.substr(keyStart + 1, m_pos - keyStart - 2);
                if (!Take(L':')) return false;
                Space();
                const auto valueStart = m_pos;
                if (!Value(1)) return false;
                member(key, m_text.substr(valueStart, m_pos - valueStart));
            } while (Take(L','));
            if (!Take(L'}')) return false;
        }
        Space();
        return m_pos == m_text.size();
    }

private:
    void Space() {
        while (m_pos < m_text.size() && std::wstring_view(L" \t\r\n").find(m_text[m_pos]) != std::wstring_view::npos) ++m_pos;
    }
    wchar_t Peek() const { return m_pos < m_text.size() ? m_text[m_pos] : L'\0'; }
    bool Take(wchar_t token) {
        Space();
        if (Peek() != token) return false;
        ++m_pos;
        return true;
    }
    bool String() {
        if (!Take(L'"')) return false;
        while (m_pos < m_text.size()) {
            const auto ch = m_text[m_pos++];
            if (ch == L'"') return true;
            if (ch < 0x20) return false;
            if (ch != L'\\') continue;
            if (m_pos == m_text.size()) return false;
            const auto escape = m_text[m_pos++];
            if (escape == L'u') {
                for (int i = 0; i < 4; ++i) {
                    if (m_pos == m_text.size() || std::wstring_view(L"0123456789abcdefABCDEF").find(m_text[m_pos++]) == std::wstring_view::npos) return false;
                }
            } else if (std::wstring_view(L"\"\\/bfnrt").find(escape) == std::wstring_view::npos) return false;
        }
        return false;
    }
    bool Digits() {
        const auto start = m_pos;
        while (Peek() >= L'0' && Peek() <= L'9') ++m_pos;
        return m_pos != start;
    }
    bool Number() {
        if (Peek() == L'-') ++m_pos;
        if (Peek() == L'0') ++m_pos;
        else if (!Digits()) return false;
        if (Peek() == L'.') { ++m_pos; if (!Digits()) return false; }
        if (Peek() == L'e' || Peek() == L'E') {
            ++m_pos;
            if (Peek() == L'-' || Peek() == L'+') ++m_pos;
            return Digits();
        }
        return true;
    }
    bool Value(int depth) {
        if (depth > 48) return false;
        Space();
        const auto ch = Peek();
        if (ch == L'"') return String();
        if (ch == L'{' || ch == L'[') {
            ++m_pos;
            const auto end = ch == L'{' ? L'}' : L']';
            if (Take(end)) return true;
            do {
                if (ch == L'{' && (!String() || !Take(L':'))) return false;
                if (!Value(depth + 1)) return false;
            } while (Take(L','));
            return Take(end);
        }
        for (const std::wstring_view literal : {L"true", L"false", L"null"}) {
            if (m_text.substr(m_pos, literal.size()) == literal) { m_pos += literal.size(); return true; }
        }
        return Number();
    }

    std::wstring_view m_text;
    size_t m_pos = 0;
};

} // namespace PortPeekCore
