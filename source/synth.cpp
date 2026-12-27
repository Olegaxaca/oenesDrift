// oenes Drift: эмбиентный синтезатор (VST3).
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "base/source/fstreamer.h"

#include "dsp.h"
#include "userpresets.h"
#ifdef DRIFT_HAS_UI
#include "editor.h"
#endif

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {

using namespace drift;

// Педаль и pitch bend приходят от хоста как скрытые параметры; в пресеты они не входят.
constexpr ParamID kPedalId = 1000, kBendId = 1001;

class Drift : public SingleComponentEffect, public IMidiMapping
{
public:
    static FUnknown* createInstance (void*) { return static_cast<IAudioProcessor*> (new Drift); }

    tresult PLUGIN_API initialize (FUnknown* context) SMTG_OVERRIDE
    {
        tresult result = SingleComponentEffect::initialize (context);
        if (result != kResultOk)
            return result;

        addEventInput (STR16 ("MIDI In"), 16);
        addAudioOutput (STR16 ("Stereo Out"), SpeakerArr::kStereo);

        for (ParamID id = 0; id < kNumParams; ++id)
        {
            String128 name {};
            for (int i = 0; kInfo[id].name[i]; ++i)
                name[i] = static_cast<TChar> (kInfo[id].name[i]);
            parameters.addParameter (name, nullptr, id == kFreeze ? 1 : id == kOscBOct ? 4 : 0, kInfo[id].def,
                                     ParameterInfo::kCanAutomate, id);
        }
        parameters.addParameter (STR16 ("Sustain Pedal"), nullptr, 1, 0.0, ParameterInfo::kIsHidden, kPedalId);
        parameters.addParameter (STR16 ("Pitch Bend"), nullptr, 0, 0.5, ParameterInfo::kIsHidden, kBendId);
        return kResultOk;
    }

    tresult PLUGIN_API getMidiControllerAssignment (int32 busIndex, int16 /*channel*/,
                                                    CtrlNumber controller, ParamID& id) SMTG_OVERRIDE
    {
        if (busIndex != 0)
            return kResultFalse;
        if (controller == kCtrlSustainOnOff)
            id = kPedalId;
        else if (controller == kPitchBend)
            id = kBendId;
        else
            return kResultFalse;
        return kResultTrue;
    }

    OBJ_METHODS (Drift, SingleComponentEffect)
    DEFINE_INTERFACES
        DEF_INTERFACE (IMidiMapping)
    END_DEFINE_INTERFACES (SingleComponentEffect)
    REFCOUNT_METHODS (SingleComponentEffect)

    tresult PLUGIN_API setBusArrangements (SpeakerArrangement* inputs, int32 numIns,
                                           SpeakerArrangement* outputs, int32 numOuts) SMTG_OVERRIDE
    {
        if (numIns == 0 && numOuts == 1 && outputs[0] == SpeakerArr::kStereo)
            return SingleComponentEffect::setBusArrangements (inputs, numIns, outputs, numOuts);
        return kResultFalse;
    }

    tresult PLUGIN_API canProcessSampleSize (int32 size) SMTG_OVERRIDE
    {
        return size == kSample32 ? kResultTrue : kResultFalse;
    }

    tresult PLUGIN_API setActive (TBool state) SMTG_OVERRIDE
    {
        if (state)
        {
            engine.prepare (processSetup.sampleRate);
            pedal = pending = false;
        }
        return SingleComponentEffect::setActive (state);
    }

#ifdef DRIFT_HAS_UI
    IPlugView* PLUGIN_API createView (FIDString name) SMTG_OVERRIDE
    {
        if (name && FIDStringsEqual (name, ViewType::kEditor))
            return new DriftEditor (this, preset);
        return nullptr;
    }
#endif

    uint32 PLUGIN_API getTailSamples () SMTG_OVERRIDE { return kInfiniteTail; }

    tresult PLUGIN_API process (ProcessData& data) SMTG_OVERRIDE
    {
        readParameters (data.inputParameterChanges);
        if (data.numOutputs == 0 || data.numSamples <= 0)
        {
            applyController (data.inputParameterChanges, kPedalId, 0x7fffffff);
            applyController (data.inputParameterChanges, kBendId, 0x7fffffff);
            return kResultOk;
        }

        float* left = data.outputs[0].channelBuffers32[0];
        float* right = data.outputs[0].channelBuffers32[1];

        // Ноты, педаль и bend применяются точно на своём сэмпле внутри блока.
        IEventList* events = data.inputEvents;
        const int32 eventCount = events ? events->getEventCount () : 0;
        int32 eventIndex = 0, pos = 0;
        float peak = 0.f;
        while (pos < data.numSamples)
        {
            int32 end = data.numSamples;
            // Педаль раньше нот того же сэмпла.
            end = std::min (end, applyController (data.inputParameterChanges, kPedalId, pos));
            end = std::min (end, applyController (data.inputParameterChanges, kBendId, pos));
            while (eventIndex < eventCount)
            {
                Vst::Event e {};
                if (events->getEvent (eventIndex, e) != kResultOk) { ++eventIndex; continue; }
                if (e.sampleOffset > pos) { end = std::min (e.sampleOffset, end); break; }
                handleEvent (e);
                ++eventIndex;
            }
            peak = std::max (peak, engine.render (left + pos, right + pos, end - pos));
            pos = end;
        }
        data.outputs[0].silenceFlags = peak > 1e-6f ? 0 : 3;
        return kResultOk;
    }

    tresult PLUGIN_API setState (IBStream* state) SMTG_OVERRIDE
    {
        if (!state)
            return kResultFalse;
        IBStreamer s (state, kLittleEndian);
        double loaded[kNumParams];
        for (double& v : loaded)
            if (!s.readDouble (v))
                return kResultFalse;
        for (ParamID id = 0; id < kNumParams; ++id)
        {
            engine.p[id] = loaded[id];
            setParamNormalized (id, loaded[id]);
        }
        int32 saved = 0;
        if (s.readInt32 (saved) && saved >= 0 && saved < static_cast<int32> (presets ().size ()))
        {
            preset = presets ()[saved].name;
            // Имя своего пресета (в проектах до его появления этого поля нет).
            int32 length = 0;
            if (s.readInt32 (length) && length > 0 && length <= 1024)
            {
                std::string name (static_cast<size_t> (length), '\0');
                if (s.readRaw (&name[0], length) == length)
                    preset = name;
            }
        }
        return kResultOk;
    }

    tresult PLUGIN_API getState (IBStream* state) SMTG_OVERRIDE
    {
        if (!state)
            return kResultFalse;
        IBStreamer s (state, kLittleEndian);
        for (double v : engine.p)
            s.writeDouble (v);
        s.writeInt32 (std::max (0, factoryIndex (preset)));
        s.writeInt32 (static_cast<int32> (preset.size ()));
        s.writeRaw (preset.data (), static_cast<int32> (preset.size ()));
        return kResultOk;
    }

private:
    // Применяет точки до pos включительно и возвращает позицию следующей.
    int32 applyController (IParameterChanges* changes, ParamID wanted, int32 pos)
    {
        int32 next = 0x7fffffff;
        if (!changes)
            return next;
        for (int32 i = 0; i < changes->getParameterCount (); ++i)
        {
            IParamValueQueue* q = changes->getParameterData (i);
            if (!q || q->getParameterId () != wanted)
                continue;
            for (int32 n = 0; n < q->getPointCount (); ++n)
            {
                int32 offset = 0;
                ParamValue value = 0;
                if (q->getPoint (n, offset, value) != kResultOk)
                    continue;
                if (offset > pos)
                {
                    next = std::min (next, offset);
                    break;
                }
                // Повторное применение пройденных точек безопасно: последняя побеждает.
                if (wanted == kBendId)
                    engine.setBend (value);
                else
                    pending = value >= 0.5;
            }
        }
        if (wanted == kPedalId && pending != pedal)
        {
            pedal = pending;
            engine.setPedal (pedal);
        }
        return next;
    }

    void readParameters (IParameterChanges* changes)
    {
        if (!changes)
            return;
        for (int32 i = 0; i < changes->getParameterCount (); ++i)
        {
            IParamValueQueue* q = changes->getParameterData (i);
            if (!q || q->getPointCount () <= 0)
                continue;
            int32 offset;
            ParamValue value;
            const ParamID id = q->getParameterId ();
            if (id < kNumParams && q->getPoint (q->getPointCount () - 1, offset, value) == kResultOk)
                engine.p[id] = value;
        }
    }

    void handleEvent (const Vst::Event& e)
    {
        if (e.type == Vst::Event::kNoteOnEvent && e.noteOn.velocity > 0.f)
            engine.noteOn (e.noteOn.noteId, e.noteOn.pitch, e.noteOn.channel, e.noteOn.velocity, e.noteOn.tuning);
        else if (e.type == Vst::Event::kNoteOffEvent)
            engine.noteOff (e.noteOff.noteId, e.noteOff.pitch, e.noteOff.channel);
        else if (e.type == Vst::Event::kNoteOnEvent)
            engine.noteOff (e.noteOn.noteId, e.noteOn.pitch, e.noteOn.channel);
    }

    Engine engine;
    bool pedal = false, pending = false;
    std::string preset = "Dusk Field";
};

} // namespace

BEGIN_FACTORY_DEF ("oenes", "", "")
    DEF_CLASS2 (INLINE_UID (0x3D9F21B7, 0x5C0E4A8B, 0x91D4E6F2, 0x08A7C35D),
                PClassInfo::kManyInstances, kVstAudioEffectClass, "oenes Drift", 0,
                PlugType::kInstrumentSynth, "0.1.1", kVstVersionString, Drift::createInstance)
END_FACTORY
