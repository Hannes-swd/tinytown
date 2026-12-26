#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct SDL_AudioStream;

namespace tt {

// Kurze Geräusche (im Code synthetisiert, siehe SoundSynth.cpp)
enum class Sfx : uint8_t {
    Click,    // Knopf in der Oberfläche
    Open,     // Fenster/Menü auf
    Road,     // Straße gesetzt
    Build,    // Grundstück/Haus/Ausbau (Hammerschläge)
    Demolish, // Abriss (Bröckeln)
    Bell,     // Kirchenglocke (ein Schlag)
    Step,     // ein Schritt im Schnee (Ego-Modus)
    Count
};

// Dauerschleifen der Umgebung, Lautstärke wird jedes Bild neu gesetzt und weich angeglichen
enum class Layer : uint8_t {
    Wind,
    Traffic, // Stadtrauschen/Motoren
    Steps,   // Schritte vieler Leute im Schnee
    Siren,   // Martinshorn
    Barrier, // Bahnübergang (Glocke)
    Engine,  // Motor des eigenen Autos (Tonhöhe folgt der Drehzahl)
    Count
};

// Audio-Ausgabe über SDL3: Musik (MP3 aus assets/music, über miniaudio dekodiert),
// Geräusche und Umgebungs-Schleifen. Gemischt im Audio-Thread.
class Audio {
public:
    Audio();
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    bool start();

    // Lautstärken 0..1
    void setVolumes(float master, float music, float sfx, float ambience);

    // Musik: Liste aus <dir>/playlist.txt (Zeilen "datei|Titel|winter,autumn")
    void loadPlaylist(const std::string& dir);
    // Jahreszeit für die Auswahl ("winter", "spring", "summer", "autumn"); leer = alle
    void setSeason(const std::string& season);
    // Hauptthread, jedes Bild: nächstes Stück vorbereiten, Pausen zwischen Stücken
    void update(float dt);
    // Aktuelles Stück (leer = Pause zwischen Stücken)
    std::string nowPlaying() const;
    // Sofort zum nächsten Stück (mit kurzem Ausblenden)
    void skipSong();

    // Geräusch abspielen; pan -1 links .. 1 rechts
    void play(Sfx sfx, float gain = 1.0f, float pan = 0.0f, float pitch = 1.0f);
    // Ziel-Lautstärke einer Umgebungs-Schleife
    void setLayer(Layer layer, float gain, float pan = 0.0f, float rate = 1.0f);

private:
    struct Buffer {
        std::vector<float> data; // mono, 48 kHz
    };
    struct Voice {
        const Buffer* buf = nullptr;
        double pos = 0.0;
        float step = 1.0f;
        float gain = 1.0f;
        float pan = 0.0f;
    };
    struct LoopState {
        float target = 0.0f, gain = 0.0f;
        float targetPan = 0.0f, pan = 0.0f;
        float targetRate = 1.0f, rate = 1.0f; // Abspieltempo
        double pos = 0.0;
    };
    struct Song {
        std::string file, title;
        std::vector<std::string> seasons;
    };
    struct Track; // Dekoder (miniaudio)

    static void callback(void* user, SDL_AudioStream* stream, int additional, int total);
    void mix(float* out, int frames);
    void mixMusic(float* out, int frames);
    void startNextSong();

    SDL_AudioStream* m_stream = nullptr;
    mutable std::mutex m_mutex;
    std::array<Buffer, static_cast<size_t>(Sfx::Count)> m_sfx;
    std::array<Buffer, static_cast<size_t>(Layer::Count)> m_loops;
    std::array<LoopState, static_cast<size_t>(Layer::Count)> m_loopState;
    std::vector<Voice> m_voices;
    std::vector<float> m_scratch;

    std::atomic<float> m_master{0.8f}, m_music{0.6f}, m_sfxVol{0.8f}, m_ambience{0.7f};

    // Musik
    std::string m_dir;
    std::vector<Song> m_songs;
    std::string m_season = "winter";
    std::vector<int> m_order; // gemischte Reihenfolge
    size_t m_orderPos = 0;
    int m_lastSong = -1;
    std::unique_ptr<Track> m_track;   // spielt (nur unter m_mutex anfassen)
    std::unique_ptr<Track> m_retired; // fertig, wird im Hauptthread freigegeben
    float m_gap = 4.0f;               // Sekunden bis zum nächsten Stück
    bool m_skip = false;
    std::string m_title;
    uint32_t m_rng = 12345u;
};

// Gemeinsame Ausgabe (nullptr, solange kein Ton läuft); Kurzform für Geräusche aus der Oberfläche
Audio* audio();
void setAudio(Audio* a);
inline void playSfx(Sfx s, float gain = 1.0f, float pan = 0.0f) {
    if (Audio* a = audio()) {
        a->play(s, gain, pan);
    }
}

// Synthese der Geräusche und Schleifen (SoundSynth.cpp), 48 kHz mono
std::vector<float> synthSfx(Sfx s);
std::vector<float> synthLoop(Layer l);

} // namespace tt
