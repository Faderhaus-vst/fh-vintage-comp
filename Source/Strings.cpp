// FH Vintage Comp: Wörterbuch Englisch/Deutsch (Schlüssel, Englisch, Deutsch). Anleitung: FH Kit\I18N.md.
#include "PbI18n.h"

const pb::i18n::Table& pb::i18n::pluginStrings()
{
    static const Table table {
        // Parameter (Host und Editor)
        { "param.mode",      "Mode",           "Modus" },
        { "param.threshold", "Threshold",      "Threshold" },
        { "param.ratio",     "Ratio",          "Ratio" },
        { "param.attack",    "Attack",         "Attack" },
        { "param.release",   "Release",        "Release" },
        { "param.drive",     "Drive",          "Färbung" },
        { "param.scHpOn",    "SC High-Pass",   "SC-Hochpass" },
        { "param.scHpFreq",  "SC HP Freq",     "SC-Frequenz" },
        { "param.gain",      "Gain",           "Gain" },
        { "param.autoGain",  "Auto Gain",      "Auto-Gain" },
        { "param.mix",       "Mix",            "Mix" },

        // Auswahl (Reihenfolge = gespeicherter Index)
        { "choice.mode.opto",  "Opto",   "Opto" },
        { "choice.mode.tube",  "Tube",   "Röhre" },
        { "choice.mode.punch", "Punch",  "Punch" },
        { "choice.mode.glue",  "Glue",   "Kleber" },

        // Anzeige
        { "label.curve",  "Curve", "Kennlinie" },
        { "label.gainReduction", "Gain Reduction", "Gain Reduction" },
        { "tip.vu",       "VU meter: gain reduction (needle falls to the left, 300 ms ballistics)",
                          "VU-Meter: Absenkung (Nadel fällt nach links, Ballistik 300 ms)" },
        { "tip.history",  "History: input (area), output (line), gain reduction (from the top, line = peak of the last 1.5 s). "
                          "Drag the threshold line.",
                          "Verlauf: Eingang (Fläche), Ausgang (Linie), Absenkung (von oben, Strich = Spitze der letzten 1,5 s). "
                          "Threshold-Linie zum Ziehen." },
        { "tip.curve",    "Transfer curve of the mode incl. gain: drag the point sideways = threshold, mouse wheel = ratio. "
                          "The dot shows the current input level.",
                          "Kennlinie des Modus mit Gain: Punkt seitlich ziehen = Threshold, Mausrad = Ratio. "
                          "Der helle Punkt zeigt den aktuellen Eingangspegel." },

        // Werks-Presets (Kategorien Dezent und Kreativ stehen im Kit)
        { "Master",                 "Master",              "Master" },
        { "preset.softTouch",       "Soft Touch",          "Sanfte Hand" },
        { "preset.gentleGlue",      "Gentle Glue",         "Sanft verbinden" },
        { "preset.optoLeveler",     "Opto Leveler",        "Opto-Ausgleich" },
        { "preset.tubeWarmth",      "Tube Warmth",         "Röhrenwärme" },
        { "preset.punchyMaster",    "Punchy Master",       "Master mit Punch" },
        { "preset.busGlue",         "Bus Glue",            "Summe verbinden" },
        { "preset.lowEndControl",   "Low-End Control",     "Bass im Griff" },
        { "preset.loudPush",        "Loud Push",           "Laut nach vorn" },
        { "preset.parallelTube",    "Parallel Tube",       "Röhre parallel" },
        { "preset.vintageColour",   "Vintage Colour",      "Alte Färbung" },
    };
    return table;
}
