// Звуковой движок oenes Drift. Не зависит от VST3, поэтому им же рендерится демо.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace drift {

constexpr double kPi = 3.14159265358979323846;

enum Param { kShape, kDetune, kWidth, kNoise, kAttack, kSustain, kRelease, kCutoff, kReso,
             kRate, kDepth, kDlyTime, kDlyFb, kDlyMix, kRevSize, kRevDamp, kRevMix,
             kFreeze, kVolume,
             kDecay, kPluck, kPluckTime, kShimmer, kOscBLevel, kOscBOct, kNumParams };

struct Info { const char* name; double def; };
constexpr Info kInfo[kNumParams] = {
    {"Shape", 0.35}, {"Detune", 0.35}, {"Width", 0.8}, {"Noise", 0.1}, {"Attack", 0.4},
    {"Sustain", 0.8}, {"Release", 0.55}, {"Cutoff", 0.6}, {"Resonance", 0.15},
    {"Drift Rate", 0.3}, {"Drift Depth", 0.4}, {"Delay Time", 0.45}, {"Delay Feedback", 0.45},
    {"Delay Mix", 0.25}, {"Reverb Size", 0.7}, {"Reverb Damp", 0.45}, {"Reverb Mix", 0.5},
    {"Freeze", 0.0}, {"Volume", 0.7}, {"Decay", 0.35}, {"Filter Env", 0.0}, {"Filter Decay", 0.3},
    {"Shimmer", 0.15}, {"Osc B Level", 0.25}, {"Osc B Octave", 0.75}};

class Engine
{
public:
    static constexpr int kVoices = 16;
    double p[kNumParams];

    Engine () { for (int i = 0; i < kNumParams; ++i) p[i] = kInfo[i].def; }

