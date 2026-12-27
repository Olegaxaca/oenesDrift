// Окно плагина oenes Drift: один VSTGUI-вид, который сам рисует всё содержимое.
#pragma once
#include "userpresets.h"
#include "public.sdk/source/vst/vstguieditor.h"

#include <cstdio>
#include <memory>

namespace drift {

using namespace VSTGUI;
using Steinberg::Vst::EditController;

constexpr int kWindowW = 960, kWindowH = 640;

const CColor kBack (20, 26, 36), kPanel (30, 38, 51), kWavePanel (25, 32, 44), kCap (41, 52, 74),
    kTrack (50, 61, 82), kAccent (143, 200, 245), kText (238, 243, 250), kDim (170, 184, 204),
    kWaveFar (58, 74, 102), kWaveMid (95, 124, 163);

class DriftView : public CView
{
public:
    DriftView (const CRect& size, EditController* controller, std::string& preset)
    : CView (size), controller (controller), preset (preset)
    {
        layout ();
        fontSmall = makeOwned<CFontDesc> ("Arial", 11);
        fontMedium = makeOwned<CFontDesc> ("Arial", 14);
        fontLarge = makeOwned<CFontDesc> ("Arial", 24);
        // Волны плывут, а ручки следуют за автоматизацией.
        timer = makeOwned<CVSTGUITimer> (
            [this] (CVSTGUITimer*) {
                if (value (kFreeze) < 0.5)
                    phase = std::fmod (phase + 0.6, 456.0);
                invalid ();
            },
            33);
    }

    ~DriftView () override
    {
        *alive = false;
        timer->stop ();
        finishDrag ();
    }

    void draw (CDrawContext* c) override
    {
        c->setDrawMode (kAntiAliasing);
        box (c, getViewSize (), 0, kBack);

        text (c, "oenes drift", CRect (24, 20, 224, 64), fontLarge, kText, kLeftText);
        box (c, CRect (336, 20, 624, 64), 22, kPanel);
        text (c, "<", CRect (336, 20, 380, 64), fontLarge, kText);
        text (c, preset.c_str (), CRect (380, 20, 580, 64), fontMedium, kText);
        text (c, ">", CRect (580, 20, 624, 64), fontLarge, kText);

        drawSaveButton (c);

        text (c, "Volume", CRect (724, 32, 774, 52), fontSmall, kDim, kLeftText);
        const CCoord vx = 780 + 156 * value (kVolume);
        box (c, CRect (780, 40, 936, 44), 2, kTrack);
        box (c, CRect (780, 40, vx, 44), 2, kAccent);
        dot (c, CPoint (vx, 42), 6, kAccent);

        drawWaves (c);

        const bool frozen = value (kFreeze) >= 0.5;
        const CRect f = freezeRect ();
        box (c, f, 22, frozen ? kAccent : kBack);
        if (auto path = owned (c->createRoundRectGraphicsPath (f, 22)))
        {
            c->setFrameColor (kAccent);
            c->setLineWidth (1);
            c->drawGraphicsPath (path, CDrawContext::kPathStroked);
        }
        text (c, "Freeze", f, fontMedium, frozen ? kBack : kAccent);

        for (const auto& b : blocks)
        {
            box (c, b.rect, 14, kPanel);
            CRect title (b.rect.left + 14, b.rect.top + 10, b.rect.right, b.rect.top + 28);
            text (c, b.title, title, fontMedium, kText, kLeftText);
        }
        for (const auto& k : knobs)
            drawKnob (c, k);
        setDirty (false);
    }

    void onMouseDownEvent (MouseDownEvent& event) override
    {
        if (!event.buttonState.isLeft ())
            return;
        event.consumed = true;
        const CPoint p = event.mousePosition;
        if (CRect (336, 20, 380, 64).pointInside (p))
            step (-1);
        else if (CRect (580, 20, 624, 64).pointInside (p))
            step (1);
        else if (saveRect ().pointInside (p))
            save ();
        else if (freezeRect ().pointInside (p))
            setOnce (kFreeze, value (kFreeze) >= 0.5 ? 0.0 : 1.0);
        else
        {
            const int id = hit (p);
            if (id < 0)
                return;
            if (event.clickCount == 2)
            {
                double values[kNumParams];
                readPreset (preset, values);
                setOnce (id, id == kVolume ? kInfo[id].def : values[id]);
                return;
            }
            dragged = id;
            last = p;
            dragValue = value (id);
            controller->beginEdit (id);
        }
        invalid ();
    }

