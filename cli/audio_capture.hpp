#pragma once

class AudioCaptureScope {
public:
    explicit AudioCaptureScope(std::vector<int16_t>& samples) { captured_audio = &samples; }
    ~AudioCaptureScope() { captured_audio = nullptr; }
    AudioCaptureScope(const AudioCaptureScope&) = delete;
    AudioCaptureScope& operator=(const AudioCaptureScope&) = delete;
};

static std::vector<uint8_t> stereo_wav(const std::vector<int16_t>& samples, uint32_t rate) {
    uint32_t data_size = static_cast<uint32_t>(samples.size() * 2);
    std::vector<uint8_t> wav;
    wav.reserve(44 + data_size);
    auto tag = [&](const char* value) { wav.insert(wav.end(), value, value + 4); };
    auto little_endian = [&](uint32_t value, unsigned size) {
        for (unsigned byte = 0; byte < size; ++byte) wav.push_back(uint8_t(value >> (byte * 8)));
    };
    tag("RIFF"); little_endian(36 + data_size, 4); tag("WAVE");
    tag("fmt "); little_endian(16, 4); little_endian(1, 2); little_endian(2, 2);
    little_endian(rate, 4); little_endian(rate * 4, 4); little_endian(4, 2); little_endian(16, 2);
    tag("data"); little_endian(data_size, 4);
    for (auto sample : samples) little_endian(uint16_t(sample), 2);
    return wav;
}

static json capture_audio(const json& request) {
    require_rom();
    const auto frames = bounded(request, "frames", 3600);
    if (!frames) throw Error("OUT_OF_RANGE", "audio.capture requires 1..3600 frames");
    const auto path = output_path(request);
    const auto overwrite = request.value("overwrite", false);
    if (fs::exists(path) && !overwrite) throw Error("FILE_EXISTS", "Pass overwrite=true to replace file");
    retro_system_av_info info{};
    retro_get_system_av_info(&info);
    const auto rate = static_cast<uint32_t>(info.timing.sample_rate);
    std::vector<int16_t> samples;
    {
        AudioCaptureScope capture(samples);
        for (uint64_t elapsed = 0; elapsed < frames; ++elapsed) { retro_run(); ++frame; }
    }
    if (samples.empty()) throw Error("NO_AUDIO", "Core produced no audio samples");
    write_file(path, stereo_wav(samples, rate), overwrite);
    return {{"path", request.at("path")}, {"frames_executed", frames}, {"frame", frame},
            {"sample_rate", rate}, {"channels", 2}, {"sample_frames", samples.size() / 2}};
}
