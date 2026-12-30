#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>
#include <limits>
#include <utility>
#include <vector>

namespace zygote::distort::presets
{
/** Versioned, human-readable preset files (docs/ARCHITECTURE.md section 7).

    {
      "schema": "zygote-distort-preset", "schemaVersion": 1,
      "name": "...", "category": "...", "description": "...", "intendedSource": "...",
      "intendedResult": "...", "intensity": "...", "modules": [...], "limitations": "...",
      "author": "...", "version": "1.0.0",
      "routing": { "order": "1,0,3,2", "lanes": "0,0,1,1" },
      "parameters": { "<parameter id>": <value in the parameter's natural unit, choices by name> }
    }

    Parameters missing from a file take their default value, so presets stay valid when new
    parameters are added. Unknown keys are ignored. Values are clamped by the parameter range. */
struct PresetInfo
{
    juce::String key;          // "factory:<name>" or "user:<file name>"
    juce::String name, category, description, intendedSource, intendedResult, limitations, intensity, modules;
    juce::String order, lanes;
    bool factory = false;
    /** Level generated on the material the preset was made on ("calibration.generatedDb"): what
        ADAPT brings the user's signal to. Not a number when the file has none. */
    double generatedDb = std::numeric_limits<double>::quiet_NaN();
    juce::File file;           // user presets
    juce::String json;         // factory presets (embedded text)
};

inline constexpr const char* kSchemaName = "zygote-distort-preset";
inline constexpr int kSchemaVersion = 1;

class PresetManager
{
public:
    using ApplyRouting = std::function<void (const juce::String& order, const juce::String& lanes)>;
    using CaptureRouting = std::function<std::pair<juce::String, juce::String>()>;

    PresetManager (juce::AudioProcessorValueTreeState& state, ApplyRouting applyRouting, CaptureRouting captureRouting);

    /** Called after a preset has been applied (ADAPT follows it). */
    std::function<void (const PresetInfo&)> onApplied;
    /** Level the current setting generates on the user's signal, stored in saved presets; not a
        number when nothing has been heard yet. */
    std::function<double()> measuredGeneratedDb;

    /** Rescans the user folder (factory presets are read once from the binary). */
    void refresh();

    /** Current routing as text ("order|lanes"), part of what a preset restores: the preset bar
        uses it to show a routing change as a modification. */
    [[nodiscard]] juce::String routingSignature() const
    {
        if (! captureRouting)
            return {};
        const auto r = captureRouting();
        return r.first + "|" + r.second;
    }

    [[nodiscard]] const std::vector<PresetInfo>& getPresets() const noexcept { return presets; }
    [[nodiscard]] int getCurrentIndex() const;
    [[nodiscard]] juce::String getCurrentName() const;

    /** Message thread only. Applies the preset as host-visible parameter changes. */
    bool load (int index);
    bool loadNext (int direction);
    juce::Result applyJson (const juce::String& jsonText, const juce::String& displayName);

    juce::Result saveUser (const juce::String& name, const juce::String& category, const juce::String& description);
    juce::Result renameUser (int index, const juce::String& newName);
    juce::Result duplicate (int index);
    juce::Result deleteUser (int index);

    void toggleFavourite (int index);
    [[nodiscard]] bool isFavourite (int index) const;

    /** Serialises the current parameter values as preset JSON. */
    [[nodiscard]] juce::String captureCurrent (const juce::String& name, const juce::String& category,
                                               const juce::String& description) const;

    /** Parses and validates preset text; on success fills info (without key/file). */
    static juce::Result parse (const juce::String& jsonText, PresetInfo& info, juce::var& parameters);

    static juce::File getRootDirectory();
    static juce::File getUserPresetDirectory();

    /** Tests only: redirects user presets and favourites to another folder (empty = default). */
    static void setRootDirectoryOverride (const juce::File& folder);

private:
    void loadFactoryPresets();
    void loadFavourites();
    void saveFavourites() const;
    void setCurrentName (const juce::String& name);

    juce::AudioProcessorValueTreeState& state;
    ApplyRouting applyRouting;
    CaptureRouting captureRouting;
    std::vector<PresetInfo> factory, presets;
    juce::StringArray favourites;
};

} // namespace zygote::distort::presets