    void onMouseMoveEvent (MouseMoveEvent& event) override
    {
        if (dragged < 0)
            return;
        const CPoint p = event.mousePosition;
        // Вверх или вправо увеличивает, Shift для точной настройки.
        const double speed = event.modifiers.has (ModifierKey::Shift) ? 1000.0 : 200.0;
        const double range = dragged == kVolume ? 156.0 : speed;
        dragValue = std::min (1.0, std::max (0.0, dragValue + (p.x - last.x - (p.y - last.y)) / range));
        last = p;
        change (dragged, snap (dragged, dragValue));
        event.consumed = true;
        invalid ();
    }

    void onMouseUpEvent (MouseUpEvent& event) override
    {
        finishDrag ();
        event.consumed = true;
        invalid ();
    }

    void onMouseCancelEvent (MouseCancelEvent& event) override
    {
        finishDrag ();
        event.consumed = true;
    }

    void onMouseWheelEvent (MouseWheelEvent& event) override
    {
        const int id = hit (event.mousePosition);
        if (id < 0 || dragged >= 0)
            return;
        const double step = id == kOscBOct ? 0.25 : 0.02;
        const double dir = event.deltaY > 0 ? 1.0 : event.deltaY < 0 ? -1.0 : 0.0;
        setOnce (id, std::min (1.0, std::max (0.0, value (id) + dir * step)));
        event.consumed = true;
        invalid ();
    }

private:
    struct Knob { int id; const char* name; CPoint centre; };
    struct Block { const char* title; CRect rect; };

    void layout ()
    {
        block ("Source", CRect (24, 216, 405, 440), 3,
               {{kShape, "Shape"}, {kDetune, "Detune"}, {kWidth, "Width"},
                {kNoise, "Noise"}, {kOscBLevel, "Osc B"}, {kOscBOct, "Octave"}});
        block ("Tone", CRect (417, 216, 670, 440), 2,
               {{kCutoff, "Cutoff"}, {kReso, "Reso"}, {kPluck, "Env"}, {kPluckTime, "Env decay"}});
        block ("Envelope", CRect (682, 216, 936, 440), 2,
               {{kAttack, "Attack"}, {kDecay, "Decay"}, {kSustain, "Sustain"}, {kRelease, "Release"}});
        block ("Drift", CRect (24, 452, 221, 584), 2, {{kRate, "Rate"}, {kDepth, "Depth"}});
        block ("Echo", CRect (233, 452, 529, 584), 3,
               {{kDlyTime, "Time"}, {kDlyFb, "Feedback"}, {kDlyMix, "Mix"}});
        block ("Space", CRect (541, 452, 936, 584), 4,
               {{kRevSize, "Size"}, {kRevDamp, "Damp"}, {kRevMix, "Mix"}, {kShimmer, "Shimmer"}});
    }

    void block (const char* title, CRect r, int columns, std::initializer_list<std::pair<int, const char*>> items)
    {
        blocks.push_back ({title, r});
        const double cell = (r.getWidth () - 20) / columns;
        int i = 0;
        for (const auto& item : items)
        {
            const CPoint centre (r.left + 10 + cell * (i % columns + 0.5), r.top + 64 + 84 * (i / columns));
            knobs.push_back ({item.first, item.second, centre});
            ++i;
        }
    }

    static CRect freezeRect () { return CRect (838, 148, 924, 192); }

    int hit (const CPoint& p) const
    {
        if (CRect (774, 28, 944, 56).pointInside (p))
            return kVolume;
        for (const auto& k : knobs)
            if (std::fabs (p.x - k.centre.x) <= 30 && p.y >= k.centre.y - 28 && p.y <= k.centre.y + 44)
                return k.id;
        return -1;
    }

    double value (int id) const { return controller->getParamNormalized (id); }
    static double snap (int id, double v) { return id == kOscBOct ? std::floor (v * 4.0 + 0.5) / 4.0 : v; }

    void change (int id, double v)
    {
        controller->setParamNormalized (id, v);
        controller->performEdit (id, v);
    }

