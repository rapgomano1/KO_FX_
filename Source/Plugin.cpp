#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
using namespace juce;

enum { S0, LEN = 8, FADE, PITCH, MIX, OUT, BYP, DRVON, DRV, BITON, BITS, FLTON, CUT, CHOON, CHO,
       PHAON, PHA, DLYON, DLYT, DLYF, REVON, REV, CMPON, CMP, GATON, GAT, WIDON, WID, NUM };
struct Spec { const char* id; const char* name; int type; float lo, hi, def; }; // 0 float, 1 bool, 2 step, 3 length
static const Spec specs[NUM] = {
 {"s0","Step 1",2,0,2,0},{"s1","Step 2",2,0,2,0},{"s2","Step 3",2,0,2,0},{"s3","Step 4",2,0,2,0},
 {"s4","Step 5",2,0,2,0},{"s5","Step 6",2,0,2,0},{"s6","Step 7",2,0,2,0},{"s7","Step 8",2,0,2,0},
 {"len","Length",3,0,3,2},{"fade","Fade ms",0,0,50,5},{"pitch","Pitch st",0,-12,12,0},{"mix","Mix",0,0,1,1},
 {"out","Output dB",0,-60,6,0},{"byp","Bypass",1,0,1,0},
 {"drvOn","Distortion",1,0,1,0},{"drv","Drive",0,1,20,4},{"bitOn","Bit Crusher",1,0,1,0},{"bits","Bits",0,3,16,8},
 {"fltOn","Filter",1,0,1,0},{"cut","Cutoff Hz",0,80,18000,4000},{"choOn","Chorus",1,0,1,0},{"cho","Depth",0,0,1,.4f},
 {"phaOn","Phaser",1,0,1,0},{"pha","Depth",0,0,1,.5f},{"dlyOn","Delay",1,0,1,0},{"dlyT","Time ms",0,20,1500,375},
 {"dlyF","Feedback",0,0,.9f,.35f},{"revOn","Reverb",1,0,1,0},{"rev","Amount",0,0,1,.35f},
 {"cmpOn","Compressor",1,0,1,0},{"cmp","Threshold",0,-40,0,-18},{"gatOn","Gate",1,0,1,0},{"gat","Threshold",0,-80,0,-45},
 {"widOn","Width",1,0,1,0},{"wid","Amount",0,0,2,1.4f}};

static AudioProcessorValueTreeState::ParameterLayout layout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    for (auto& s : specs)
    {
        ParameterID id { s.id, 1 };
        if (s.type == 1)      l.add (std::make_unique<AudioParameterBool> (id, s.name, false));
        else if (s.type == 2) l.add (std::make_unique<AudioParameterChoice> (id, s.name, StringArray { "Live", "Forward", "Reverse" }, 0));
        else if (s.type == 3) l.add (std::make_unique<AudioParameterChoice> (id, s.name, StringArray { "1/4 Bar", "1/2 Bar", "1 Bar", "2 Bars" }, 2));
        else                  l.add (std::make_unique<AudioParameterFloat> (id, s.name, s.lo, s.hi, s.def));
    }
    return l;
}

class KoFx : public AudioProcessor
{
public:
    UndoManager undo;
    AudioProcessorValueTreeState state;
    KoFx() : AudioProcessor (BusesProperties().withInput ("In", AudioChannelSet::stereo()).withOutput ("Out", AudioChannelSet::stereo())),
             state (*this, &undo, "KOFX", layout())
    {
        for (int i = 0; i < NUM; ++i) p[i] = state.getRawParameterValue (specs[i].id);
    }
    float get (int i) const { return p[i]->load(); }
    void set (int i, float v)
    {
        auto* q = state.getParameter (specs[i].id);
        q->beginChangeGesture(); q->setValueNotifyingHost (q->convertTo0to1 (v)); q->endChangeGesture();
    }
    void generate (Random& r) { for (int i = 0; i < 8; ++i) set (S0 + i, (float) r.nextInt (3)); }
    void preset (int64 seed) // same seed, same preset
    {
        Random r (seed * 7919 + 17);
        undo.beginNewTransaction();
        generate (r);
        for (int i = DRVON; i < NUM; ++i)
            set (i, specs[i].type == 1 ? (r.nextFloat() < .25f ? 1.f : 0.f)
                                       : specs[i].lo + r.nextFloat() * (specs[i].hi - specs[i].lo));
    }

