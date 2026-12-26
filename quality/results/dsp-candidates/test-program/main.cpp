// cand NAME in.f32 in2.f32 out.f32 key=value ...   (interleaved stereo float, at the rate that the module needs)
#include <chrono>
#include <fstream>
#include <iostream>
#include <map>
#include <new>
#include <string>
#include <vector>
#include "audioeffectx.h"
#include "beads/dsp/processor.h"
#include "beads/dsp/synth.h"
#include "warps/dsp/modulator.h"
#include "DSP/ReverbController.h"
#include "Programs.h"
static uint32_t gRandom = 0x21;
extern "C" uint32_t* octet_random_state() { return &gRandom; }
AudioEffect* create_ToTape8(audioMasterCallback); AudioEffect* create_Dubly3(audioMasterCallback);
AudioEffect* create_Mackity(audioMasterCallback); AudioEffect* create_Galactic(audioMasterCallback);
AudioEffect* create_Verbity2(audioMasterCallback);
using Buf = std::vector<float>;
Buf read(const std::string& n) { Buf b; std::ifstream f(n, std::ios::binary); if (!f) return b; f.seekg(0, std::ios::end);
  b.resize(size_t(f.tellg()) / 4); f.seekg(0); f.read(reinterpret_cast<char*>(b.data()), std::streamsize(b.size() * 4)); return b; }