    void setOnce (int id, double v)
    {
        controller->beginEdit (id);
        change (id, snap (id, v));
        controller->endEdit (id);
        invalid ();
    }

    // Стрелки: следующий или предыдущий пресет по кругу.
    void step (int direction)
    {
        const auto names = allPresetNames ();
        const int count = static_cast<int> (names.size ());
        const auto found = std::find (names.begin (), names.end (), preset);
        const int current = found == names.end () ? 0 : static_cast<int> (found - names.begin ());
        load (names[(current + direction + count) % count]);
    }

    void load (const std::string& name)
    {
        double values[kNumParams];
        if (!readPreset (name, values))
            return;
        preset = name;
        // Громкость пресеты не трогают, Freeze выключается.
        for (int id = 0; id < kNumParams; ++id)
            if (id != kVolume)
                setOnce (id, values[id]);
    }

    // Открывает системное окно "Сохранить как" в папке своих пресетов.
    void save ()
    {
        makePresetFolder ();
        auto selector = CNewFileSelector::create (getFrame (), CNewFileSelector::kSelectSaveFile);
        if (!selector)
            return;
        const CFileExtension type ("oenes Drift preset", "drift");
        selector->setTitle ("Save preset");
        selector->setInitialDirectory (presetFolder ().c_str ());
        selector->setDefaultSaveName (factoryIndex (preset) >= 0 ? "My Preset" : preset.c_str ());
        selector->addFileExtension (type);
        selector->setDefaultExtension (type);
        // Окно плагина могут закрыть, пока открыт диалог.
        const std::shared_ptr<bool> stillAlive = alive;
        selector->run ([this, stillAlive] (CNewFileSelector* result) {
            if (*stillAlive && result->getNumSelectedFiles () > 0)
                if (const char* path = result->getSelectedFile (0))
                    store (path);
        });
        selector->forget ();
    }

    void store (std::string path)
    {
        std::string name = presetNameFromPath (path);
        if (name.empty ())
            return;
        // Имя заводского пресета занимать нельзя.
        if (factoryIndex (name) >= 0)
            name += " 2";
        double values[kNumParams];
        for (int id = 0; id < kNumParams; ++id)
            values[id] = value (id);
        // Файл всегда попадает в папку пресетов, иначе его не будет в списке.
        const bool saved = makePresetFolder () && writePreset (presetFolder () + "/" + name + kPresetExt, values);
        const size_t slash = path.find_last_of ("/\\");
        if (slash != std::string::npos && presetNameFromPath (path) == name)
        {
            const std::string ext = kPresetExt;
            if (path.size () < ext.size () || path.compare (path.size () - ext.size (), ext.size (), ext) != 0)
                path += ext;
            writePreset (path, values);
        }
        if (saved)
            preset = name;
        invalid ();
    }

    static CRect saveRect () { return CRect (636, 20, 680, 64); }

    // Значок: стрелка вниз в лоток.
    void drawSaveButton (CDrawContext* c)
    {
        box (c, saveRect (), 22, kPanel);
        c->setFrameColor (kAccent);
        c->setLineWidth (2);
        c->drawLine (CPoint (658, 31), CPoint (658, 46));
        c->drawLine (CPoint (652, 40), CPoint (658, 46));
        c->drawLine (CPoint (664, 40), CPoint (658, 46));
        c->drawLine (CPoint (649, 47), CPoint (649, 52));
        c->drawLine (CPoint (649, 52), CPoint (667, 52));
        c->drawLine (CPoint (667, 52), CPoint (667, 47));
    }

    void finishDrag ()
    {
        if (dragged >= 0)
            controller->endEdit (dragged);
        dragged = -1;
    }

    static void box (CDrawContext* c, const CRect& r, double radius, const CColor& color)
    {
        c->setFillColor (color);
        if (radius > 0)
            if (auto path = owned (c->createRoundRectGraphicsPath (r, radius)))
            {
                c->drawGraphicsPath (path, CDrawContext::kPathFilled);
                return;
            }
        c->drawRect (r, kDrawFilled);
    }

    static void dot (CDrawContext* c, const CPoint& p, double r, const CColor& color)
    {
        c->setFillColor (color);
        c->drawEllipse (CRect (p.x - r, p.y - r, p.x + r, p.y + r), kDrawFilled);
    }

