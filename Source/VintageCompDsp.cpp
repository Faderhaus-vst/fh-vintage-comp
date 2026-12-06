#include "VintageCompDsp.h"

namespace
{
    constexpr float smoothSeconds = 0.05f;
    constexpr double peakWindowMs = 10.0;     // gleitendes Maximum: ruhig ab 100 Hz, darunter glättet Attack
    constexpr float modeFadeSeconds = 0.02f;
}

//==============================================================================
float VintageCompDsp::curveDb (int mode, float levelDb, float thresholdDb, float ratio) noexcept
{
    switch (mode)
    {
        case tube:
        {
            // Vari-Mu-artig: Einstieg 4 dB unter der Schwelle, Ratio wächst mit dem Pegel und erreicht erst
            // weit darüber den eingestellten Wert (Asymptote = Ratio, um 8 dB nach oben verschoben).
            const float slope = 1.0f - 1.0f / juce::jmax (1.0f, ratio);
            const float x = levelDb - thresholdDb + 4.0f;
            return x <= 0.0f ? 0.0f : slope * x * x / (x + 12.0f);
        }
        case punch: return dyn::compressDb (levelDb, thresholdDb, ratio, 2.0f);
        case glue:  return dyn::compressDb (levelDb, thresholdDb, ratio, 6.0f);
        case opto:
        default:    return dyn::compressDb (levelDb, thresholdDb, ratio, 12.0f);
    }
}

float VintageCompDsp::autoGainDb (int mode, float thresholdDb, float ratio) noexcept
{
    return 0.5f * curveDb (mode, 0.0f, thresholdDb, ratio);
}

float VintageCompDsp::saturate (int mode, float x, float driveAmount) noexcept
{
    if (driveAmount <= 0.0f)
        return x;

    // Vorverstärkung bis +6 dB, danach wieder zurück: Steigung 1 bei kleinen Pegeln, Spitzen werden rund.
    const float d = juce::jmin (1.0f, driveAmount);
    const float g = std::pow (10.0f, 6.0f * d / 20.0f);
    float w = juce::jmin (1.0f, 2.0f * d);
    const float u = g * x;
    float f = u;

    switch (mode)
    {
        case tube:
        {
            // Röhre: verschobener Arbeitspunkt -> asymmetrisch, vor allem 2. Oberton
            constexpr float b = 0.35f;
            const float tb = std::tanh (b);
            f = (std::tanh (u + b) - tb) / (1.0f - tb * tb);
            break;
        }
        case punch:
        {
            // härter: kubische Kurve mit 1,8-facher Vorverstärkung, ab da flach (kräftig ungerade Obertöne)
            const float v = juce::jlimit (-1.5f, 1.5f, 1.8f * u);
            f = (v - (4.0f / 27.0f) * v * v * v) / 1.8f;
            break;
        }
        case glue:
            // am sanftesten: weiche Kurve, nur halb beigemischt
            f = std::tanh (u);
            w *= 0.5f;
            break;
        case opto:
        default:
        {
            // weich, mit etwas geraden Obertönen, zu drei Vierteln beigemischt
            const float t = std::tanh (u);
            f = t + 0.12f * t * t;
            w *= 0.75f;
            break;
        }
    }

    return x + w * (f / g - x);
}

//==============================================================================
void VintageCompDsp::prepare (double newSampleRate, int, int numChannels)
{
    sampleRate = newSampleRate;
    channels = juce::jlimit (1, 2, numChannels);
    peakHold.prepare ((int) std::lround (peakWindowMs * 0.001 * sampleRate));
    for (auto* v : { &threshold, &ratio, &drive, &gain, &mix, &hpAmount })
        v->reset (sampleRate, smoothSeconds);
    hpHz = -1.0f;
    reset();
}

void VintageCompDsp::reset()
{
    for (auto& b : hp)
        b.z1 = b.z2 = 0.0f;
    dcIn = {};
    dcOut = {};
    rmsState = 0.0f;
    peakHold.reset();
    grDb = 0.0f;
    optoMemory = 0.0f;
    modeFade = 1.0f;
    first = true;
}

void VintageCompDsp::setHighpass (float hz)
{
    if (std::abs (hz - hpHz) < 0.01f)
        return;
    hpHz = hz;
    const double w0 = juce::MathConstants<double>::twoPi * juce::jlimit (10.0, sampleRate * 0.45, (double) hz) / sampleRate;
    const double cw = std::cos (w0), alpha = std::sin (w0) / (2.0 * 0.7071067811865476);
    const double a0 = 1.0 + alpha;
    for (auto& b : hp)
    {
        b.b0 = (float) ((1.0 + cw) * 0.5 / a0);
        b.b1 = (float) (-(1.0 + cw) / a0);
        b.b2 = b.b0;
        b.a1 = (float) (-2.0 * cw / a0);
        b.a2 = (float) ((1.0 - alpha) / a0);
    }
}