    void prepareToPlay (double rate, int block) override
    {
        sr = rate;
        for (auto& b : cyc) { b.setSize (2, (int) (sr * 12.1)); b.clear(); }
        shift.setSize (2, (int) (sr * .05) + 2); shift.clear();
        dry.setSize (2, block);
        dsp::ProcessSpec s { sr, (uint32) block, 2 };
        cho.prepare (s); pha.prepare (s); rev.prepare (s); cmp.prepare (s); gate.prepare (s); flt.prepare (s);
        dly.setMaximumDelayInSamples ((int) (sr * 1.6)); dly.prepare (s);
        mixS.reset (sr, .02); gainS.reset (sr, .02); timeS.reset (sr, .1);
        last = -1; filled = false; wi = 0; sw = 0; phase = 0;
    }
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        return l.getMainInputChannelSet() == AudioChannelSet::stereo() && l.getMainOutputChannelSet() == AudioChannelSet::stereo();
    }

    void processBlock (AudioBuffer<float>& buf, MidiBuffer&) override
    {
        ScopedNoDenormals nd;
        const int n = buf.getNumSamples();
        dry.setSize (2, n, false, false, true);
        for (int c = 0; c < 2; ++c) dry.copyFrom (c, 0, buf, c, 0, n);

        double bpm = 120, ppq = freePpq; bool playing = false;
        if (auto* head = getPlayHead())
            if (auto pos = head->getPosition())
            {
                bpm = jmax (40.0, pos->getBpm().orFallback (120.0));
                playing = pos->getIsPlaying();
                if (playing) ppq = pos->getPpqPosition().orFallback (freePpq);
            }
        const double step = bpm / (60.0 * sr);
        freePpq = ppq + n * step;

        const double beats = double (1 << (int) get (LEN)); // 1, 2, 4, 8 beats
        const int len = jmin (cyc[0].getNumSamples(), (int) (beats / step)), seg = len / 8;
        const float fade = jmax (1.f, get (FADE) * .001f * (float) sr);
        const float ratio = std::pow (2.f, get (PITCH) / 12.f);
        const int win = shift.getNumSamples() - 2;

        for (int i = 0; i < n; ++i)
        {
            double x = std::fmod (ppq + i * step, beats); if (x < 0) x += beats;
            const int at = jmin (len - 1, (int) (x / beats * len));
            if (last >= 0 && at < last) { wi = 1 - wi; filled = true; }
            last = at;
            const int k = jmin (7, at / seg), o = at - k * seg, mode = (int) get (S0 + k);
            const float env = jlimit (0.f, 1.f, jmin ((float) o, (float) (seg - 1 - o)) / fade);

            for (int c = 0; c < 2; ++c)
            {
                const float in = buf.getSample (c, i);
                cyc[wi].setSample (c, at, in);
                float y = in;
                if (mode != 0 && filled && o < seg)
                    y = env * cyc[1 - wi].getSample (c, k * seg + (mode == 1 ? o : seg - 1 - o));
                shift.setSample (c, sw, y);
                if (std::abs (ratio - 1.f) > .001f)
                {
                    float z = 0;
                    for (int h = 0; h < 2; ++h)
                    {
                        const float ph = std::fmod (phase + .5f * h, 1.f);
                        float rd = (float) sw - ph * win; if (rd < 0) rd += shift.getNumSamples();
                        const int a = (int) rd, b = (a + 1) % shift.getNumSamples();
                        const float g = std::sin (MathConstants<float>::pi * ph);
                        z += g * g * jmap (rd - a, shift.getSample (c, a), shift.getSample (c, b));
                    }
                    y = z;
                }
                if (get (DRVON) > .5f) y = std::tanh (y * get (DRV)) / std::tanh (get (DRV));
                if (get (BITON) > .5f) { const float q = std::pow (2.f, std::round (get (BITS)) - 1); y = std::round (y * q) / q; }
                buf.setSample (c, i, y);
            }
            sw = (sw + 1) % shift.getNumSamples();
            phase += (1.f - ratio) / win; phase -= std::floor (phase);
        }

        dsp::AudioBlock<float> blk (buf);
        dsp::ProcessContextReplacing<float> ctx (blk);
        if (get (GATON) > .5f) { gate.setThreshold (get (GAT)); gate.setRatio (8); gate.process (ctx); }
        if (get (FLTON) > .5f) { flt.setCutoffFrequency (get (CUT)); flt.process (ctx); }
        if (get (CMPON) > .5f) { cmp.setThreshold (get (CMP)); cmp.setRatio (4); cmp.process (ctx); }
        if (get (CHOON) > .5f) { cho.setRate (.8f); cho.setDepth (get (CHO)); cho.setMix (.5f); cho.process (ctx); }
        if (get (PHAON) > .5f) { pha.setRate (.4f); pha.setDepth (get (PHA)); pha.setMix (.5f); pha.process (ctx); }

        timeS.setTargetValue (get (DLYT) * .001f * (float) sr);
        for (int i = 0; i < n; ++i)
        {
            const float t = timeS.getNextValue();
            for (int c = 0; c < 2; ++c)
            {
                const float in = buf.getSample (c, i), echo = dly.popSample (c, t);
                const bool on = get (DLYON) > .5f;
                dly.pushSample (c, on ? in + echo * get (DLYF) : 0.f);
                if (on) buf.setSample (c, i, in + .5f * echo);
            }
        }
        if (get (REVON) > .5f)
        {
            dsp::Reverb::Parameters r;
            r.roomSize = .4f + .55f * get (REV); r.wetLevel = get (REV) * .5f; r.dryLevel = 1.f - get (REV) * .4f;
            rev.setParameters (r); rev.process (ctx);
        }

        const bool byp = get (BYP) > .5f;
        mixS.setTargetValue (byp ? 0.f : get (MIX));
        gainS.setTargetValue (byp ? 1.f : Decibels::decibelsToGain (get (OUT), -60.f));
        for (int i = 0; i < n; ++i)
        {
            float l = buf.getSample (0, i), r = buf.getSample (1, i);
            if (get (WIDON) > .5f)
            {
                const float m = .5f * (l + r), s = .5f * (l - r) * get (WID);
                l = m + s; r = m - s;
            }
            const float m = mixS.getNextValue(), g = gainS.getNextValue();
            buf.setSample (0, i, g * (m * l + (1 - m) * dry.getSample (0, i)));
            buf.setSample (1, i, g * (m * r + (1 - m) * dry.getSample (1, i)));
        }
    }

    AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const String getName() const override { return "KO FX"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 8; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override { return {}; }
    void changeProgramName (int, const String&) override {}
    void getStateInformation (MemoryBlock& d) override { if (auto x = state.copyState().createXml()) copyXmlToBinary (*x, d); }
    void setStateInformation (const void* d, int size) override
    {
        if (auto x = getXmlFromBinary (d, size))
            if (x->hasTagName ("KOFX")) state.replaceState (ValueTree::fromXml (*x));
    }
private:
    std::atomic<float>* p[NUM] {};
    double sr = 44100, freePpq = 0;
    int last = -1, wi = 0, sw = 0; bool filled = false; float phase = 0;
    AudioBuffer<float> cyc[2], shift, dry;
    dsp::Chorus<float> cho; dsp::Phaser<float> pha; dsp::Reverb rev; dsp::Compressor<float> cmp;
    dsp::NoiseGate<float> gate; dsp::StateVariableTPTFilter<float> flt;
    dsp::DelayLine<float> dly;
    SmoothedValue<float> mixS, gainS, timeS;
};