    static void text (CDrawContext* c, const char* s, const CRect& r, CFontRef font, const CColor& color,
                      CHoriTxtAlign align = kCenterText)
    {
        c->setFont (font);
        c->setFontColor (color);
        c->drawString (s, r, align, true);
    }

    static void arc (CDrawContext* c, const CPoint& p, double from, double to, const CColor& color)
    {
        if (auto path = owned (c->createGraphicsPath ()))
        {
            path->addArc (CRect (p.x - 22, p.y - 22, p.x + 22, p.y + 22), from, to, true);
            c->setFrameColor (color);
            c->setLineWidth (3);
            c->drawGraphicsPath (path, CDrawContext::kPathStroked);
        }
    }

    void drawKnob (CDrawContext* c, const Knob& k)
    {
        const double v = value (k.id);
        arc (c, k.centre, 135, 405, kTrack);
        if (v > 0.005)
            arc (c, k.centre, 135, 135 + 270 * v, kAccent);
        dot (c, k.centre, 15, kCap);
        const double angle = (135 + 270 * v) * kPi / 180.0;
        c->setFrameColor (kText);
        c->setLineWidth (2);
        c->drawLine (k.centre, CPoint (k.centre.x + 13 * std::cos (angle), k.centre.y + 13 * std::sin (angle)));

        // Пока ручку тянут, вместо названия показано значение.
        char label[16];
        if (dragged != k.id)
            std::snprintf (label, sizeof (label), "%s", k.name);
        else if (k.id == kOscBOct)
            std::snprintf (label, sizeof (label), "%+d oct", static_cast<int> (std::floor (v * 4.0 + 0.5)) - 2);
        else
            std::snprintf (label, sizeof (label), "%d%%", static_cast<int> (v * 100.0 + 0.5));
        const CRect r (k.centre.x - 34, k.centre.y + 28, k.centre.x + 34, k.centre.y + 44);
        text (c, label, r, fontSmall, dragged == k.id ? kText : kDim);
    }

    void drawWaves (CDrawContext* c)
    {
        const CRect panel (24, 76, 936, 204);
        box (c, panel, 14, kWavePanel);
        ConcatClip clip (*c, panel);
        const struct { double y, a; CColor color; double width; } lines[] = {
            {34, 10, kWaveFar, 1}, {50, 16, kWaveMid, 1}, {66, 22, kAccent, 1.5},
            {82, 14, kWaveMid, 1}, {96, 8, kWaveFar, 1}};
        for (const auto& line : lines)
        {
            auto path = owned (c->createGraphicsPath ());
            if (!path)
                return;
            const double y = panel.top + line.y;
            double x = panel.left - phase;
            path->beginSubpath (CPoint (x, y));
            for (int i = 0; i < 6; ++i, x += 228)
            {
                const double a = i % 2 ? line.a : -line.a;
                path->addBezierCurve (CPoint (x + 76, y + a), CPoint (x + 152, y + a), CPoint (x + 228, y));
            }
            c->setFrameColor (line.color);
            c->setLineWidth (line.width);
            c->drawGraphicsPath (path, CDrawContext::kPathStroked);
        }
    }

    EditController* controller;
    std::string& preset;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    std::vector<Knob> knobs;
    std::vector<Block> blocks;
    SharedPointer<CFontDesc> fontSmall, fontMedium, fontLarge;
    SharedPointer<CVSTGUITimer> timer;
    CPoint last;
    double phase = 0, dragValue = 0;
    int dragged = -1;
};

class DriftEditor : public Steinberg::Vst::VSTGUIEditor
{
public:
    DriftEditor (EditController* controller, std::string& preset) : VSTGUIEditor (controller), preset (preset)
    {
        Steinberg::ViewRect size (0, 0, kWindowW, kWindowH);
        setRect (size);
    }

    bool PLUGIN_API open (void* parent, const PlatformType& platformType) override
    {
        const CRect size (0, 0, kWindowW, kWindowH);
        frame = new CFrame (size, this);
        frame->addView (new DriftView (size, getController (), preset));
        if (!frame->open (parent, platformType))
        {
            frame->forget ();
            frame = nullptr;
            return false;
        }
        return true;
    }

    void PLUGIN_API close () override
    {
        if (frame)
        {
            frame->forget ();
            frame = nullptr;
        }
    }

private:
    std::string& preset;
};

} // namespace drift
