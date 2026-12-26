#include "audio/Audio.h"

#include "audio/MiniaudioConfig.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace tt {

namespace {
constexpr int kRate = 48000;
constexpr size_t kMaxVoices = 24;
Audio* g_audio = nullptr;

float rand01(uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return static_cast<float>(s >> 8) / 16777216.0f;
}
} // namespace

Audio* audio() { return g_audio; }
void setAudio(Audio* a) { g_audio = a; }

struct Audio::Track {
    ma_decoder decoder{};
    bool ok = false;
    bool done = false;
    bool fadingOut = false;
    float fade = 0.0f; // Einblenden 0 -> 1, beim Überspringen wieder -> 0
    ~Track() {
        if (ok) {
            ma_decoder_uninit(&decoder);
        }
    }
};

Audio::Audio() {
    for (size_t i = 0; i < m_sfx.size(); ++i) {
        m_sfx[i].data = synthSfx(static_cast<Sfx>(i));
    }
    for (size_t i = 0; i < m_loops.size(); ++i) {
        m_loops[i].data = synthLoop(static_cast<Layer>(i));
    }
    m_voices.reserve(kMaxVoices);
    m_rng ^= static_cast<uint32_t>(SDL_GetTicksNS());
}

Audio::~Audio() {
    if (g_audio == this) {
        g_audio = nullptr;
    }
    if (m_stream) {
        SDL_DestroyAudioStream(m_stream); // hält den Audio-Thread an
        m_stream = nullptr;
    }
    m_track.reset();
    m_retired.reset();
}

bool Audio::start() {
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        std::fprintf(stderr, "[Audio] SDL_INIT_AUDIO: %s\n", SDL_GetError());
        return false;
    }
    SDL_AudioSpec spec{SDL_AUDIO_F32, 2, kRate};
    m_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &Audio::callback, this);
    if (!m_stream) {
        std::fprintf(stderr, "[Audio] Kein Audiogeraet: %s\n", SDL_GetError());
        return false;
    }
    SDL_ResumeAudioStreamDevice(m_stream);
    return true;
}

void Audio::setVolumes(float master, float music, float sfx, float ambience) {
    m_master = std::clamp(master, 0.0f, 1.0f);
    m_music = std::clamp(music, 0.0f, 1.0f);
    m_sfxVol = std::clamp(sfx, 0.0f, 1.0f);
    m_ambience = std::clamp(ambience, 0.0f, 1.0f);
}

void Audio::loadPlaylist(const std::string& dir) {
    m_dir = dir;
    m_songs.clear();
    std::ifstream in(dir + "/playlist.txt");
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::stringstream ss(line);
        Song s;
        std::string seasons;
        std::getline(ss, s.file, '|');
        std::getline(ss, s.title, '|');
        std::getline(ss, seasons, '|');
        std::stringstream sl(seasons);
        for (std::string w; std::getline(sl, w, ',');) {
            s.seasons.push_back(w);
        }
        if (!s.file.empty()) {
            m_songs.push_back(std::move(s));
        }
    }
    m_order.clear();
    m_orderPos = 0;
    std::fprintf(stderr, "[Audio] %zu Musikstuecke in %s\n", m_songs.size(), dir.c_str());
}

void Audio::setSeason(const std::string& season) {
    if (season != m_season) {
        m_season = season;
        m_order.clear(); // neu mischen, passend zur Jahreszeit
        m_orderPos = 0;
    }
}

std::string Audio::nowPlaying() const {
    std::lock_guard lock(m_mutex);
    return m_title;
}

void Audio::skipSong() { m_skip = true; }