std::map<std::string, float> P;
float g(const char* k, float d) { auto i = P.find(k); return i == P.end() ? d : i->second; }
template <class T> T* zeroed() { return new (calloc(1, sizeof(T))) T; }
int main(int argc, char** argv) {
  std::string name = argv[1]; Buf in = read(argv[2]), in2 = read(argv[3]); 
  for (int i = 5; i < argc; ++i) { std::string a = argv[i]; auto e = a.find('='); P[a.substr(0, e)] = std::stof(a.substr(e + 1)); }
  size_t n = in.size() / 2; Buf out(in.size(), 0.f); double rate = 48000; srand(1);
  auto t0 = std::chrono::steady_clock::now(); size_t mem = 0;
  if (name == "beads" || name == "beadsynth") {
    using namespace beads;
    static uint8_t b1[512 * 1024], b2[256 * 1024]; static uint16_t rb[32768]; uint8_t* bufs[3] = {b1, b1 + 256 * 1024, b2};
    Parameters p; auto rp = [](RandomizedParameter& r, float b, float a) { r.base = b; r.attenuverter = a; r.cv = 0; r.has_cv = false; };
    rp(p.time, g("time", .1f), g("timernd", 0)); rp(p.size, g("size", .7f), g("sizernd", 0));
    rp(p.shape, g("shape", .5f), g("shapernd", 0)); rp(p.pitch, g("pitch", 0), g("pitchrnd", 0)); p.monophonic_mode = false;
    Processor::MixParameters m; m.feedback = g("feedback", 0); m.dry_wet = g("mix", .5f); m.reverb_amount = g("reverb", 0); m.output_gate = false;
    ModulatedParameter d; d.base = g("density", .7f); if (g("delay", 0) > 0) d.base = .5f - log2f(g("maxdelay", 4) / g("delay", 1)) / 18.f; if (g("rate", 0) > 0) d.base = 1.f + log2f(g("rate", 1) / 65.4f) / 16.f; if (g("rate", 0) < 0) d.base = -log2f(-g("rate", 1) / 130.8f) / 16.f; d.cv = 0;
    const size_t B = 12; double clock = g("clock", 0), next = 0;
    double fa = g("freezefrom", 1e9f), fb = g("freezeto", 1e9f);
    if (name == "beads") {
      auto* pr = zeroed<Processor>(); pr->Init(bufs, rb); auto media = Processor::Media(int(g("media", 3))); pr->Configure(media, false);
      rate = pr->sample_rate(); mem = sizeof(Processor) + sizeof b1 + sizeof b2 + sizeof rb;
      for (size_t i = 0; i + B <= n; i += B) { FloatFrame x[B], y[B]; bool fz[B]; stmlib::GateFlags gf[B];
        for (size_t j = 0; j < B; ++j) { x[j].l = in[2 * (i + j)]; x[j].r = in[2 * (i + j) + 1]; double t = double(i + j) / rate; fz[j] = t >= fa && t < fb;
          gf[j] = stmlib::GATE_FLAG_LOW; if (clock > 0) { double ph = t - (next - clock);
            if (t >= next) { next += clock; gf[j] = stmlib::GateFlags(stmlib::GATE_FLAG_RISING | stmlib::GATE_FLAG_HIGH); } else if (ph < clock * .5) gf[j] = stmlib::GATE_FLAG_HIGH; } }
        pr->Process(SEED_BUTTON_STATE_LOCKED, clock > 0 ? gf : nullptr, fz, d, p, m, x, y, B);
        for (size_t j = 0; j < B; ++j) { out[2 * (i + j)] = y[j].l; out[2 * (i + j) + 1] = y[j].r; } }
    } else { // notes come as in2: triplets time, end, pitch relative to C4... one synth for each note
      mem = sizeof(Synth) + sizeof rb;
      for (size_t k = 0; k + 3 < in2.size(); k += 4) { auto* sy = zeroed<Synth>(); memset(rb, 0, sizeof rb); sy->Init(rb); rp(p.pitch, in2[k + 2], g("pitchrnd", 0));
        for (size_t i = 0; i + B <= n; i += B) { FloatFrame y[B]; bool fz[B] = {}; double t = double(i) / rate; p.time.base = g("time", .1f) + g("scan", 0) * float(t) / 20.f;
          if (t < in2[k] || t > in2[k + 1] + 1.5) continue; double e = std::min({1.0, (t - in2[k]) / g("attack", .8f), std::max(0.0, (in2[k + 1] + 1.5 - t) / 1.5)});
          sy->Render(SEED_BUTTON_STATE_LOCKED, nullptr, fz, Synth::Resolution(int(g("res", 3))), d, p, m, y, B);
          for (size_t j = 0; j < B; ++j) { out[2 * (i + j)] += y[j].l * float(e) * in2[k + 3]; out[2 * (i + j) + 1] += y[j].r * float(e) * in2[k + 3]; } } free(sy); }
    }
  } else if (name == "warps") { // in = modulator (input 2), in2 = carrier (input 1), 96 kHz, one module for each side
    rate = 96000; mem = 2 * sizeof(warps::Modulator);
    for (int c = 0; c < 2; ++c) { auto* w = zeroed<warps::Modulator>(); w->Init(96000.f); w->set_easter_egg(g("shift", 0) > 0);
      auto* q = w->mutable_parameters(); q->carrier_shape = int(g("carrier", 0)); q->channel_drive[0] = g("drive0", .6f); q->channel_drive[1] = g("drive1", .6f);
      q->modulation_algorithm = g("algo", .2f); q->modulation_parameter = g("timbre", .5f); q->note = g("note", 48) + (c ? g("spread", 0) : 0);
      q->frequency_shift_pot = c ? g("shiftR", .5f) : g("shiftL", .5f); q->frequency_shift_cv = 0; q->phase_shift = 0;
      const size_t B = 60; auto s16 = [](float v) { return short(std::max(-32767.f, std::min(32767.f, v * 32768.f))); };
      for (size_t i = 0; i + B <= n; i += B) { warps::ShortFrame x[B], y[B];
        if (g("sweep", 0) != 0) q->modulation_parameter = g("timbre", .5f) + g("sweep", 0) * .5f * (1 - cosf(6.2831853f * float(i) / 96000.f / g("period", 7.87f)));
        for (size_t j = 0; j < B; ++j) { size_t a = 2 * (i + j) + size_t(c); x[j].r = s16(in[a]); x[j].l = a < in2.size() ? s16(in2[a]) : 0; }
        w->Process(x, y, B); for (size_t j = 0; j < B; ++j) out[2 * (i + j) + size_t(c)] = float(y[j].l) / 32768.f; } free(w); }
  } else if (name == "cloudseed") {
    using namespace Cloudseed; initPrograms(); auto* r = new ReverbController(48000); mem = sizeof(ReverbController);
    for (int i = 0; i < Parameter::COUNT; ++i) r->SetParameter(i, double(g(("p" + std::to_string(i)).c_str(), ProgramDarkPlate[i])));
    r->SetSamplerate(48000); r->ClearBuffers();
    if (g("print", 0) > 0) for (int i = 0; i < Parameter::COUNT; ++i) { char b[64]; FormatParameter(float(r->GetAllParameters()[i]), 32, i, b); std::cerr << i << " " << ParameterLabel[i] << ": " << b << "\n"; }
    for (size_t i = 0; i < n; i += size_t(g("block", 128))) { size_t B = std::min<size_t>(size_t(g("block", 128)), n - i); float l[128], q[128], ol[128], oq[128];
      for (size_t j = 0; j < B; ++j) { l[j] = in[2 * (i + j)]; q[j] = in[2 * (i + j) + 1]; } r->Process(l, q, ol, oq, int(B));
      for (size_t j = 0; j < B; ++j) { out[2 * (i + j)] = ol[j]; out[2 * (i + j) + 1] = oq[j]; } }
  } else { std::map<std::string, AudioEffect* (*)(audioMasterCallback)> F = {{"totape", create_ToTape8}, {"dubly", create_Dubly3}, {"mackity", create_Mackity}, {"galactic", create_Galactic}, {"verbity", create_Verbity2}};
    AudioEffect* e = F.at(name)(nullptr); for (int i = 0; i < 9; ++i) { std::string k(1, char('A' + i)); if (P.count(k)) e->setParameter(i, P[k]); }
    for (size_t i = 0; i < n; i += size_t(g("block", 128))) { size_t B = std::min<size_t>(size_t(g("block", 128)), n - i); float l[128], q[128], ol[128], oq[128]; float* I[2] = {l, q}; float* O[2] = {ol, oq};
      for (size_t j = 0; j < B; ++j) { l[j] = in[2 * (i + j)]; q[j] = in[2 * (i + j) + 1]; } e->processReplacing(I, O, int(B));
      for (size_t j = 0; j < B; ++j) { out[2 * (i + j)] = ol[j]; out[2 * (i + j) + 1] = oq[j]; } } }
  double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  std::ofstream f(argv[4], std::ios::binary); f.write(reinterpret_cast<char*>(out.data()), std::streamsize(out.size() * 4));
  std::cout << rate << " " << 100 * sec / (double(n) / rate) << " " << mem / 1024 << "\n"; }
