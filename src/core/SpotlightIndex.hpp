#pragma once
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace lequ {

struct SpotlightEntry {
    enum class Kind { App, Command, MathResult, ClipItem };
    Kind kind = Kind::App;
    std::wstring title;
    std::wstring subtitle;
    std::wstring actionId; // path or internal command id
};

class SpotlightIndex {
public:
    void BuildAsync();
    void BuildSync();

    std::vector<SpotlightEntry> Query(const std::wstring& input, size_t maxResults = 8) const;
    std::vector<SpotlightEntry> GetAllApps(size_t maxCount = 25) const;

    // In-memory clipboard ring (max 20 items, never persisted to disk)
    void RecordClipboardText(const std::wstring& text);
    std::vector<std::wstring> GetClipboardHistory() const;

    // Offline recursive-descent calculator & unit converter
    static bool TryEvaluateMathOrUnit(const std::wstring& query, std::wstring& outAnswer, std::wstring& outDetail);

private:
    mutable std::mutex mtx_;
    std::vector<SpotlightEntry> apps_;
    std::deque<std::wstring> clipboard_;
};

} // namespace lequ
