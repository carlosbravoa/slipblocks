#include "sound.hpp"
#include <cmath>
static constexpr int kRate = 44100;

static void note(std::vector<float>& out, float at, float len, float f0, float f1, float vol, float soft = 0.25f) {
    size_t a = size_t(at * kRate), n = size_t(len * kRate);
    if (out.size() < a + n) out.resize(a + n);
    float ph = 0;
    for (size_t i = 0; i < n; i++) {
        float t = float(i) / n, f = f0 + (f1 - f0) * t;
        ph += f / kRate;
        float w = std::sin(ph * 2 * SDL_PI_F) + soft * std::sin(ph * 4 * SDL_PI_F);
        out[a + i] += w * vol * std::min(1.f, i / 90.f) * (1 - t) * (1 - t);
    }
}

void Sound::open() {
    note(data[(int)Sfx::Pick], 0, .06f, 420, 520, .16f);
    note(data[(int)Sfx::Drop], 0, .08f, 260, 170, .25f);
    note(data[(int)Sfx::Exit], 0, .16f, 440, 880, .22f); note(data[(int)Sfx::Exit], .07f, .25f, 1318, 1318, .10f);
    note(data[(int)Sfx::Unlock], 0, .12f, 660, 660, .16f); note(data[(int)Sfx::Unlock], .09f, .28f, 988, 988, .18f);
    const float win[] = {523, 659, 784, 1046};
    for (int i = 0; i < 4; i++) note(data[(int)Sfx::Win], i * .11f, .4f, win[i], win[i], .18f);
    const float lose[] = {392, 330, 262};
    for (int i = 0; i < 3; i++) note(data[(int)Sfx::Lose], i * .17f, .35f, lose[i], lose[i] * .97f, .2f);
    note(data[(int)Sfx::Tick], 0, .05f, 980, 900, .14f);
    note(data[(int)Sfx::Tap], 0, .05f, 600, 700, .14f);
    dev = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
    if (!dev) return; // the game goes on without sound
    SDL_AudioSpec spec{SDL_AUDIO_F32, 1, kRate};
    for (auto& s : voice) { s = SDL_CreateAudioStream(&spec, nullptr); if (s) SDL_BindAudioStream(dev, s); }
}
void Sound::close() {
    for (auto& s : voice) { if (s) SDL_DestroyAudioStream(s); s = nullptr; }
    if (dev) SDL_CloseAudioDevice(dev);
    dev = 0;
}
void Sound::play(Sfx s, float pitch) {
    if (!on || !dev) return;
    SDL_AudioStream* v = voice[next];
    next = (next + 1) % kVoices;
    if (!v) return;
    auto& d = data[(int)s];
    SDL_ClearAudioStream(v);
    SDL_SetAudioStreamFrequencyRatio(v, pitch);
    SDL_PutAudioStreamData(v, d.data(), int(d.size() * sizeof(float)));
    SDL_FlushAudioStream(v);
}
