#include "PbPlugin.h"
#include "PbLayout.h"
#include "VintageCompDsp.h"
#include "CurveDisplay.h"
#include "DynDemo.h"

using namespace juce;

namespace
{
    /** Anzeige (Schema 7c, §6.11): links der VU-Zeiger mit der Absenkung (240 px), daneben die quadratische Kennlinie,
        rechts der Verlauf mit Threshold-Linie und GR-Meter - drei Mulden mit 10 px Abstand. */
    class CompView : public Component,
                     private pb::i18n::Listener
    {
    public:
        CompView (std::unique_ptr<CurveDisplay> c, std::unique_ptr<pb::HistoryDisplay> h, std::function<float()> reductionDb)
            : reduction (std::move (reductionDb)), curve (std::move (c)), history (std::move (h))
        {
            setInterceptsMouseClicks (false, true);
            vu.setValue (-reduction());
            addAndMakeVisible (vu);
            addAndMakeVisible (*curve);
            addAndMakeVisible (*history);
        }

        void resized() override
        {
            auto r = getLocalBounds();
            vu.setBounds (r.removeFromLeft (240));
            r.removeFromLeft (10);
            curve->setBounds (r.removeFromLeft (jmin (348, r.getHeight())));
            r.removeFromLeft (10);
            history->setBounds (r);
        }

    private:
        void languageChanged() override { vu.updateTexts(); }

        // Absenkung in VU: 0 = keine, die Nadel fällt nach links (Ballistik 300 ms im Meter)
        std::function<float()> reduction;
        pb::VuPanel vu { "label.gainReduction", pb::VuPanel::Source::vu, [this] { return -reduction(); } };
        std::unique_ptr<CurveDisplay> curve;
        std::unique_ptr<pb::HistoryDisplay> history;
    };
}

/**
    FH Vintage Comp: Mastering-Kompressor mit Röhren-/Opto-Charakter (Reihe Mastering Essentials).
    Modi Opto, Tube, Punch, Glue mit eigener Kennlinie, Regelzeit und Sättigung; Sidechain-Hochpass,
    Gain + Auto-Gain, Mix. Latenz 0.
*/
class VintageCompProcessor : public pb::Processor
{
public:
    VintageCompProcessor() : pb::Processor (createLayout()) {}

    static pb::Layout createLayout()
    {
        pb::Layout layout;
        layout.add (pb::choiceParam ("mode", "param.mode",
                                     { "choice.mode.opto", "choice.mode.tube", "choice.mode.punch", "choice.mode.glue" },
                                     VintageCompDsp::opto));
        layout.add (pb::dbParam ("threshold", "param.threshold", -40.0f, 0.0f, -12.0f));
        layout.add (pb::floatParam ("ratio", "param.ratio", 1.0f, 10.0f, 2.0f, ":1", 3.0f, 1));
        layout.add (pb::msParam ("attack", "param.attack", 0.1f, 100.0f, 10.0f));
        layout.add (pb::msParam ("release", "param.release", 20.0f, 2000.0f, 200.0f));
        layout.add (pb::percentParam ("drive", "param.drive", 0.25f));
        layout.add (pb::boolParam ("scHpOn", "param.scHpOn", true));
        layout.add (pb::hzParam ("scHpFreq", "param.scHpFreq", 20.0f, 500.0f, 80.0f));
        layout.add (pb::dbParam ("gain", "param.gain", -12.0f, 12.0f, 0.0f));
        layout.add (pb::boolParam ("autoGain", "param.autoGain", true));
        layout.add (pb::percentParam ("mix", "param.mix", 1.0f));
        return layout;
    }

    StringArray getEditorParameters() const override
    {
        return { "mode", "threshold", "ratio", "attack", "release", "drive", "scHpOn", "scHpFreq", "gain", "autoGain", "mix" };
    }

    Point<int> getEditorSize() const override { return { 1220, 520 }; }

    // Schema 7c: Gain ist ein Pegel -> Fader (bipolar mit Mittelraste)
    pb::ControlStyle getControlStyle (const String& id) const override
    {
        pb::ControlStyle s;
        if (id == "gain")
            s.widget = pb::Widget::fader;
        return s;
    }
    Colour getPluginColour() const override { return ds::alu::pluginColour ("Vintage Comp"); }   // Schema 7c