    // Выделяет память, вызывать вне аудиопотока.
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto& d : delay) d.assign (static_cast<size_t> (sr * 2.0) + 4, 0.f);
        const double ms[8] = {43.7, 53.1, 61.3, 71.9, 83.3, 97.1, 109.7, 127.9};
        for (int i = 0; i < 8; ++i) line[i].assign (static_cast<size_t> (ms[i] * 0.001 * sr) | 1, 0.f);
        reset ();
    }

    void reset ()
    {
        for (auto& v : voices) v = Voice ();
        pedalDown = false; bendTarget = 1.0; bendNow = 1.0;
        for (auto& d : delay) std::fill (d.begin (), d.end (), 0.f);
        for (int i = 0; i < 8; ++i) { std::fill (line[i].begin (), line[i].end (), 0.f); linePos[i] = 0; damp[i] = 0; }
        writePos = 0; lfo = 0;
        shift.assign (static_cast<size_t> (0.09 * sr) + 4, 0.f);
        shiftPos = 0; shiftPhase = 0; shimmerLp = 0; limit = 1.0;
        for (int i = 0; i < kNumParams; ++i) s[i] = p[i];
    }

    void noteOn (int id, int pitch, int channel, double velocity, double cents = 0)
    {
        Voice* t = &voices[0];
        for (auto& v : voices)
        {
            if (v.stage == Voice::Off) { t = &v; break; }
            // Сначала забираем затухающие голоса, затем самые старые.
            // Затем удерживаемые только педалью.
            const auto rank = [] (const Voice& x) { return x.stage == Voice::Release ? 2 : x.pedalled ? 1 : 0; };
            if (rank (v) != rank (*t) ? rank (v) > rank (*t) : v.age < t->age)
                t = &v;
        }
        const double env = t->env; // без щелчка при захвате голоса
        *t = Voice ();
        t->env = env;
        t->fenv = 1.0;
        t->phaseB = random01 ();
        t->stage = Voice::Attack;
        t->id = id; t->pitch = pitch; t->channel = channel; t->velocity = velocity;
        t->age = ++counter;
        t->inc = std::min (440.0 * std::pow (2.0, (pitch - 69 + cents / 100.0) / 12.0) / sr, 0.4);
        for (double& ph : t->phase) ph = random01 ();
    }

    void noteOff (int id, int pitch, int channel)
    {
        for (auto& v : voices)
        {
            const bool match = id != -1 ? v.id == id : (v.pitch == pitch && v.channel == channel);
            if (!match || v.stage == Voice::Off) continue;
            if (pedalDown && v.stage != Voice::Release)
                v.pedalled = true;
            else
                v.stage = Voice::Release;
        }
    }

    // Педаль сустейна: отпущенные ноты звучат, пока она нажата.
    void setPedal (bool down)
    {
        pedalDown = down;
        if (down) return;
        for (auto& v : voices)
            if (v.pedalled)
            {
                v.pedalled = false;
                if (v.stage != Voice::Off) v.stage = Voice::Release;
            }
    }

    // Pitch bend: 0..1, середина 0.5, ход 2 полутона в обе стороны.
    void setBend (double value) { bendTarget = std::pow (2.0, (value - 0.5) * 4.0 / 12.0); }

    // Возвращает пиковый уровень блока.
    float render (float* left, float* right, int count)
    {
        float peak = 0.f;
        const double smooth = 1.0 - std::exp (-1.0 / (0.03 * sr));
        const double dlySmooth = 1.0 - std::exp (-1.0 / (0.25 * sr));
        for (int n = 0; n < count; ++n)
        {
            for (int i = 0; i < kNumParams; ++i)
                s[i] += (p[i] - s[i]) * (i == kDlyTime ? dlySmooth : smooth);

            const bool control = (tick++ & 15) == 0;
            if (control) update ();
            bendNow += (bendTarget - bendNow) * bendSmooth;
            lfo += (0.01 + s[kRate] * s[kRate] * 1.5) / sr;
            if (lfo >= 1.0) lfo -= 1.0;

            double l = 0, r = 0;
            for (auto& v : voices)
            {
                if (v.stage == Voice::Off) continue;
                // Своя огибающая фильтра у каждой ноты.
                if (control || v.a1 == 0.0) tune (v);
                v.fenv -= v.fenv * filterDecay;
                if (v.stage == Voice::Attack)
                {
                    v.env += attack;
                    if (v.env >= 1.0) { v.env = 1.0; v.stage = Voice::Hold; }
                }
                else if (v.stage == Voice::Hold)
                    v.env += (s[kSustain] - v.env) * decay;
                else
                {
                    v.env -= v.env * release;
                    if (v.env < 0.0001) { v.stage = Voice::Off; v.env = 0; continue; }
                }

                double vl = 0, vr = 0;
                for (int o = 0; o < 3; ++o)
                {
                    const double inc = v.inc * ratio[o] * bendNow;
                    const double x = oscillator (v.phase[o], inc);
                    v.phase[o] += inc;
                    if (v.phase[o] >= 1.0) v.phase[o] -= 1.0;
                    vl += x * panL[o];
                    vr += x * panR[o];
                }
                const double incB = v.inc * ratioB * bendNow;
                if (incB < 0.45)
                {
                    const double b = oscillator (v.phaseB, incB) * s[kOscBLevel] * 1.3;
                    vl += b * 0.707;
                    vr += b * 0.707;
                    v.phaseB += incB;
                    if (v.phaseB >= 1.0) v.phaseB -= 1.0;
                }
                const double nz = s[kNoise] * s[kNoise] * 2.0;
                vl += (random01 () * 2.0 - 1.0) * nz;
                vr += (random01 () * 2.0 - 1.0) * nz;

                const double gain = v.env * v.velocity * 0.25;
                l += filter (v, vl, v.ic[0]) * gain;
                r += filter (v, vr, v.ic[1]) * gain;
            }

            echo (l, r);
            reverb (l, r);

            const double vol = s[kVolume] * 1.4;
            l *= vol; r *= vol;
            // Лимитер: выход не поднимается выше -1 дБ.
            const double top = std::max (std::fabs (l), std::fabs (r));
            limit += (1.0 - limit) * limitRelease;
            if (top * limit > 0.89) limit = 0.89 / top;
            left[n] = static_cast<float> (l * limit);
            right[n] = static_cast<float> (r * limit);
            peak = std::max (peak, std::max (std::fabs (left[n]), std::fabs (right[n])));
        }
        return peak;
    }

