#include "hind/Audio.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace hind {

namespace {
uint32_t rd32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24); }
uint16_t rd16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
constexpr size_t kMaxFrames = size_t(1) << 26;
}  // namespace

Result decodeWav(const std::vector<uint8_t>& b, PcmClip& out) {
    if (b.size() < 44) return Result::Fail("ملف WAV صغير أو مبتور");
    if (std::memcmp(b.data(), "RIFF", 4) != 0 || std::memcmp(b.data() + 8, "WAVE", 4) != 0) return Result::Fail("ليس ملف WAV صالحاً");
    size_t pos = 12; bool haveFmt = false;
    int fmt = 0, ch = 0, rate = 0, bits = 0, align = 0;
    while (pos + 8 <= b.size()) {
        uint32_t sz = rd32(&b[pos + 4]); const uint8_t* body = &b[pos + 8];
        size_t avail = b.size() - (pos + 8);
        if (std::memcmp(&b[pos], "fmt ", 4) == 0) {
            if (sz < 16 || sz > avail) return Result::Fail("كتلة fmt تالفة");
            fmt = rd16(body); ch = rd16(body + 2); rate = static_cast<int>(rd32(body + 4)); align = rd16(body + 12); bits = rd16(body + 14); haveFmt = true;
        } else if (std::memcmp(&b[pos], "data", 4) == 0) {
            if (!haveFmt) return Result::Fail("كتلة data قبل fmt");
            if (sz > avail) return Result::Fail("كتلة data أكبر من الملف (مبتور)");
            if (ch < 1 || ch > 8) return Result::Fail("عدد قنوات غير مدعوم");
            if (rate < 1000 || rate > 384000) return Result::Fail("معدل عيّنات غير مدعوم");
            bool isFloat = (fmt == 3);
            if (!(fmt == 1 || fmt == 3)) return Result::Fail("ترميز WAV غير مدعوم (PCM وfloat فقط)");
            if (isFloat ? bits != 32 : !(bits == 8 || bits == 16 || bits == 24 || bits == 32)) return Result::Fail("عمق عيّنة غير مدعوم");
            if (align != ch * bits / 8) return Result::Fail("block align لا يطابق القنوات والعمق");
            size_t frames = sz / static_cast<size_t>(align);
            if (frames == 0 || frames > kMaxFrames) return Result::Fail("طول الصوت غير صالح");
            PcmClip c; c.channels = ch; c.sampleRate = rate; c.samples.resize(frames * static_cast<size_t>(ch));
            const uint8_t* d = body; size_t n = frames * static_cast<size_t>(ch); int bps = bits / 8;
            for (size_t i = 0; i < n; ++i, d += bps) {
                float v;
                if (isFloat) { uint32_t u = rd32(d); float f; std::memcpy(&f, &u, 4); v = std::isfinite(f) ? std::max(-1.f, std::min(1.f, f)) : 0.f; }
                else if (bits == 8) v = (static_cast<int>(d[0]) - 128) / 128.0f;
                else if (bits == 16) v = static_cast<int16_t>(rd16(d)) / 32768.0f;
                else if (bits == 24) { int32_t x = d[0] | (d[1] << 8) | (d[2] << 16); if (x & 0x800000) x |= ~0xFFFFFF; v = x / 8388608.0f; }
                else v = static_cast<int32_t>(rd32(d)) / 2147483648.0f;
                c.samples[i] = v;
            }
            out = std::move(c); return Result::Ok();
        }
        size_t adv = static_cast<size_t>(sz) + (sz & 1);
        if (adv > avail) break;
        pos += 8 + adv;
    }
    return Result::Fail("لا توجد كتلة data");
}

int AudioMixer::play(std::shared_ptr<const PcmClip> clip, float gain, float pan, bool loop) {
    if (!clip || clip->frames() == 0 || clip->sampleRate <= 0 || clip->channels < 1 || clip->channels > 8) return 0;
    if (!std::isfinite(gain) || !std::isfinite(pan) || gain < 0) return 0;
    if (voices_.size() >= maxVoices_) return 0;
    Voice v{nextId_++, std::move(clip), std::min(gain, 8.0f), std::max(-1.0f, std::min(1.0f, pan)), loop, 0.0};
    voices_.push_back(std::move(v)); return voices_.back().id;
}
bool AudioMixer::stop(int id) {
    for (size_t i = 0; i < voices_.size(); ++i) if (voices_[i].id == id) { voices_.erase(voices_.begin() + static_cast<long>(i)); return true; }
    return false;
}
void AudioMixer::stopAll() { voices_.clear(); }
void AudioMixer::setMasterGain(float g) { master_ = std::isfinite(g) ? std::max(0.0f, std::min(g, 8.0f)) : 1.0f; }

void AudioMixer::render(float* out, size_t frames, int outRate) {
    if (!out) return;
    std::fill(out, out + frames * 2, 0.0f);
    if (outRate <= 0) return;
    for (auto& v : voices_) {
        const PcmClip& c = *v.clip; const double n = static_cast<double>(c.frames());
        const double step = static_cast<double>(c.sampleRate) / outRate; const int ch = c.channels;
        const float lg = v.gain * (v.pan <= 0 ? 1.0f : 1.0f - v.pan), rg = v.gain * (v.pan >= 0 ? 1.0f : 1.0f + v.pan);
        auto sampleAt = [&](size_t frame, int chan) -> float {
            if (frame >= c.frames()) { if (!v.loop) return 0.0f; frame %= c.frames(); }
            return c.samples[frame * static_cast<size_t>(ch) + static_cast<size_t>(chan)];
        };
        for (size_t f = 0; f < frames; ++f) {
            if (v.pos >= n) { if (v.loop) v.pos = std::fmod(v.pos, n); else break; }
            size_t i0 = static_cast<size_t>(v.pos); float fr = static_cast<float>(v.pos - static_cast<double>(i0));
            float l, r;
            auto mix = [&](int chan) { return sampleAt(i0, chan) * (1 - fr) + sampleAt(i0 + 1, chan) * fr; };
            if (ch == 1) l = r = mix(0); else { l = mix(0); r = mix(1); }
            out[2 * f] += l * lg; out[2 * f + 1] += r * rg;
            v.pos += step;
        }
    }
    for (size_t i = 0; i < frames * 2; ++i) out[i] = std::max(-1.0f, std::min(1.0f, out[i] * master_));
    voices_.erase(std::remove_if(voices_.begin(), voices_.end(), [](const Voice& v) { return !v.loop && v.pos >= static_cast<double>(v.clip->frames()); }), voices_.end());
}

Json AudioSource::serialize() const {
    Json j = Json::object();
    j.set("clip", Json(clip.isNull() ? std::string() : clip.toString())); j.set("volume", Json(volume)); j.set("loop", Json(loop)); j.set("playOnStart", Json(playOnStart));
    return j;
}
bool AudioSource::deserialize(const Json& d, std::string* err) {
    AudioSource t; std::string g = d.at("clip").asString("");
    if (!g.empty() && !Guid::parse(g, t.clip)) { if (err) *err = "معرّف المقطع الصوتي غير صالح"; return false; }
    if (d.has("volume")) { if (!d.at("volume").isNumber()) { if (err) *err = "volume يجب أن يكون رقماً"; return false; } t.volume = d.at("volume").asFloat(); }
    if (!std::isfinite(t.volume) || t.volume < 0 || t.volume > 8) { if (err) *err = "volume خارج المدى"; return false; }
    t.loop = d.at("loop").asBool(false); t.playOnStart = d.at("playOnStart").asBool(false);
    t.owner_ = owner_; *this = t; return true;
}

}  // namespace hind
