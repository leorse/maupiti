// Lecture des voix : OGG Vorbis (voix des personnages, tools/tts/generate_characters.py) ou WAV.
#pragma once

#include <SDL.h>

#include <filesystem>

#include "face.hpp"

namespace maupiti {

class Audio {
public:
    Audio();
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    bool ok() const { return dev_ != 0; }
    // Joue un fichier .ogg ou .wav (interrompt la réplique en cours). Si le fichier demandé n'existe pas,
    // essaie le même nom avec l'autre extension. Renvoie false si aucun n'est lisible.
    bool play(const std::filesystem::path& file);
    bool play(const std::vector<int16_t>& samples);      // son mono, à rate() échantillons par seconde
    int rate() const { return spec_.freq; }
    void stop();
    bool playing() const;
    double position() const;            // millisecondes de la réplique déjà entendues
    const VoiceShape& shape() const { return shape_; }   // sons et silences de la réplique en cours

private:
    SDL_AudioDeviceID dev_ = 0;
    SDL_AudioSpec spec_{};
    Uint32 length_ = 0;                 // octets de la réplique en cours
    VoiceShape shape_;
};

}  // namespace maupiti
