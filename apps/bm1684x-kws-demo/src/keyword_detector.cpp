#include "keyword_detector.h"

#include <sys/stat.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "sherpa-onnx/c-api/cxx-api.h"

namespace bm_kws {
namespace {

constexpr int32_t kSampleRate = 16000;

std::string JoinPath(const std::string &dir, const char *name) {
  if (dir.empty() || dir.back() == '/') return dir + name;
  return dir + "/" + name;
}

void RequireFile(const std::string &path, const char *name) {
  struct stat st;
  if (path.empty() || stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
    throw std::invalid_argument(std::string("missing ") + name + ": " + path);
  }
}

std::string Trim(const std::string &s) {
  const char *ws = " \t\r\n";
  size_t begin = s.find_first_not_of(ws);
  if (begin == std::string::npos) return {};
  size_t end = s.find_last_not_of(ws);
  return s.substr(begin, end - begin + 1);
}

struct RegisteredKeyword {
  std::string id;
  std::string line;
  std::string display;
  KeywordCallback callback;
};

}  // namespace

class KeywordDetector::Impl {
 public:
  explicit Impl(const DetectorConfig &config) : config_(config) {
    if (config_.model_dir.empty()) {
      throw std::invalid_argument("model_dir must not be empty");
    }
    encoder_ = JoinPath(config_.model_dir, "encoder.int8.onnx");
    decoder_ = JoinPath(config_.model_dir, "decoder.onnx");
    joiner_ = JoinPath(config_.model_dir, "joiner.int8.onnx");
    tokens_ = JoinPath(config_.model_dir, "tokens.txt");
    RequireFile(encoder_, "KWS encoder");
    RequireFile(decoder_, "KWS decoder");
    RequireFile(joiner_, "KWS joiner");
    RequireFile(tokens_, "KWS tokens");
    if (config_.num_threads < 1) {
      throw std::invalid_argument("num_threads must be >= 1");
    }
    if (config_.chunk_ms < 10 || config_.chunk_ms > 1000) {
      throw std::invalid_argument("chunk_ms must be in [10, 1000]");
    }
    if (config_.gain_db < 0.0F || config_.gain_db > 40.0F) {
      throw std::invalid_argument("gain_db must be in [0, 40]");
    }
    if (config_.trailing_blanks < 0 || config_.max_active_paths < 1) {
      throw std::invalid_argument("invalid trailing_blanks/max_active_paths");
    }
    chunk_samples_ = kSampleRate * config_.chunk_ms / 1000;
    gain_ = std::pow(10.0F, config_.gain_db / 20.0F);
  }

  void RegisterKeyword(const std::string &id, const std::string &keyword_line,
                       KeywordCallback callback) {
    if (started_) {
      throw std::logic_error("RegisterKeyword() must be called before Start()");
    }
    std::string trimmed_id = Trim(id);
    std::string line = Trim(keyword_line);
    if (trimmed_id.empty()) throw std::invalid_argument("keyword id is empty");
    if (!callback) throw std::invalid_argument("keyword callback is empty");
    size_t at = line.rfind('@');
    if (at == std::string::npos) {
      throw std::invalid_argument("keyword line must contain '@<display>': " +
                                  keyword_line);
    }
    std::string token_part = Trim(line.substr(0, at));
    std::string display = Trim(line.substr(at + 1));
    if (token_part.empty() || display.empty()) {
      throw std::invalid_argument("invalid keyword line: " + keyword_line);
    }
    if (ids_.count(trimmed_id)) {
      throw std::invalid_argument("duplicate keyword id: " + trimmed_id);
    }
    if (displays_.count(display)) {
      throw std::invalid_argument("duplicate keyword display name: " + display);
    }
    ids_.insert(trimmed_id);
    displays_.insert(display);
    entries_.push_back({trimmed_id, line, display, std::move(callback)});
  }

  void Start() {
    if (started_) throw std::logic_error("Start() already called");
    if (entries_.empty()) throw std::invalid_argument("no keyword registered");

    std::string keywords_buf;
    for (const auto &entry : entries_) {
      keywords_buf += entry.line;
      keywords_buf += '\n';
    }

    sherpa_onnx::cxx::KeywordSpotterConfig config;
    config.feat_config.sample_rate = kSampleRate;
    config.feat_config.feature_dim = 80;
    config.model_config.transducer.encoder = encoder_;
    config.model_config.transducer.decoder = decoder_;
    config.model_config.transducer.joiner = joiner_;
    config.model_config.tokens = tokens_;
    config.model_config.num_threads = config_.num_threads;
    config.model_config.provider = "cpu";
    config.model_config.debug = config_.debug;
    config.keywords_buf = std::move(keywords_buf);
    config.keywords_score = config_.score;
    config.keywords_threshold = config_.threshold;
    config.num_trailing_blanks = config_.trailing_blanks;
    config.max_active_paths = config_.max_active_paths;

    kws_ = std::make_unique<sherpa_onnx::cxx::KeywordSpotter>(
        sherpa_onnx::cxx::KeywordSpotter::Create(config));
    if (!kws_->Get()) throw std::runtime_error("failed to create KeywordSpotter");
    stream_ = std::make_unique<sherpa_onnx::cxx::OnlineStream>(
        kws_->CreateStream());
    if (!stream_->Get()) throw std::runtime_error("failed to create KeywordStream");

    for (const auto &entry : entries_) {
      callback_by_display_[entry.display] = &entry;
    }
    pending_.clear();
    pending_.reserve(static_cast<size_t>(chunk_samples_));
    audio_seconds_ = 0.0;
    started_ = true;
  }