void VintageCompDsp::process (juce::AudioBuffer<float>& buffer, const Settings& s)
{
    const int n = buffer.getNumSamples();
    const int numCh = juce::jmin (channels, buffer.getNumChannels());
    if (n == 0 || numCh == 0)
        return;

    const int mode = juce::jlimit (0, numModes - 1, s.mode);
    const float targets[] = { s.thresholdDb, juce::jmax (1.0f, s.ratio), juce::jlimit (0.0f, 1.0f, s.drive),
                              s.gainDb + (s.autoGain ? autoGainDb (mode, s.thresholdDb, s.ratio) : 0.0f),
                              juce::jlimit (0.0f, 1.0f, s.mix), s.scHpOn ? 1.0f : 0.0f };
    juce::SmoothedValue<float>* values[] = { &threshold, &ratio, &drive, &gain, &mix, &hpAmount };
    for (int k = 0; k < (int) std::size (values); ++k)
    {
        if (first)
            values[k]->setCurrentAndTargetValue (targets[k]);
        values[k]->setTargetValue (targets[k]);
    }
    if (first)
        currentMode = previousMode = mode;
    else if (mode != currentMode)
    {
        previousMode = currentMode;
        currentMode = mode;
        modeFade = 0.0f;
    }
    first = false;

    setHighpass (s.scHpHz);

    // Zeiten je Block (Opto: Release zwischen kurz und lang je nach Vorgeschichte)
    const float attackMs = juce::jmax (mode == opto ? 2.0f : 0.05f, s.attackMs * attackScale (mode));
    const float releaseMs = juce::jmax (1.0f, s.releaseMs * releaseScale (mode));
    const float aCoef = dyn::coefficient (attackMs, sampleRate);
    const float rCoef = dyn::coefficient (releaseMs, sampleRate);
    const float rFast = dyn::coefficient (releaseMs * 0.5, sampleRate);
    const float rSlow = dyn::coefficient (releaseMs * 3.0, sampleRate);
    const float memUp = dyn::coefficient (1500.0, sampleRate), memDown = dyn::coefficient (3000.0, sampleRate);
    const float rmsCoef = dyn::coefficient (mode == opto ? 10.0 : 5.0, sampleRate);
    const float dcCoef = 1.0f - (float) (juce::MathConstants<double>::twoPi * 10.0 / sampleRate);
    const float fadeStep = 1.0f / (modeFadeSeconds * (float) sampleRate);
    const bool rmsMode = mode == opto || mode == glue;

    float inMax = 0.0f, outMax = 0.0f, grMax = 0.0f;
    float* data[2] = { buffer.getWritePointer (0), buffer.getWritePointer (numCh > 1 ? 1 : 0) };

    for (int i = 0; i < n; ++i)
    {
        const float t = threshold.getNextValue();
        const float ra = ratio.getNextValue();
        const float dr = drive.getNextValue();
        const float gn = gain.getNextValue();
        const float mx = mix.getNextValue();
        const float ha = hpAmount.getNextValue();

        // 1: Erkennung (gekoppelt)
        float pk = 0.0f, sq = 0.0f;
        for (int c = 0; c < numCh; ++c)
        {
            const float x = data[c][i];
            inMax = juce::jmax (inMax, std::abs (x));
            const float f = hp[(size_t) c].process (x);
            const float d = x + ha * (f - x);
            pk = juce::jmax (pk, std::abs (d));
            sq += d * d;
        }
        sq /= (float) numCh;
        rmsState = sq + rmsCoef * (rmsState - sq);
        const float held = peakHold.push (pk);
        const float level = rmsMode ? std::sqrt (2.0f * juce::jmax (0.0f, rmsState)) : held;

        // 2: Kennlinie und Zeiten
        const float target = curveDb (mode, dyn::toDb (level), t, ra);
        if (target > grDb)
            grDb = target + aCoef * (grDb - target);
        else
        {
            const float rc = mode == opto ? rFast + optoMemory * (rSlow - rFast) : rCoef;
            grDb = target + rc * (grDb - target);
        }
        const float memTarget = juce::jlimit (0.0f, 1.0f, grDb / 6.0f);
        optoMemory = memTarget + (memTarget > optoMemory ? memUp : memDown) * (optoMemory - memTarget);
        grMax = juce::jmax (grMax, grDb);

        // 3: Absenkung, Färbung, Gain, Mix
        const float g = dyn::fromDb (-grDb);
        const float post = dyn::fromDb (gn);
        if (modeFade < 1.0f)
            modeFade = juce::jmin (1.0f, modeFade + fadeStep);

        for (int c = 0; c < numCh; ++c)
        {
            const float x = data[c][i];
            const float v = x * g;
            float sat = saturate (currentMode, v, dr);
            if (modeFade < 1.0f)
                sat = saturate (previousMode, v, dr) + modeFade * (sat - saturate (previousMode, v, dr));

            // Gleichanteil der Färbung entfernen (asymmetrische Kurven)
            const float diff = sat - v;
            dcOut[(size_t) c] = diff - dcIn[(size_t) c] + dcCoef * dcOut[(size_t) c];
            dcIn[(size_t) c] = diff;
            const float wet = (v + dcOut[(size_t) c]) * post;

            const float y = x + mx * (wet - x);
            data[c][i] = y;
            outMax = juce::jmax (outMax, std::abs (y));
        }
    }

    dyn::Meter::raise (meter.input, inMax);
    dyn::Meter::raise (meter.output, outMax);
    dyn::Meter::raise (meter.reduction, grMax);
}
