// Messprogramm für FH Vintage Comp - prüft Kennlinien, Zeiten, Charakter der Modi, Auto-Gain, Sidechain-Hochpass,
// Mix, Latenz 0, Knackser beim Moduswechsel und dass nie NaN/Inf entsteht.
#include "VintageCompDsp.h"
#include "PbTest.h"
#include <memory>

using namespace pbtest;
using Dsp = VintageCompDsp;

namespace
{
    const char* modeName (int m) { static const char* n[] = { "Opto", "Tube", "Punch", "Glue" }; return n[m]; }

    std::unique_ptr<Dsp> make (double sr, int channels = 2)
    {
        auto d = std::make_unique<Dsp>();
        d->prepare (sr, 512, channels);
        return d;
    }

    /** In Blöcken verarbeiten (wie ein Host). */
    void run (Dsp& d, Buffer& x, const Dsp::Settings& s, int block = 256)
    {
        for (int start = 0; start < x.getNumSamples(); start += block)
        {
            const int len = juce::jmin (block, x.getNumSamples() - start);
            Buffer view (x.getArrayOfWritePointers(), x.getNumChannels(), start, len);
            d.process (view, s);
        }
    }

    Dsp::Settings clean (int mode)
    {
        Dsp::Settings s;
        s.mode = mode;
        s.drive = 0.0f;
        s.autoGain = false;
        s.scHpOn = false;
        return s;
    }

    Buffer stepTone (double sr, float loDb, float hiDb, double switchAt, double backAt, double seconds)
    {
        auto b = sine (1000.0, seconds, sr, 1.0f);
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / sr;
            const float g = juce::Decibels::decibelsToGain ((t >= switchAt && t < backAt) ? hiDb : loDb);
            for (int ch = 0; ch < b.getNumChannels(); ++ch)
                b.setSample (ch, i, b.getSample (ch, i) * g);
        }
        return b;
    }

    /** Absenkung nach jedem Block von 16 Samples. */
    std::vector<float> trace (Dsp& d, Buffer& x, const Dsp::Settings& s, int hop = 16)
    {
        std::vector<float> out;
        for (int start = 0; start + hop <= x.getNumSamples(); start += hop)
        {
            Buffer view (x.getArrayOfWritePointers(), x.getNumChannels(), start, hop);
            d.process (view, s);
            out.push_back (d.getReductionDb());
        }
        return out;
    }

    int stepsToReach (const std::vector<float>& v, int from, float a, float b, float fraction)
    {
        const float target = a + fraction * (b - a);
        for (int k = from; k < (int) v.size(); ++k)
            if ((b > a && v[(size_t) k] >= target) || (b < a && v[(size_t) k] <= target))
                return k - from;
        return -1;
    }

    /** Obertöne einer 1-kHz-Messung relativ zur Grundwelle (dB). */
    struct Harmonics { float h2 = -200.0f, h3 = -200.0f; };
    Harmonics harmonics (const Buffer& b, double sr, int start, int len)
    {
        const float f1 = magnitudeAt (b, 1000.0, sr, 0, start, len);
        return { toDb (magnitudeAt (b, 2000.0, sr, 0, start, len) / f1), toDb (magnitudeAt (b, 3000.0, sr, 0, start, len) / f1) };
    }
}

