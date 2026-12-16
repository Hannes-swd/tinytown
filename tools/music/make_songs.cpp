// Erzeugt die Hintergrundmusik von TinyTown mit der MusicEngine (C:\Users\hanne\Cpp\MusicEngine).
//
//   make_songs.exe <wav-ordner> <song-ordner>
//
// Je Stück: feste Stimmung + fester Seed (immer gleiches Ergebnis), dann
//   <wav-ordner>/<datei>.wav   (wird danach mit ffmpeg zu assets/music/<datei>.mp3)
//   <song-ordner>/<datei>.mesong (zum Ansehen/Bearbeiten im MusicEngine-Editor)
// Die Liste steht unten in kSongs; Titel und Jahreszeit landen in assets/music/playlist.txt.

#include "audio/AudioEngine.h"
#include "generator/Generator.h"
#include "instruments/InstrumentRegistry.h"
#include "io/SongIO.h"
#include "theory/Theory.h"

#include <cstdio>
#include <string>

namespace {

enum class Mood { Calm, Fairy, Fireside, Waltz, WinterEve, Mist, Cafe, Lofi };

struct SongDef {
    const char* file;
    const char* title;
    const char* seasons; // für playlist.txt: winter, spring, summer, autumn (Komma-Liste)
    Mood mood;
    uint32_t seed;
    double seconds;
};

// Ruhige, gemütliche Städtebau- und Wintermusik
const SongDef kSongs[] = {
    {"erster_schnee", "Erster Schnee", "winter,autumn", Mood::Calm, 4101, 170},
    {"glockengasse", "Glockengasse", "winter", Mood::Fairy, 4207, 160},
    {"kaminabend", "Kaminabend", "winter,autumn", Mood::Fireside, 4311, 180},
    {"eislauf_walzer", "Eislauf-Walzer", "winter", Mood::Waltz, 4423, 165},
    {"winterabend", "Winterabend", "winter", Mood::WinterEve, 4519, 170},
    {"nebel_am_fluss", "Nebel am Fluss", "winter,autumn,spring", Mood::Mist, 4631, 180},
    {"cafe_am_platz", "Café am Platz", "winter,spring,summer,autumn", Mood::Cafe, 4733, 160},
    {"schneeflocken", "Schneeflocken", "winter,spring,summer,autumn", Mood::Lofi, 4847, 175},
};

void basics(GeneratorSettings& s) {
    s.quality = 7;
    s.humanize = 0.3f;
    s.surprises = 0.3f;     // Hintergrundmusik: wenig Überraschungen
    s.generalPause = false; // keine Stille mitten im Stück
    s.allowKeyChange = false;
    s.dynamicRange = 0.4f;
}

void apply(GeneratorSettings& s, Mood m) {
    basics(s);
    auto inst = [&](const char* mel, const char* chords, const char* bass) {
        s.melodyInstrument = mel;
        s.chordInstrument = chords;
        s.bassInstrument = bass;
    };
    switch (m) {
    case Mood::Calm: // wie "Ruhig": Pentatonik, Flöte und Gitarre, ohne Schlagzeug
        s.scale = int(ScaleType::MajorPentatonic); s.bpm = 76; s.melodyDensity = 0.3f; s.syncopation = 0.1f;
        s.energy = 0.25f; s.creativity = 0.25f; s.accompaniment = AccompStyle::Arpeggio; s.withDrums = false;
        s.leaps = 0.3f; s.ambitus = 0.4f; s.harmonicRhythm = 1; s.jazzChords = 0.1f; s.colorChords = 0.1f;
        inst("Flöte", "Gitarre", "Kontrabass");
        break;
    case Mood::Fairy: // wie "Märchen": Celesta, Harfe, Pizzicato
        s.scale = int(ScaleType::Lydian); s.bpm = 92; s.melodyDensity = 0.45f; s.syncopation = 0.15f;
        s.energy = 0.35f; s.creativity = 0.4f; s.withDrums = false; s.accompaniment = AccompStyle::Arpeggio;
        s.colorChords = 0.4f; s.jazzChords = 0.15f; s.ambitus = 0.6f; s.leaps = 0.5f;
        inst("Celesta", "Harfe", "Pizzicato");
        break;
    case Mood::Fireside: // Klavier mit Harfe, leiser Besen-Groove
        s.scale = int(ScaleType::Major); s.bpm = 74; s.melodyDensity = 0.38f; s.syncopation = 0.25f;
        s.energy = 0.3f; s.creativity = 0.35f; s.drums = DrumStyle::Ballad; s.accompaniment = AccompStyle::Broken;
        s.harmonicRhythm = 1; s.repetition = 0.7f; s.ambitus = 0.45f; s.leaps = 0.4f; s.jazzChords = 0.35f;
        s.colorChords = 0.3f; s.groove = 1; s.grooveAmount = 0.5f; s.swing = 0.2f;
        inst("Piano", "Harfe", "Kontrabass");
        break;
    case Mood::Waltz: // wie "Walzer": Orchester im 3/4-Takt, aber ruhiger
        s.scale = int(ScaleType::Major); s.bpm = 144; s.beatsPerBar = 3; s.melodyDensity = 0.45f;
        s.syncopation = 0.05f; s.energy = 0.42f; s.creativity = 0.35f; s.colorChords = 0.35f; s.jazzChords = 0.2f;
        s.ambitus = 0.6f; s.ensemble = Ensemble::Orchestra; s.orchStyle = 4; s.orchFullness = 0.45f;
        break;
    case Mood::WinterEve: // wie "Weihnachtlich" (ohne Weihnachtslieder): Celesta, Klavier, leichter Swing
        s.scale = int(ScaleType::Major); s.bpm = 98; s.melodyDensity = 0.5f; s.syncopation = 0.15f;
        s.energy = 0.4f; s.creativity = 0.3f; s.drums = DrumStyle::Ballad; s.swing = 0.3f;
        s.jazzChords = 0.35f; s.colorChords = 0.4f; s.repetition = 0.7f; s.ambitus = 0.55f;
        inst("Celesta", "Piano", "Kontrabass");
        break;
    case Mood::Mist: // wie "Weltraum", wärmer: Glocken über Flächen, sehr langsame Akkorde
        s.scale = int(ScaleType::Lydian); s.bpm = 68; s.melodyDensity = 0.25f; s.syncopation = 0.05f;
        s.energy = 0.28f; s.creativity = 0.45f; s.withDrums = false; s.accompaniment = AccompStyle::Pad;
        s.harmonicRhythm = 1; s.ambitus = 0.6f; s.leaps = 0.5f; s.repetition = 0.6f; s.colorChords = 0.45f;
        s.jazzChords = 0.35f; s.humanize = 0.4f;
        inst("Glocken", "Pad", "Kontrabass");
        break;
    case Mood::Cafe: // wie "Paris (Musette)", gemütlicher
        s.scale = int(ScaleType::HarmonicMinor); s.bpm = 150; s.beatsPerBar = 3; s.melodyDensity = 0.55f;
        s.syncopation = 0.1f; s.energy = 0.42f; s.creativity = 0.35f; s.withDrums = false;
        s.accompaniment = AccompStyle::Broken; s.bass = BassStyle::RootFifth; s.jazzChords = 0.3f;
        s.colorChords = 0.35f; s.leaps = 0.45f; s.repetition = 0.6f; s.swing = 0.2f;
        inst("Akkordeon", "Gitarre", "Kontrabass");
        break;
    case Mood::Lofi: // wie "Lofi / Chill"
        s.scale = int(ScaleType::Dorian); s.bpm = 80; s.melodyDensity = 0.4f; s.syncopation = 0.45f;
        s.energy = 0.32f; s.creativity = 0.45f; s.drums = DrumStyle::HalfTime; s.swing = 0.55f; s.humanize = 0.6f;
        s.jazzChords = 0.85f; s.colorChords = 0.3f; s.repetition = 0.7f; s.harmonicRhythm = 2;
        s.groove = 1; s.grooveAmount = 0.75f;
        inst("Gitarre", "E-Piano", "Kontrabass");
        break;
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::puts("make_songs <wav-ordner> <song-ordner> [nur-index]");
        return 1;
    }
    registerBuiltinInstruments();
    const std::string wavDir = argv[1];
    const std::string songDir = argv[2];
    const int only = argc > 3 ? std::atoi(argv[3]) : -1;
    int i = 0;
    for (const SongDef& d : kSongs) {
        if (only >= 0 && i++ != only) {
            continue;
        }
        GeneratorSettings gs;
        apply(gs, d.mood);
        gs.seed = d.seed;
        gs.lengthSeconds = d.seconds;
        GenerationInfo info;
        Song song = generateSong(gs, &info);
        song.title = d.title;
        std::printf("%s | %s | %.0f BPM | %.0f s | %s\n", d.title, info.key.c_str(), info.bpm, song.durationSeconds(),
                    info.structure.c_str());
        std::string err;
        if (!saveSongFile(songDir + "/" + d.file + ".mesong", song, &gs, &err)) {
            std::printf("  Song-Datei: %s\n", err.c_str());
        }
        AudioEngine offline;
        offline.loadSong(song);
        if (!offline.renderToWav(wavDir + "/" + d.file + ".wav", 4.0, 44100)) {
            std::printf("  WAV fehlgeschlagen\n");
            return 1;
        }
        std::printf("%s|%s|%s\n", d.file, d.title, d.seasons); // Zeile für playlist.txt
    }
    return 0;
}
