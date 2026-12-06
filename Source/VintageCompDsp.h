#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "DynCore.h"
#include <array>
#include <vector>

/**
    DSP von FH Vintage Comp: Mastering-Kompressor mit vier Charakter-Modi. Ohne JUCE-Processor, damit der
    Test ihn direkt messen kann. Latenz 0, Stereo immer gekoppelt (Mastering), Mono geht auch.

    Signalweg je Sample:
        Erkennung (Sidechain-Hochpass, Spitze oder RMS je Modus) -> Kennlinie des Modus -> Attack/Release
        -> Absenkung -> Färbung des Modus (Drive) -> Gain + Auto-Gain -> Mix mit dem trockenen Signal.

    Modi (Index = gespeicherter Wert, Reihenfolge nie ändern):
        0 Opto   RMS-Erkennung, weites Knie (12 dB), Release abhängig von der Vorgeschichte (kurz nach kurzer,
                 lang nach langer Absenkung), Attack nie unter 2 ms, weiche Sättigung mit etwas geraden Obertönen.
        1 Tube   Spitzen-Erkennung, Ratio wächst mit dem Pegel (sanfter Einstieg, erst weit über der Schwelle die
                 volle Ratio), asymmetrische Röhrensättigung (vor allem 2. Oberton).
        2 Punch  Spitzen-Erkennung, fast hartes Knie (2 dB), Attack halb so lang, Release 0,7-fach,
                 härtere symmetrische Sättigung (ungerade Obertöne).
        3 Glue   RMS-Erkennung, Knie 6 dB, Zeiten wie eingestellt, sehr sanfte Sättigung.
*/
class VintageCompDsp
{
public:
    enum Mode { opto = 0, tube, punch, glue, numModes };

    struct Settings
    {
        int mode = opto;
        float thresholdDb = -12.0f;
        float ratio = 2.0f;
        float attackMs = 10.0f;
        float releaseMs = 200.0f;
        float drive = 0.25f;        // 0..1 Färbung
        bool scHpOn = true;
        float scHpHz = 80.0f;       // Sidechain-Hochpass
        float gainDb = 0.0f;
        bool autoGain = true;
        float mix = 1.0f;           // 0..1
    };

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();

    /** Verarbeitet den Block an Ort und Stelle. Einstellungen werden pro Block übernommen und geglättet. */
    void process (juce::AudioBuffer<float>&, const Settings&);

    //--- statisch, auch für Anzeige und Test -------------------------------------------
    /** Absenkung in dB (>= 0) der Kennlinie des Modus für einen erkannten Pegel (dBFS, Sinus: Spitzenpegel). */
    static float curveDb (int mode, float levelDb, float thresholdDb, float ratio) noexcept;

    /** Auto-Gain in dB: gleicht die halbe Absenkung bei 0 dBFS aus (vorhersehbar, folgt nicht dem Programm). */
    static float autoGainDb (int mode, float thresholdDb, float ratio) noexcept;

    /** Färbung des Modus: Steigung 1 um 0, drive 0 = unverändert. */
    static float saturate (int mode, float x, float drive) noexcept;

    /** Attack-/Release-Faktor des Modus (Punch schneller). */
    static float attackScale (int mode) noexcept  { return mode == punch ? 0.5f : 1.0f; }
    static float releaseScale (int mode) noexcept { return mode == punch ? 0.7f : 1.0f; }

    float getReductionDb() const noexcept { return grDb; }
    dyn::Meter meter;

private:
    struct Biquad
    {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        float z1 = 0, z2 = 0;
        float process (float x) noexcept
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    void setHighpass (float hz);

    double sampleRate = 44100.0;
    int channels = 2;
    std::array<Biquad, 2> hp;
    float hpHz = -1.0f;
    std::array<float, 2> dcIn {}, dcOut {};
    float rmsState = 0.0f;
    dyn::SlidingMax peakHold;
    float grDb = 0.0f;          // aktuelle Absenkung (dB, >= 0)
    float optoMemory = 0.0f;    // 0..1: wie lange/stark zuletzt abgesenkt wurde (Opto-Release)
    int currentMode = opto, previousMode = opto;
    float modeFade = 1.0f;      // 0..1 Überblendung der Färbung nach Moduswechsel
    bool first = true;

    juce::SmoothedValue<float> threshold, ratio, drive, gain, mix, hpAmount;
};
