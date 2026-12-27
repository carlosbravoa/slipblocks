#pragma once
#include <SDL3/SDL.h>
#include <vector>
enum class Sfx { Pick, Drop, Exit, Unlock, Win, Lose, Tick, Tap, Count };
class Sound { // every effect is synthesized when the game starts
public:
    void open();
    void close();
    void play(Sfx s, float pitch = 1);
    bool on = true;
private:
    static constexpr int kVoices = 8;
    SDL_AudioDeviceID dev = 0;
    SDL_AudioStream* voice[kVoices] = {};
    int next = 0;
    std::vector<float> data[(int)Sfx::Count];
};
