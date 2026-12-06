#pragma once

// FH Vintage Comp: Kennlinie des gewählten Modus (Eingang -> Ausgang in dB, mit Gain/Auto-Gain), dazu der
// aktuelle Eingangspegel als Punkt. Punkt an der Schwelle zum Ziehen (waagrecht = Threshold), Mausrad = Ratio.
// Farben nur aus dem Alu-Theme oder der Plugin-Farbe pc.

#include "PbPlugin.h"
#include "VintageCompDsp.h"
#include <functional>

class CurveDisplay : public pb::Display,
                     public juce::SettableTooltipClient,
                     private juce::Timer
{
public:
    CurveDisplay (juce::AudioProcessorValueTreeState& state, std::function<float()> currentInputDb)
        : params (state), inputDb (std::move (currentInputDb))
    {
        startTimerHz (30);
    }

    ~CurveDisplay() override { stopTimer(); }

    void paintBackground (juce::Graphics& g, juce::Rectangle<float>, const ds::AluTheme& t, juce::Colour) override
    {
        const auto plot = plotArea();
        g.setFont (ds::alu::scaleFont());
        for (float db = 0.0f; db >= minDb; db -= 12.0f)
        {
            const float x = xFor (db), y = yFor (db);
            g.setColour (db == 0.0f ? t.gridStrong : t.grid);
            g.fillRect (juce::Rectangle<float> (plot.getX(), y, plot.getWidth(), 1.0f));
            g.fillRect (juce::Rectangle<float> (x, plot.getY(), 1.0f, plot.getHeight()));
            g.setColour (t.scale);
            const auto text = ds::alu::withRealMinus (juce::String (juce::roundToInt (db)));
            g.drawText (text, juce::Rectangle<float> (plot.getX() - 30.0f, y - 6.0f, 26.0f, 13.0f), juce::Justification::centredRight);
            g.drawText (text, juce::Rectangle<float> (x - 15.0f, plot.getBottom() + 4.0f, 30.0f, 13.0f), juce::Justification::centred);
        }

        // Diagonale 1:1 als Referenz
        juce::Path diag;
        diag.startNewSubPath (xFor (minDb), yFor (minDb));
        diag.lineTo (xFor (0.0f), yFor (0.0f));
        g.setColour (t.gridStrong);
        g.strokePath (diag, juce::PathStrokeType (1.0f));
    }

    void paintContent (juce::Graphics& g, juce::Rectangle<float>, const ds::AluTheme& t, juce::Colour pc) override
    {
        const auto plot = plotArea();
        const int mode = (int) value ("mode");
        const float thr = value ("threshold"), ratio = value ("ratio");
        const float post = value ("gain") + (value ("autoGain") > 0.5f ? VintageCompDsp::autoGainDb (mode, thr, ratio) : 0.0f);

        const auto outFor = [&] (float in) { return in - VintageCompDsp::curveDb (mode, in, thr, ratio) + post; };

        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (plot.expanded (6.0f).toNearestInt());

        juce::Path curve;
        for (int k = 0; k <= 96; ++k)
        {
            const float in = minDb + (0.0f - minDb) * (float) k / 96.0f;
            const juce::Point<float> p { xFor (in), yFor (outFor (in)) };
            if (k == 0) curve.startNewSubPath (p);
            else        curve.lineTo (p);
        }
        {
            juce::Graphics::ScopedSaveState inner (g);
            g.reduceClipRegion (plot.toNearestInt());
            ds::alu::strokeGlow (g, curve, pc, 2.0f, 2.2f);
        }

        // Schwelle: gestrichelte Senkrechte + Griff
        const float tx = xFor (thr);
        const float dash[] = { 4.0f, 4.0f };
        g.setColour (pc.withAlpha (0.6f));
        g.drawDashedLine ({ tx, plot.getY(), tx, plot.getBottom() }, dash, 2, 1.0f);
        ds::alu::drawHandle (g, { tx, juce::jlimit (plot.getY(), plot.getBottom(), yFor (outFor (thr))) }, pc, t);

        // aktueller Eingangspegel
        const float now = inputDb();
        if (now > minDb)
        {
            const float in = juce::jmin (0.0f, now);
            g.setColour (t.readout);
            g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ xFor (in), juce::jlimit (plot.getY(), plot.getBottom(), yFor (outFor (in))) }));
        }

        g.setFont (ds::alu::font (11.0f, ds::Weight::semiBold, true));
        g.setColour (pc);
        g.drawText (ds::alu::upper (pb::tr ("label.curve")) + "  " + ds::alu::withRealMinus (juce::String (thr, 1)) + " dB  "
                        + juce::String (ratio, 1) + ":1",
                    juce::Rectangle<float> (plot.getX() + 6.0f, plot.getY() + 4.0f, plot.getWidth() - 12.0f, 13.0f),
                    juce::Justification::centredLeft);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragging = std::abs (e.position.x - xFor (value ("threshold"))) < 10.0f;
        if (dragging)
            if (auto* p = params.getParameter ("threshold"))
                p->beginChangeGesture();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging)
            set ("threshold", juce::jlimit (minDb, 0.0f, dbForX (e.position.x)));
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragging)
            if (auto* p = params.getParameter ("threshold"))
                p->endChangeGesture();
        dragging = false;
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor (std::abs (e.position.x - xFor (value ("threshold"))) < 10.0f ? juce::MouseCursor::LeftRightResizeCursor
                                                                                      : juce::MouseCursor::NormalCursor);
    }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        if (auto* p = params.getParameter ("ratio"))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, p->getValue() + w.deltaY * 0.15f));
            p->endChangeGesture();
        }
    }

private:
    static constexpr float minDb = -48.0f;

    juce::Rectangle<float> plotArea() const
    {
        auto r = wellArea().reduced (12.0f);
        r.removeFromLeft (26.0f);
        r.removeFromBottom (16.0f);
        const float side = juce::jmin (r.getWidth(), r.getHeight());
        return r.withSizeKeepingCentre (side, side);
    }

    float xFor (float db) const { const auto p = plotArea(); return p.getX() + (db - minDb) / -minDb * p.getWidth(); }
    float yFor (float db) const { const auto p = plotArea(); return p.getBottom() - (db - minDb) / -minDb * p.getHeight(); }
    float dbForX (float x) const { const auto p = plotArea(); return minDb + (x - p.getX()) / p.getWidth() * -minDb; }

    float value (const char* id) const
    {
        if (auto* v = params.getRawParameterValue (id))
            return v->load();
        return 0.0f;
    }

    void set (const char* id, float v)
    {
        if (auto* p = params.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (v));
    }

    void timerCallback() override { repaint(); }

    juce::AudioProcessorValueTreeState& params;
    std::function<float()> inputDb;
    bool dragging = false;
};