struct Knob : Component
{
    Slider s { Slider::RotaryHorizontalVerticalDrag, Slider::TextBoxBelow };
    Label l;
    std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> a;
    Knob (KoFx& fx, int i)
    {
        l.setText (specs[i].name, dontSendNotification); l.setJustificationType (Justification::centred);
        addAndMakeVisible (s); addAndMakeVisible (l);
        a = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (fx.state, specs[i].id, s);
        s.setNumDecimalPlacesToDisplay (2);
    }
    void resized() override { auto r = getLocalBounds(); l.setBounds (r.removeFromBottom (18)); s.setBounds (r); }
};

struct FxPanel : Component
{
    OwnedArray<ToggleButton> on; OwnedArray<AudioProcessorValueTreeState::ButtonAttachment> att;
    OwnedArray<Knob> knobs; Array<int> owner;
    FxPanel (KoFx& fx)
    {
        for (int i = DRVON; i < NUM; ++i)
            if (specs[i].type == 1)
            {
                auto* b = on.add (new ToggleButton (specs[i].name)); addAndMakeVisible (b);
                att.add (new AudioProcessorValueTreeState::ButtonAttachment (fx.state, specs[i].id, *b));
            }
            else { addAndMakeVisible (knobs.add (new Knob (fx, i))); owner.add (on.size() - 1); }
        setSize (900, 360);
    }
    void paint (Graphics& g) override { g.fillAll (Colour (0xff111419)); }
    void resized() override
    {
        for (int e = 0; e < on.size(); ++e)
        {
            Rectangle<int> cell ((e % 5) * 180, (e / 5) * 180, 180, 180);
            cell.reduce (8, 8);
            on[e]->setBounds (cell.removeFromTop (28));
            const int count = (int) std::count (owner.begin(), owner.end(), e);
            for (int k = 0; k < knobs.size(); ++k)
                if (owner[k] == e) knobs[k]->setBounds (cell.removeFromLeft (164 / count));
        }
    }
};