void Audio::startNextSong() {
    if (m_songs.empty()) {
        return;
    }
    if (m_orderPos >= m_order.size()) {
        // Neu mischen: nur Stücke der Jahreszeit, das letzte nicht gleich wieder
        m_order.clear();
        for (int i = 0; i < static_cast<int>(m_songs.size()); ++i) {
            const auto& se = m_songs[static_cast<size_t>(i)].seasons;
            if (m_season.empty() || se.empty() || std::find(se.begin(), se.end(), m_season) != se.end()) {
                m_order.push_back(i);
            }
        }
        if (m_order.empty()) {
            for (int i = 0; i < static_cast<int>(m_songs.size()); ++i) {
                m_order.push_back(i);
            }
        }
        for (size_t i = m_order.size(); i > 1; --i) {
            std::swap(m_order[i - 1], m_order[static_cast<size_t>(rand01(m_rng) * static_cast<float>(i)) % i]);
        }
        if (m_order.size() > 1 && m_order.front() == m_lastSong) {
            std::swap(m_order.front(), m_order.back());
        }
        m_orderPos = 0;
    }
    const int index = m_order[m_orderPos++];
    const Song& song = m_songs[static_cast<size_t>(index)];
    auto track = std::make_unique<Track>();
    ma_decoder_config cfg = ma_decoder_config_init(ma_format_f32, 2, kRate);
    const std::string path = m_dir + "/" + song.file + ".mp3";
    if (ma_decoder_init_file(path.c_str(), &cfg, &track->decoder) != MA_SUCCESS) {
        std::fprintf(stderr, "[Audio] Musik nicht lesbar: %s\n", path.c_str());
        m_gap = 5.0f;
        return;
    }
    track->ok = true;
    m_lastSong = index;
    std::lock_guard lock(m_mutex);
    m_track = std::move(track);
    m_title = song.title;
}

void Audio::update(float dt) {
    std::unique_ptr<Track> old;
    {
        std::lock_guard lock(m_mutex);
        old = std::move(m_retired);
        if (m_track && m_track->done) {
            old = std::move(m_track);
            m_title.clear();
            m_gap = m_skip ? 1.0f : 12.0f + 20.0f * rand01(m_rng); // ruhige Pause zwischen Stücken
            m_skip = false;
        } else if (m_track && m_skip) {
            m_track->fadingOut = true;
        } else if (!m_track && m_skip) {
            m_gap = 0.0f;
            m_skip = false;
        }
    }
    old.reset(); // Dekoder außerhalb der Sperre schließen
    bool haveTrack;
    {
        std::lock_guard lock(m_mutex);
        haveTrack = m_track != nullptr;
    }
    if (!haveTrack && m_stream) {
        m_gap -= dt;
        if (m_gap <= 0.0f) {
            startNextSong();
        }
    }
}

void Audio::play(Sfx sfx, float gain, float pan, float pitch) {
    std::lock_guard lock(m_mutex);
    if (m_voices.size() >= kMaxVoices) {
        m_voices.erase(m_voices.begin());
    }
    Voice v;
    v.buf = &m_sfx[static_cast<size_t>(sfx)];
    v.gain = gain;
    v.pan = std::clamp(pan, -1.0f, 1.0f);
    v.step = pitch;
    m_voices.push_back(v);
}

void Audio::setLayer(Layer layer, float gain, float pan, float rate) {
    std::lock_guard lock(m_mutex);
    LoopState& s = m_loopState[static_cast<size_t>(layer)];
    s.target = std::clamp(gain, 0.0f, 1.5f);
    s.targetPan = std::clamp(pan, -1.0f, 1.0f);
    s.targetRate = std::clamp(rate, 0.25f, 4.0f);
}

void Audio::callback(void* user, SDL_AudioStream* stream, int additional, int /*total*/) {
    Audio* self = static_cast<Audio*>(user);
    const int frames = additional / static_cast<int>(2 * sizeof(float));
    if (frames <= 0) {
        return;
    }
    thread_local std::vector<float> buf;
    buf.assign(static_cast<size_t>(frames) * 2, 0.0f);
    self->mix(buf.data(), frames);
    SDL_PutAudioStreamData(stream, buf.data(), frames * static_cast<int>(2 * sizeof(float)));
}

