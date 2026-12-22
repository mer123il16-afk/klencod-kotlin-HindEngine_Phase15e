#pragma once
// الصوت (المرحلة 10): فك WAV ومازج (Mixer) نقي قابل للاختبار على المضيف.
// تشغيل الصوت الفعلي على الأجهزة (AAudio/Oboe) يستهلك AudioMixer::render ولم يُجرَّب على جهاز.
#include <cstdint>
#include <memory>
#include <vector>

#include "hind/Component.h"
#include "hind/FileSystem.h"

namespace hind {

struct PcmClip {
    int channels = 0, sampleRate = 0;
    std::vector<float> samples;   // متشابك (interleaved) بقيم [-1,1]
    size_t frames() const { return channels > 0 ? samples.size() / static_cast<size_t>(channels) : 0; }
};

// WAV: PCM بعمق 8/16/24/32 وfloat32، قنوات 1..8، معدل 1000..384000. يرفض الملفات التالفة أو المبتورة.
Result decodeWav(const std::vector<uint8_t>& bytes, PcmClip& out);

class AudioMixer {
public:
    // يعيد معرّف الصوت (>0) أو 0 عند الفشل (مقطع فارغ، ممتلئ، قيم غير صالحة). pan ∈ [-1,1].
    int play(std::shared_ptr<const PcmClip> clip, float gain, float pan, bool loop);
    bool stop(int id);
    void stopAll();
    size_t activeVoices() const { return voices_.size(); }
    void setMasterGain(float g);
    void setMaxVoices(size_t n) { maxVoices_ = n < 1 ? 1 : (n > 256 ? 256 : n); }
    // يملأ out (ستيريو متشابك، frames*2) ويستبدل محتواه؛ يقصّ إلى [-1,1]. المقاطع غير المكرّرة تنتهي وتُزال.
    void render(float* out, size_t frames, int outRate);
private:
    struct Voice { int id; std::shared_ptr<const PcmClip> clip; float gain, pan; bool loop; double pos; };
    std::vector<Voice> voices_;
    int nextId_ = 1;
    float master_ = 1.0f;
    size_t maxVoices_ = 32;
};

class AudioSource : public Component {
public:
    Guid clip;
    float volume = 1.0f;
    bool loop = false, playOnStart = false;
    const char* typeName() const override { return "AudioSource"; }
    Json serialize() const override;
    bool deserialize(const Json& d, std::string* err) override;
    std::unique_ptr<Component> clone() const override { return std::make_unique<AudioSource>(*this); }
};

}  // namespace hind