int main()
{
    Report r ("FH Vintage Comp");

    //--- 1: Kennlinien (statisch) je Modus und Abtastrate --------------------------------------
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        const juce::String at = " @ " + juce::String ((int) sr / 1000) + " kHz";
        for (int mode = 0; mode < Dsp::numModes; ++mode)
        {
            auto s = clean (mode);
            s.thresholdDb = -24.0f;
            s.ratio = 4.0f;
            float worst = 0.0f;
            juce::String detail;
            for (float inDb : { -40.0f, -30.0f, -24.0f, -18.0f, -12.0f, -6.0f, 0.0f })
            {
                auto d = make (sr);
                auto x = sine (1000.0, 1.2, sr, juce::Decibels::decibelsToGain (inDb));
                run (*d, x, s);
                const float expected = inDb - Dsp::curveDb (mode, inDb, s.thresholdDb, s.ratio);
                const float got = peakDb (x, (int) (0.9 * sr), (int) (0.25 * sr));
                worst = juce::jmax (worst, std::abs (got - expected));
                detail << fmt (inDb, 0) << "->" << fmt (got, 1) << " ";
            }
            r.check (worst < 0.25f, juce::String ("Kennlinie ") + modeName (mode) + at + " (Abw. " + fmt (worst, 2) + " dB): " + detail);
        }
    }

    //--- 2: Kennlinien unterscheiden sich hörbar -------------------------------------------------
    {
        const float thr = -24.0f, ratio = 4.0f;
        const float t6 = Dsp::curveDb (Dsp::tube, thr + 6.0f, thr, ratio);
        const float o0 = Dsp::curveDb (Dsp::opto, thr, thr, ratio), g0 = Dsp::curveDb (Dsp::glue, thr, thr, ratio);
        const float p0 = Dsp::curveDb (Dsp::punch, thr, thr, ratio);
        r.check (o0 > g0 + 0.15f && g0 > p0 + 0.1f, "An der Schwelle (Knie): Opto " + fmt (o0, 2) + " > Glue " + fmt (g0, 2) + " > Punch " + fmt (p0, 2)
                                                         + " dB Absenkung - weites, mittleres, fast hartes Knie");
        const float o4 = Dsp::curveDb (Dsp::opto, thr - 4.0f, thr, ratio), p4 = Dsp::curveDb (Dsp::punch, thr - 4.0f, thr, ratio);
        r.check (o4 > 0.1f && p4 == 0.0f, "4 dB unter der Schwelle greift nur Opto schon (" + fmt (o4, 2) + " dB), Punch noch nicht");
        // Tube: Ratio wächst mit dem Pegel (Steigung der Absenkung zunehmend)
        const float slopeLow = Dsp::curveDb (Dsp::tube, thr + 4.0f, thr, ratio) - Dsp::curveDb (Dsp::tube, thr, thr, ratio);
        const float slopeHigh = Dsp::curveDb (Dsp::tube, thr + 34.0f, thr, ratio) - Dsp::curveDb (Dsp::tube, thr + 30.0f, thr, ratio);
        r.check (slopeLow < 0.6f * slopeHigh && slopeHigh > 0.6f * 4.0f * 0.75f,
                 "Tube: Ratio wächst mit dem Pegel (Absenkung je 4 dB: " + fmt (slopeLow, 2) + " an der Schwelle, " + fmt (slopeHigh, 2) + " weit darüber), "
                 "6 dB darüber " + fmt (t6, 2) + " dB");
        bool zeroBelow = true;
        for (int m = 0; m < Dsp::numModes; ++m)
            zeroBelow = zeroBelow && Dsp::curveDb (m, thr - 10.0f, thr, ratio) == 0.0f && Dsp::curveDb (m, -60.0f, thr, 10.0f) == 0.0f;
        r.check (zeroBelow, "Alle Modi: 10 dB unter der Schwelle keine Absenkung");
        bool ratioOne = true;
        for (int m = 0; m < Dsp::numModes; ++m)
            ratioOne = ratioOne && Dsp::curveDb (m, 0.0f, -40.0f, 1.0f) == 0.0f;
        r.check (ratioOne, "Ratio 1:1 = keine Absenkung (alle Modi)");
    }

    //--- 3: Färbung je Modus (Obertöne) ----------------------------------------------------------
    {
        constexpr double sr = 48000.0;
        Harmonics h[Dsp::numModes];
        juce::String detail;
        for (int mode = 0; mode < Dsp::numModes; ++mode)
        {
            auto d = make (sr);
            auto s = clean (mode);
            s.thresholdDb = 0.0f;   // keine Absenkung: nur die Färbung
            s.drive = 0.5f;
            auto x = sine (1000.0, 1.0, sr, juce::Decibels::decibelsToGain (-6.0f));
            run (*d, x, s);
            h[mode] = harmonics (x, sr, (int) (0.5 * sr), 24000);
            detail << modeName (mode) << " H2 " << fmt (h[mode].h2, 0) << "/H3 " << fmt (h[mode].h3, 0) << "  ";
        }
        r.check (h[Dsp::tube].h2 > -40.0f && h[Dsp::tube].h2 > h[Dsp::tube].h3 + 6.0f, "Tube: vor allem 2. Oberton - " + detail);
        r.check (h[Dsp::punch].h3 > h[Dsp::glue].h3 + 6.0f && h[Dsp::punch].h3 > h[Dsp::opto].h3 + 3.0f,
                 "Punch: deutlich mehr 3. Oberton als Glue und Opto");
        r.check (h[Dsp::punch].h2 < -60.0f && h[Dsp::glue].h2 < -60.0f, "Punch und Glue symmetrisch (kaum 2. Oberton)");
        r.check (h[Dsp::opto].h2 > -60.0f && h[Dsp::opto].h2 < h[Dsp::tube].h2 - 6.0f, "Opto: etwas 2. Oberton, deutlich weniger als Tube");
        r.check (h[Dsp::glue].h3 < h[Dsp::opto].h3, "Glue ist die sanfteste Färbung");

        // Drive 0 = unverändert
        auto d = make (sr);
        auto s = clean (Dsp::tube);
        s.thresholdDb = 0.0f;
        auto x = sine (1000.0, 0.5, sr, 0.5f);
        auto ref = x;
        run (*d, x, s);
        float diff = 0.0f;
        for (int i = 0; i < x.getNumSamples(); ++i)
            diff = juce::jmax (diff, std::abs (x.getSample (0, i) - ref.getSample (0, i)));
        r.check (diff < 1.0e-6f, "Drive 0 und keine Absenkung: Signal unverändert (Abw. " + juce::String (diff, 8) + ")");

        // Färbung hält kleine Pegel unverändert (Steigung 1)
        bool unity = true;
        for (int m = 0; m < Dsp::numModes; ++m)
            unity = unity && std::abs (Dsp::saturate (m, 1.0e-4f, 1.0f) - 1.0e-4f) < 1.0e-6f;
        r.check (unity, "Färbung: Steigung 1 bei kleinen Pegeln (alle Modi, Drive 100 %)");
    }

    //--- 4: Attack und Release (Punch: Attack 0,5-fach, Release 0,7-fach) ------------------------
    {
        constexpr double sr = 48000.0;
        auto d = make (sr);
        auto s = clean (Dsp::punch);
        s.thresholdDb = -30.0f;
        s.ratio = 4.0f;
        s.attackMs = 20.0f;     // wirksam 10 ms
        s.releaseMs = 200.0f;   // wirksam 140 ms
        auto x = stepTone (sr, -40.0f, -6.0f, 0.5, 1.5, 3.0);
        const auto v = trace (*d, x, s);
        const float lo = 0.0f, hi = Dsp::curveDb (Dsp::punch, -6.0f, s.thresholdDb, s.ratio);
        const int up = stepsToReach (v, (int) (0.5 * sr / 16), lo, hi, 0.632f);
        const int down = stepsToReach (v, (int) (1.5 * sr / 16), hi, lo, 0.632f);
        const float attackMs = up * 16 * 1000.0f / (float) sr, releaseMs = down * 16 * 1000.0f / (float) sr;
        r.check (near (attackMs, 10.0f, 2.5f), "Punch-Attack 20 ms -> wirksam 10 ms, gemessen " + fmt (attackMs, 1) + " ms (63 %)");
        // Release beginnt nach dem 10-ms-Spitzenfenster
        r.check (near (releaseMs, 150.0f, 20.0f), "Punch-Release 200 ms -> wirksam 140 ms + 10 ms Fenster, gemessen " + fmt (releaseMs, 0) + " ms");
    }

    //--- 5: Opto-Release hängt von der Vorgeschichte ab ------------------------------------------
    {
        constexpr double sr = 48000.0;
        auto releaseAfter = [&] (double burst)
        {
            auto d = make (sr);
            auto s = clean (Dsp::opto);
            s.thresholdDb = -30.0f;
            s.ratio = 4.0f;
            s.attackMs = 5.0f;
            s.releaseMs = 200.0f;
            auto x = stepTone (sr, -60.0f, -6.0f, 0.2, 0.2 + burst, 0.2 + burst + 3.0);
            const auto v = trace (*d, x, s);
            const int end = (int) ((0.2 + burst) * sr / 16);
            const float hi = v[(size_t) end - 1];
            return stepsToReach (v, end, hi, 0.0f, 0.632f) * 16 * 1000.0f / (float) sr;
        };
        const float shortRel = releaseAfter (0.08), longRel = releaseAfter (4.0);
        r.check (longRel > 2.5f * shortRel, "Opto: Release nach kurzer Absenkung " + fmt (shortRel, 0) + " ms, nach 4 s Absenkung "
                                                + fmt (longRel, 0) + " ms (programmabhängig)");
    }

    //--- 6: Auto-Gain und Gain -------------------------------------------------------------------
    {
        constexpr double sr = 48000.0;
        for (int mode : { (int) Dsp::opto, (int) Dsp::tube })
        {
            auto d = make (sr);
            auto s = clean (mode);
            s.thresholdDb = -20.0f;
            s.ratio = 3.0f;
            s.autoGain = true;
            s.gainDb = 1.5f;
            auto x = sine (1000.0, 1.2, sr, 1.0f);
            run (*d, x, s);
            const float expected = 0.0f - Dsp::curveDb (mode, 0.0f, -20.0f, 3.0f) + Dsp::autoGainDb (mode, -20.0f, 3.0f) + 1.5f;
            const float got = peakDb (x, (int) (0.9 * sr), (int) (0.25 * sr));
            r.check (near (got, expected, 0.25f), juce::String ("Auto-Gain + Gain 1,5 dB (") + modeName (mode) + "): 0 dBFS -> " + fmt (got, 2)
                                                      + " dBFS, erwartet " + fmt (expected, 2) + " (halbe Absenkung bei 0 dBFS ausgeglichen)");
        }
    }

    //--- 7: Sidechain-Hochpass -------------------------------------------------------------------
    {
        constexpr double sr = 48000.0;
        auto grAt = [&] (bool hpOn)
        {
            auto d = make (sr);
            auto s = clean (Dsp::punch);
            s.thresholdDb = -20.0f;
            s.ratio = 4.0f;
            s.scHpOn = hpOn;
            s.scHpHz = 150.0f;
            auto x = sine (40.0, 1.5, sr, 0.5f);
            run (*d, x, s);
            return d->getReductionDb();
        };
        const float off = grAt (false), on = grAt (true);
        r.check (off > 8.0f && on < off - 6.0f, "SC-Hochpass 150 Hz: Absenkung bei 40 Hz " + fmt (off, 1) + " dB -> " + fmt (on, 1) + " dB");
    }

    //--- 8: Mix, Latenz, Stille, Mono ------------------------------------------------------------
    {
        constexpr double sr = 48000.0;
        {
            auto d = make (sr);
            Dsp::Settings s;
            s.mode = Dsp::tube;
            s.thresholdDb = -30.0f;
            s.drive = 1.0f;
            s.mix = 0.0f;
            auto x = noise (1.0, sr, 0.5f);
            auto ref = x;
            run (*d, x, s);
            float diff = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < x.getNumSamples(); ++i)
                    diff = juce::jmax (diff, std::abs (x.getSample (ch, i) - ref.getSample (ch, i)));
            r.check (diff == 0.0f, "Mix 0 %: Ausgang = Eingang (bitgleich)");
        }
        for (int mode = 0; mode < Dsp::numModes; ++mode)
        {
            auto d = make (sr);
            Dsp::Settings s;   // Standard mit Färbung
            s.mode = mode;
            auto x = impulse (4096, 100);
            for (int ch = 0; ch < 2; ++ch)
                x.setSample (ch, 100, 0.1f);
            run (*d, x, s);
            r.check (indexOfPeak (x) == 100, juce::String ("Latenz 0 (") + modeName (mode) + "): Impuls bleibt bei Sample 100");
        }
        {
            auto d = make (sr);
            Dsp::Settings s;
            s.mode = Dsp::tube;
            s.drive = 1.0f;
            s.gainDb = 12.0f;
            auto x = silence (1.0, sr);
            run (*d, x, s);
            r.check (peak (x) == 0.0f, "Stille bleibt still (Tube, Drive 100 %, Gain +12)");
        }
        {
            auto d = make (sr, 1);
            auto s = clean (Dsp::glue);
            s.thresholdDb = -24.0f;
            s.ratio = 4.0f;
            auto x = sine (1000.0, 1.2, sr, 0.5f, 1);
            run (*d, x, s);
            const float expected = -6.02f - Dsp::curveDb (Dsp::glue, -6.02f, -24.0f, 4.0f);
            r.check (near (peakDb (x, (int) (0.9 * sr), (int) (0.25 * sr)), expected, 0.25f), "Mono: Kennlinie wie Stereo");
        }
    }

    //--- 9: keine Knackser bei Modus- und Parameterwechsel ----------------------------------------
    {
        constexpr double sr = 48000.0;
        const float amp = 0.5f;
        // a) Regelung: Modus (Kennlinie/Zeiten), Threshold, Gain, SC-Hochpass springen - ohne Färbung
        {
            auto d = make (sr);
            auto s = clean (Dsp::opto);
            s.ratio = 4.0f;
            auto x = sine (200.0, 4.0, sr, amp);
            const int block = 480;
            for (int start = 0, k = 0; start < x.getNumSamples(); start += block, ++k)
            {
                if (k % 20 == 0)
                {
                    s.mode = (k / 20) % Dsp::numModes;
                    s.thresholdDb = (k / 20) % 2 == 0 ? -20.0f : -6.0f;
                    s.gainDb = (k / 20) % 3 == 0 ? 6.0f : -3.0f;
                    s.scHpOn = (k / 20) % 2 == 1;
                }
                Buffer view (x.getArrayOfWritePointers(), 2, start, block);
                d->process (view, s);
            }
            const float natural = amp * 2.0f * (float) std::sin (juce::MathConstants<double>::pi * 200.0 / sr) * 2.0f;   // +6 dB Gain
            const float step = maxStep (x);
            r.check (step < natural * 1.05f, "Modus/Threshold/Gain/SC-HP springen ohne Knackser (größter Sprung " + fmt (step, 4)
                                                 + ", Sinus +6 dB allein " + fmt (natural, 4) + ")");
        }
        // b) Färbung: Moduswechsel bei Drive 80 % blendet über - kein Sprung größer als im ruhigen Betrieb
        {
            auto settingsFor = [] (int mode) { auto s = clean (mode); s.thresholdDb = 0.0f; s.drive = 0.8f; return s; };
            float natural = 0.0f;
            for (int m = 0; m < Dsp::numModes; ++m)
            {
                auto d = make (sr);
                auto x = sine (200.0, 0.5, sr, amp);
                run (*d, x, settingsFor (m), 480);
                natural = juce::jmax (natural, maxStep (x));
            }
            auto d = make (sr);
            auto x = sine (200.0, 4.0, sr, amp);
            for (int start = 0, k = 0; start < x.getNumSamples(); start += 480, ++k)
            {
                Buffer view (x.getArrayOfWritePointers(), 2, start, 480);
                d->process (view, settingsFor ((k / 20) % Dsp::numModes));
            }
            const float step = maxStep (x);
            r.check (step < natural * 1.1f, "Färbung: Moduswechsel blendet über (größter Sprung " + fmt (step, 4) + ", ruhig " + fmt (natural, 4) + ")");
        }
    }

    //--- 10: keine NaN/Inf, auch bei Extremwerten ------------------------------------------------
    {
        bool finite = true;
        for (double sr : { 22050.0, 44100.0, 192000.0 })
            for (int mode = 0; mode < Dsp::numModes; ++mode)
            {
                auto d = make (sr);
                Dsp::Settings s;
                s.mode = mode;
                s.thresholdDb = -40.0f;
                s.ratio = 10.0f;
                s.attackMs = 0.1f;
                s.releaseMs = 20.0f;
                s.drive = 1.0f;
                s.gainDb = 12.0f;
                s.scHpHz = 500.0f;
                auto x = noise (0.5, sr, 100.0f);   // +40 dBFS
                for (int i = 0; i < 64; ++i)
                    x.setSample (0, i, 1.0e-30f);    // Denormale
                for (int i = 64; i < 4000; ++i)
                    x.setSample (1, i, 1.0f);         // Gleichspannung
                run (*d, x, s);
                finite = finite && allFinite (x);
                auto quiet = silence (0.5, sr);
                run (*d, quiet, s);
                finite = finite && allFinite (quiet);
            }
        r.check (finite, "Keine NaN/Inf: +40 dBFS Rauschen, Denormale, Gleichspannung, alle Modi, 22-192 kHz");
    }

    return r.finish();
}