  void FeedAudio(const float *samples, int32_t num_samples, int32_t sample_rate) {
    if (!started_) throw std::logic_error("Start() must be called before feeding");
    if (!samples || num_samples <= 0) return;
    if (sample_rate != kSampleRate) {
      throw std::invalid_argument("only 16 kHz audio is supported");
    }
    int32_t offset = 0;
    while (offset < num_samples) {
      int32_t remaining = num_samples - offset;
      int32_t needed = chunk_samples_ - static_cast<int32_t>(pending_.size());
      int32_t take = std::min(remaining, needed);
      for (int32_t i = 0; i < take; ++i) {
        float value = samples[offset + i] * gain_;
        if (value > 1.0F) value = 1.0F;
        if (value < -1.0F) value = -1.0F;
        pending_.push_back(value);
      }
      offset += take;
      if (static_cast<int32_t>(pending_.size()) == chunk_samples_) {
        ProcessChunk();
      }
    }
  }

  void FeedPcm16(const int16_t *samples, int32_t num_samples) {
    if (!started_) throw std::logic_error("Start() must be called before feeding");
    if (!samples || num_samples <= 0) return;
    std::vector<float> tmp(static_cast<size_t>(num_samples));
    for (int32_t i = 0; i < num_samples; ++i) {
      tmp[i] = static_cast<float>(samples[i]) / 32768.0F;
    }
    FeedAudio(tmp.data(), num_samples, kSampleRate);
  }

  void Reset() {
    if (!started_) return;
    pending_.clear();
    audio_seconds_ = 0.0;
    kws_->Reset(stream_.get());
  }

  void Flush() {
    if (!started_ || pending_.empty()) return;
    pending_.resize(static_cast<size_t>(chunk_samples_), 0.0F);
    ProcessChunk();
  }

  double audio_seconds() const { return audio_seconds_; }
  bool started() const { return started_; }

 private:
  void ProcessChunk() {
    audio_seconds_ +=
        static_cast<double>(pending_.size()) / static_cast<double>(kSampleRate);
    stream_->AcceptWaveform(kSampleRate, pending_.data(),
                            static_cast<int32_t>(pending_.size()));
    pending_.clear();

    while (kws_->IsReady(stream_.get())) {
      kws_->Decode(stream_.get());
      sherpa_onnx::cxx::KeywordResult result =
          kws_->GetResult(stream_.get());
      if (result.keyword.empty()) continue;

      auto it = callback_by_display_.find(result.keyword);
      if (it == callback_by_display_.end()) {
        std::fprintf(stderr, "[bmkws] unmapped keyword result: %s\n",
                     result.keyword.c_str());
        kws_->Reset(stream_.get());
        continue;
      }

      const RegisteredKeyword &entry = *it->second;
      KeywordEvent event;
      event.id = entry.id;
      event.keyword = result.keyword;
      event.keyword_line = entry.line;
      event.time_seconds = audio_seconds_;
      event.start_time_seconds = result.start_time;
      event.json = std::move(result.json);
      kws_->Reset(stream_.get());
      entry.callback(event);
    }
  }

  DetectorConfig config_;
  std::string encoder_;
  std::string decoder_;
  std::string joiner_;
  std::string tokens_;
  int32_t chunk_samples_ = 1600;
  float gain_ = 1.0F;
  bool started_ = false;
  double audio_seconds_ = 0.0;
  std::vector<float> pending_;
  std::vector<RegisteredKeyword> entries_;
  std::unordered_set<std::string> ids_;
  std::unordered_set<std::string> displays_;
  std::unordered_map<std::string, const RegisteredKeyword *>
      callback_by_display_;
  std::unique_ptr<sherpa_onnx::cxx::KeywordSpotter> kws_;
  std::unique_ptr<sherpa_onnx::cxx::OnlineStream> stream_;
};

KeywordDetector::KeywordDetector(const DetectorConfig &config)
    : impl_(std::make_unique<Impl>(config)) {}
KeywordDetector::~KeywordDetector() = default;

void KeywordDetector::RegisterKeyword(const std::string &id,
                                      const std::string &keyword_line,
                                      KeywordCallback callback) {
  impl_->RegisterKeyword(id, keyword_line, std::move(callback));
}

void KeywordDetector::Start() { impl_->Start(); }

void KeywordDetector::FeedAudio(const float *samples, int32_t num_samples,
                                int32_t sample_rate) {
  impl_->FeedAudio(samples, num_samples, sample_rate);
}

void KeywordDetector::FeedPcm16(const int16_t *samples, int32_t num_samples) {
  impl_->FeedPcm16(samples, num_samples);
}

void KeywordDetector::Flush() { impl_->Flush(); }
void KeywordDetector::Reset() { impl_->Reset(); }
double KeywordDetector::audio_seconds() const { return impl_->audio_seconds(); }
bool KeywordDetector::started() const { return impl_->started(); }

}  // namespace bm_kws