    // Werks-Presets für den Master. Nur Abweichungen vom Standard (Opto, Threshold -12, Ratio 2, Attack 10,
    // Release 200, Drive 25 %, SC-Hochpass an 80 Hz, Gain 0, Auto-Gain an, Mix 100 %).
    // Modus: 0 Opto, 1 Tube, 2 Punch, 3 Glue.
    std::vector<pb::Preset> getFactoryPresets() const override
    {
        return {
            { "Dezent",  "preset.softTouch",     { { "threshold", -8 },  { "ratio", 1.3f }, { "attack", 20 }, { "release", 600 }, { "drive", 10 } } },
            { "Dezent",  "preset.gentleGlue",    { { "mode", 3 }, { "threshold", -10 }, { "ratio", 1.5f }, { "attack", 30 }, { "release", 300 }, { "drive", 15 } } },
            { "Master",  "preset.optoLeveler",   { { "threshold", -14 }, { "attack", 10 }, { "release", 400 } } },
            { "Master",  "preset.tubeWarmth",    { { "mode", 1 }, { "threshold", -16 }, { "ratio", 2.5f }, { "attack", 20 }, { "release", 250 }, { "drive", 45 } } },
            { "Master",  "preset.punchyMaster",  { { "mode", 2 }, { "threshold", -12 }, { "ratio", 3 }, { "attack", 30 }, { "release", 120 }, { "drive", 30 } } },
            { "Master",  "preset.busGlue",       { { "mode", 3 }, { "threshold", -14 }, { "attack", 10 }, { "release", 150 }, { "drive", 20 }, { "scHpFreq", 120 } } },
            { "Master",  "preset.lowEndControl", { { "mode", 3 }, { "threshold", -16 }, { "ratio", 3 }, { "attack", 15 }, { "scHpOn", 0 }, { "drive", 20 } } },
            { "Master",  "preset.loudPush",      { { "mode", 2 }, { "threshold", -18 }, { "ratio", 4 }, { "attack", 5 }, { "release", 80 }, { "drive", 50 },
                                                   { "scHpFreq", 150 } } },
            { "Kreativ", "preset.parallelTube",  { { "mode", 1 }, { "threshold", -28 }, { "ratio", 6 }, { "attack", 3 }, { "release", 150 }, { "drive", 70 },
                                                   { "mix", 40 } } },
            { "Kreativ", "preset.vintageColour", { { "mode", 1 }, { "threshold", -6 }, { "ratio", 1.5f }, { "drive", 90 } } },
        };
    }

    std::unique_ptr<Component> createDisplay() override
    {
        auto history = std::make_unique<pb::HistoryDisplay> ([this]
        {
            auto f = dyn::takeFrame (dsp.meter);
            lastInputDb.store (f.inDb);
            lastReductionDb.store (f.gainDb);
            return f;
        });
        history->floorDb = -48.0f;
        history->gainRangeDb = 48.0f;   // GR-Meter auf der Pegelskala (Alu v2, wie FH Compressor)
        history->lineLabels = pb::HistoryDisplay::LineLabels::plain;
        history->lines.push_back ({ "param.threshold", [this] { return param ("threshold"); },
                                    [this] (float db) { dyn::setParameter (params, "threshold", db); } });
        pb::setTooltipKey (*history, "tip.history");

        auto curve = std::make_unique<CurveDisplay> (params, [this] { return lastInputDb.load(); });
        pb::setTooltipKey (*curve, "tip.curve");

        if (dyn::demoRequested())
        {
            VintageCompDsp demo;
            demo.prepare (48000.0, 1600, 2);
            const auto s = settings();
            history->fill (dyn::demoFrames ([&] (AudioBuffer<float>& b) { demo.process (b, s); },
                                            [&] { auto f = dyn::takeFrame (demo.meter); lastInputDb.store (f.inDb); lastReductionDb.store (f.gainDb); return f; }));
        }
        return std::make_unique<CompView> (std::move (curve), std::move (history), [this] { return lastReductionDb.load(); });
    }

    void prepareDsp (double newSampleRate, int maxBlockSize, int numChannels) override
    {
        dsp.prepare (newSampleRate, maxBlockSize, numChannels);
    }

    void resetDsp() override { dsp.reset(); }

    void processDsp (AudioBuffer<float>& buffer) override { dsp.process (buffer, settings()); }

private:
    VintageCompDsp::Settings settings() const
    {
        VintageCompDsp::Settings s;
        s.mode = roundToInt (param ("mode"));
        s.thresholdDb = param ("threshold");
        s.ratio = param ("ratio");
        s.attackMs = param ("attack");
        s.releaseMs = param ("release");
        s.drive = param ("drive");
        s.scHpOn = param ("scHpOn") > 0.5f;
        s.scHpHz = param ("scHpFreq");
        s.gainDb = param ("gain");
        s.autoGain = param ("autoGain") > 0.5f;
        s.mix = param ("mix");
        return s;
    }

    VintageCompDsp dsp;
    std::atomic<float> lastInputDb { -100.0f }, lastReductionDb { 0.0f };
};

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new VintageCompProcessor(); }