struct FxWindow : DocumentWindow
{
    FxWindow() : DocumentWindow ("KO FX - Efectos", Colour (0xff111419), DocumentWindow::closeButton)
    { setUsingNativeTitleBar (true); setAlwaysOnTop (true); }
    void closeButtonPressed() override { setVisible (false); }
};

class Editor : public AudioProcessorEditor, private Timer
{
    KoFx& fx;
    LookAndFeel_V4 look;
    Component body;
    Label title;
    TextButton gen { "GENERATE" }, undoB { "UNDO" }, redoB { "REDO" }, fxB { "FX" }, save { "GUARDAR" }, load { "CARGAR" };
    ToggleButton byp { "BYPASS" };
    ComboBox len, presets;
    TextButton steps[2][8];
    Knob fade, pitch, mix, out;
    std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment> bypA;
    std::unique_ptr<AudioProcessorValueTreeState::ComboBoxAttachment> lenA;
    std::unique_ptr<FileChooser> chooser;
    FxWindow window;
public:
    Editor (KoFx& f) : AudioProcessorEditor (f), fx (f), fade (f, FADE), pitch (f, PITCH), mix (f, MIX), out (f, OUT)
    {
        const Colour blue (0xff2f8fd0), dark (0xff1a1e25);
        look.setColour (TextButton::buttonColourId, dark);
        look.setColour (TextButton::buttonOnColourId, blue);
        look.setColour (Slider::rotarySliderFillColourId, blue);
        look.setColour (Slider::thumbColourId, Colour (0xffb8c0c8));
        look.setColour (ToggleButton::tickColourId, blue);
        look.setColour (ComboBox::backgroundColourId, dark);
        setLookAndFeel (&look);
        addAndMakeVisible (body);
        for (Component* c : std::initializer_list<Component*> { &title, &gen, &undoB, &redoB, &fxB, &save, &load, &byp, &len, &presets, &fade, &pitch, &mix, &out })
            body.addAndMakeVisible (c);
        title.setText ("KO FX", dontSendNotification);
        title.setFont (Font (FontOptions (34.f, Font::bold)));
        title.setColour (Label::textColourId, blue);
        len.addItemList ({ "1/4 Bar", "1/2 Bar", "1 Bar", "2 Bars" }, 1);
        lenA = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (fx.state, "len", len);
        bypA = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (fx.state, "byp", byp);
        for (int i = 1; i <= 500; ++i) presets.addItem ("Preset " + String (i).paddedLeft ('0', 3), i);
        presets.setTextWhenNothingSelected ("Presets");
        presets.onChange = [this] { fx.preset (presets.getSelectedId()); };
        for (int m = 0; m < 2; ++m)
            for (int i = 0; i < 8; ++i)
            {
                auto& b = steps[m][i];
                b.setButtonText ((m == 0 ? "> " : "< ") + String (i + 1));
                body.addAndMakeVisible (b);
                b.onClick = [this, m, i] { fx.set (S0 + i, (int) fx.get (S0 + i) == m + 1 ? 0.f : (float) (m + 1)); };
            }
        gen.onClick = [this] { fx.undo.beginNewTransaction(); fx.generate (Random::getSystemRandom()); };
        undoB.onClick = [this] { fx.undo.undo(); };
        redoB.onClick = [this] { fx.undo.redo(); };
        auto* panel = new FxPanel (fx); panel->setLookAndFeel (&look);
        window.setContentOwned (panel, true);
        fxB.onClick = [this] { window.centreAroundComponent (this, window.getWidth(), window.getHeight()); window.setVisible (true); window.toFront (true); };
        save.onClick = [this] { pick (true); };
        load.onClick = [this] { pick (false); };

        body.setBounds (0, 0, 900, 500);
        title.setBounds (16, 10, 140, 44); presets.setBounds (170, 16, 180, 32); gen.setBounds (360, 16, 110, 32);
        undoB.setBounds (478, 16, 62, 32); redoB.setBounds (544, 16, 62, 32); save.setBounds (614, 16, 84, 32);
        load.setBounds (702, 16, 80, 32); byp.setBounds (794, 16, 96, 32);
        fxB.setBounds (16, 70, 130, 34); len.setBounds (385, 70, 130, 34);
        for (int m = 0; m < 2; ++m)
            for (int i = 0; i < 8; ++i) steps[m][i].setBounds (170 + i * 89, 122 + m * 118, 82, 108);
        fade.setBounds (30, 150, 110, 130); pitch.setBounds (170, 370, 130, 115);
        mix.setBounds (385, 360, 130, 130); out.setBounds (600, 370, 130, 115);
        setResizable (true, true); setResizeLimits (720, 400, 1800, 1000);
        getConstrainer()->setFixedAspectRatio (1.8);
        setSize (900, 500);
        startTimerHz (20);
    }
    ~Editor() override { window.getContentComponent()->setLookAndFeel (nullptr); setLookAndFeel (nullptr); }
    void paint (Graphics& g) override { g.fillAll (Colour (0xff101216)); }
    void resized() override { body.setTransform (AffineTransform::scale (getWidth() / 900.f)); }
private:
    void timerCallback() override
    {
        for (int m = 0; m < 2; ++m)
            for (int i = 0; i < 8; ++i)
                steps[m][i].setToggleState ((int) fx.get (S0 + i) == m + 1, dontSendNotification);
        if (! Component::isMouseButtonDownAnywhere()) fx.undo.beginNewTransaction();
    }
    void pick (bool saving)
    {
        chooser = std::make_unique<FileChooser> ("Preset KO FX", File::getSpecialLocation (File::userDocumentsDirectory), "*.kofx");
        const int flags = saving ? FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting
                                 : FileBrowserComponent::openMode;
        chooser->launchAsync (flags | FileBrowserComponent::canSelectFiles, [this, saving] (const FileChooser& c)
        {
            auto file = c.getResult();
            if (file == File()) return;
            if (saving) { if (auto x = fx.state.copyState().createXml()) x->writeTo (file.withFileExtension ("kofx")); }
            else if (auto x = XmlDocument::parse (file))
                if (x->hasTagName ("KOFX")) fx.state.replaceState (ValueTree::fromXml (*x));
        });
    }
};

AudioProcessorEditor* KoFx::createEditor() { return new Editor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new KoFx(); }