private:
    struct Voice
    {
        enum Stage { Off, Attack, Hold, Release };
        Stage stage = Off;
        int id = -1, pitch = 0, channel = 0;
        bool pedalled = false;
        uint64_t age = 0;
        double inc = 0, env = 0, velocity = 0;
        double phase[3] = {};
        double phaseB = 0, fenv = 0, a1 = 0, a2 = 0, a3 = 0;
        double ic[2][2] = {};
    };

    // Медленные величины пересчитываются раз в 16 сэмплов.
    void update ()
    {
        const double a = std::sin (2.0 * kPi * lfo);
        const double depth = s[kDepth];
        const double detune = s[kDetune] * s[kDetune] * 35.0; // в центах
        for (int o = 0; o < 3; ++o)
        {
            const double wobble = std::sin (2.0 * kPi * (lfo + o / 3.0)) * depth * 8.0;
            ratio[o] = std::pow (2.0, ((o - 1) * detune + wobble) / 1200.0);
            const double pan = 0.5 + (o - 1) * 0.5 * s[kWidth];
            panL[o] = std::cos (pan * kPi * 0.5);
            panR[o] = std::sin (pan * kPi * 0.5);
        }
        baseCutoff = 30.0 * std::pow (600.0, s[kCutoff]) * std::pow (2.0, a * depth * 1.2);
        resonance = 2.0 - 1.8 * s[kReso];
        const int octave = std::min (4, static_cast<int> (p[kOscBOct] * 4.0 + 0.5)) - 2;
        ratioB = std::pow (2.0, octave);
        filterDecay = 1.0 - std::exp (-4.6 / ((0.05 + s[kPluckTime] * s[kPluckTime] * 8.0) * sr));
        limitRelease = 1.0 - std::exp (-1.0 / (0.25 * sr));
        bendSmooth = 1.0 - std::exp (-1.0 / (0.005 * sr));

        attack = 1.0 / ((0.005 + s[kAttack] * s[kAttack] * 20.0) * sr);
        decay = 1.0 - std::exp (-4.6 / ((0.05 + s[kDecay] * s[kDecay] * 20.0) * sr));
        release = 1.0 - std::exp (-9.2 / ((0.02 + s[kRelease] * s[kRelease] * 30.0) * sr));

        const double rt60 = 0.5 * std::pow (60.0, s[kRevSize]); // 0.5..30 секунд
        frozen = p[kFreeze] > 0.5;
        for (int i = 0; i < 8; ++i)
            fb[i] = frozen ? 1.0 : std::pow (10.0, -3.0 * line[i].size () / (rt60 * sr));
        dampCoef = frozen ? 1.0 : 1.0 - s[kRevDamp] * 0.85;
    }

    double oscillator (double t, double dt) const
    {
        const double sine = std::sin (2.0 * kPi * t);
        double saw = 2.0 * t - 1.0;
        if (t < dt) { const double x = t / dt; saw -= x + x - x * x - 1.0; }
        else if (t > 1.0 - dt) { const double x = (t - 1.0) / dt; saw -= x * x + x + x + 1.0; }
        const double tri = 1.0 - 4.0 * std::fabs (t - 0.5);
        const double shape = s[kShape] * 2.0; // пила -> треугольник -> синус
        return shape < 1.0 ? saw + (tri - saw) * shape : tri + (sine - tri) * (shape - 1.0);
    }

    void tune (Voice& v) const
    {
        // Filter Env открывает фильтр максимум на 5 октав в начале ноты.
        const double cutoff = std::min (baseCutoff * std::pow (2.0, v.fenv * s[kPluck] * 5.0), sr * 0.45);
        const double g = std::tan (kPi * cutoff / sr);
        v.a1 = 1.0 / (1.0 + g * (g + resonance));
        v.a2 = g * v.a1;
        v.a3 = g * v.a2;
    }

    static double filter (const Voice& v, double in, double* ic)
    {
        const double v3 = in - ic[1];
        const double v1 = v.a1 * ic[0] + v.a2 * v3;
        const double v2 = ic[1] + v.a2 * ic[0] + v.a3 * v3;
        ic[0] = 2.0 * v1 - ic[0];
        ic[1] = 2.0 * v2 - ic[1];
        return v2;
    }

    void echo (double& l, double& r)
    {
        const size_t size = delay[0].size ();
        const double time = (0.05 + s[kDlyTime] * 1.45) * sr;
        double out[2];
        for (int c = 0; c < 2; ++c)
        {
            double pos = writePos + size - time * (c ? 1.015 : 1.0) ;
            while (pos < 0) pos += size;
            while (pos >= size) pos -= size;
            const size_t i = static_cast<size_t> (pos);
            const double f = pos - i;
            out[c] = delay[c][i] * (1.0 - f) + delay[c][(i + 1) % size] * f;
        }
        // Пинг-понг: повторы перелетают между каналами.
        delay[0][writePos] = static_cast<float> (l + out[1] * s[kDlyFb] * 0.9);
        delay[1][writePos] = static_cast<float> (r + out[0] * s[kDlyFb] * 0.9);
        writePos = (writePos + 1) % size;
        l += out[0] * s[kDlyMix];
        r += out[1] * s[kDlyMix];
    }

    // Реверберация: 8 линий задержки, смешанных матрицей Адамара.
    void reverb (double& l, double& r)
    {
        double x[8];
        for (int i = 0; i < 8; ++i)
        {
            damp[i] += (line[i][linePos[i]] - damp[i]) * dampCoef;
            x[i] = damp[i];
        }
        const double wetL = (x[0] - x[2] + x[4] - x[6]) * 0.5;
        const double wetR = (x[1] - x[3] + x[5] - x[7]) * 0.5;
        for (int step = 1; step < 8; step <<= 1)
            for (int i = 0; i < 8; ++i)
                if (!(i & step))
                {
                    const double a = x[i], b = x[i + step];
                    x[i] = a + b;
                    x[i + step] = a - b;
                }
        // Октава берётся от входного сигнала, без обратной связи.
        const double shimmer = frozen ? 0.0 : octaveUp ((l + r) * 0.5);
        const double in = frozen ? 0.0 : 0.35;
        for (int i = 0; i < 8; ++i)
        {
            line[i][linePos[i]] = static_cast<float> (((i & 1 ? r : l) + shimmer) * in + x[i] * 0.35355339059327373 * fb[i]);
            if (++linePos[i] >= line[i].size ()) linePos[i] = 0;
        }
        const double mix = s[kRevMix];
        const double dry = 1.0 - mix * 0.6;
        l = l * dry + wetL * mix;
        r = r * dry + wetR * mix;
    }

    // Сдвиг на октаву вверх: два читающих указателя с перекрёстным затуханием.
    double octaveUp (double in)
    {
        const size_t size = shift.size ();
        shift[shiftPos] = static_cast<float> (in);
        const double window = size - 3.0;
        shiftPhase += 1.0 / window;
        if (shiftPhase >= 1.0) shiftPhase -= 1.0;
        double out = 0;
        for (int k = 0; k < 2; ++k)
        {
            const double ph = std::fmod (shiftPhase + k * 0.5, 1.0);
            double pos = shiftPos + size - (1.0 - ph) * window - 1.0;
            while (pos >= size) pos -= size;
            const size_t i = static_cast<size_t> (pos);
            const double f = pos - i;
            const double w = std::sin (kPi * ph);
            out += (shift[i] * (1.0 - f) + shift[(i + 1) % size] * f) * w * w;
        }
        shiftPos = (shiftPos + 1) % size;
        shimmerLp += (out - shimmerLp) * 0.4;
        return shimmerLp * s[kShimmer] * 1.2;
    }

    double random01 ()
    {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        return rng / 4294967296.0;
    }

    Voice voices[kVoices];
    std::vector<float> delay[2], line[8];
    size_t writePos = 0, linePos[8] = {};
    double damp[8] = {}, fb[8] = {}, s[kNumParams] = {};
    double sr = 44100, lfo = 0, dampCoef = 1;
    double ratio[3] = {1, 1, 1}, panL[3] = {}, panR[3] = {};
    double baseCutoff = 1000, resonance = 2, ratioB = 2, filterDecay = 0, attack = 0, decay = 0, release = 0;
    double shiftPhase = 0, shimmerLp = 0, limit = 1, limitRelease = 0;
    double bendTarget = 1, bendNow = 1, bendSmooth = 1;
    bool pedalDown = false;
    std::vector<float> shift;
    size_t shiftPos = 0;
    uint32_t rng = 0x1234567;
    uint32_t tick = 0;
    uint64_t counter = 0;
    bool frozen = false;
};

} // namespace drift