void Audio::mixMusic(float* out, int frames) {
    Track* t = m_track.get();
    if (!t || t->done) {
        return;
    }
    m_scratch.resize(static_cast<size_t>(frames) * 2);
    ma_uint64 got = 0;
    ma_decoder_read_pcm_frames(&t->decoder, m_scratch.data(), static_cast<ma_uint64>(frames), &got);
    const float vol = m_music.load() * 0.9f;
    const float fadeStep = 1.0f / (kRate * (t->fadingOut ? 1.5f : 2.5f));
    for (ma_uint64 i = 0; i < got; ++i) {
        t->fade = t->fadingOut ? std::max(0.0f, t->fade - fadeStep) : std::min(1.0f, t->fade + fadeStep);
        const float g = vol * t->fade * t->fade;
        out[i * 2] += m_scratch[i * 2] * g;
        out[i * 2 + 1] += m_scratch[i * 2 + 1] * g;
    }
    if (got < static_cast<ma_uint64>(frames) || (t->fadingOut && t->fade <= 0.0f)) {
        t->done = true;
    }
}

void Audio::mix(float* out, int frames) {
    std::lock_guard lock(m_mutex);
    mixMusic(out, frames);

    // Umgebung: Schleifen, Lautstärke weich nachgeführt
    const float amb = m_ambience.load();
    const float smooth = 1.0f - std::exp(-static_cast<float>(frames) / (kRate * 0.35f));
    for (size_t l = 0; l < m_loops.size(); ++l) {
        LoopState& s = m_loopState[l];
        const std::vector<float>& d = m_loops[l].data;
        const float g0 = s.gain;
        const float p0 = s.pan;
        s.gain += (s.target - s.gain) * smooth;
        s.pan += (s.targetPan - s.pan) * smooth;
        const float r0 = s.rate;
        s.rate += (s.targetRate - s.rate) * smooth;
        if (d.empty() || (g0 < 1e-4f && s.gain < 1e-4f)) {
            continue;
        }
        for (int i = 0; i < frames; ++i) {
            const float f = static_cast<float>(i) / static_cast<float>(frames);
            const float g = (g0 + (s.gain - g0) * f) * amb;
            const float p = p0 + (s.pan - p0) * f;
            const size_t k = std::min(static_cast<size_t>(s.pos), d.size() - 1);
            const float fr = static_cast<float>(s.pos - static_cast<double>(k));
            const float x = (d[k] + (d[k + 1 < d.size() ? k + 1 : 0] - d[k]) * fr) * g;
            s.pos += r0 + (s.rate - r0) * f;
            if (s.pos >= static_cast<double>(d.size())) {
                s.pos -= static_cast<double>(d.size());
            }
            out[i * 2] += x * std::sqrt(0.5f * (1.0f - p));
            out[i * 2 + 1] += x * std::sqrt(0.5f * (1.0f + p));
        }
    }

    // Geräusche
    const float sv = m_sfxVol.load();
    for (Voice& v : m_voices) {
        const std::vector<float>& d = v.buf->data;
        const float l = v.gain * sv * std::sqrt(0.5f * (1.0f - v.pan));
        const float r = v.gain * sv * std::sqrt(0.5f * (1.0f + v.pan));
        for (int i = 0; i < frames; ++i) {
            const size_t k = static_cast<size_t>(v.pos);
            if (k + 1 >= d.size()) {
                v.pos = static_cast<double>(d.size());
                break;
            }
            const float fr = static_cast<float>(v.pos - static_cast<double>(k));
            const float x = d[k] + (d[k + 1] - d[k]) * fr;
            out[i * 2] += x * l;
            out[i * 2 + 1] += x * r;
            v.pos += v.step;
        }
    }
    m_voices.erase(std::remove_if(m_voices.begin(), m_voices.end(),
                                  [](const Voice& v) { return v.pos + 1.0 >= static_cast<double>(v.buf->data.size()); }),
                   m_voices.end());

    // Gesamtlautstärke + weiche Begrenzung
    const float master = m_master.load();
    for (int i = 0; i < frames * 2; ++i) {
        const float x = out[i] * master;
        out[i] = x / (1.0f + std::abs(x) * 0.25f) * 1.0f;
    }
}

} // namespace tt
