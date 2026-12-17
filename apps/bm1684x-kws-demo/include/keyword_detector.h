#ifndef BM1684X_KWS_KEYWORD_DETECTOR_H_
#define BM1684X_KWS_KEYWORD_DETECTOR_H_

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace bm_kws {

struct DetectorConfig {
  // Directory with encoder.int8.onnx, decoder.onnx, joiner.int8.onnx, tokens.txt
  std::string model_dir;
  // CPU ONNX Runtime intra-op threads.
  int32_t num_threads = 2;
  // KWS decoding parameters (sherpa-onnx keyword spotter).
  float score = 1.0F;
  float threshold = 0.25F;
  int32_t trailing_blanks = 2;
  int32_t max_active_paths = 4;
  // Fixed input gain in dB applied before feature extraction (0..40).
  float gain_db = 0.0F;
  // Audio chunk length fed to the spotter per decode step (10..1000 ms).
  int32_t chunk_ms = 100;
  // Print sherpa-onnx model debug information.
  bool debug = false;
};

struct KeywordEvent {
  // Caller-defined id passed to RegisterKeyword().
  std::string id;
  // Display text after '@' in the registered keyword line.
  std::string keyword;
  // Keyword line as registered, e.g. "x iǎo h uì @小慧".
  std::string keyword_line;
  // Audio time in seconds when the trigger was reported.
  double time_seconds = 0.0;
  // Segment start time reported by sherpa-onnx for this trigger.
  double start_time_seconds = 0.0;
  // Raw sherpa-onnx keyword result JSON (may be empty).
  std::string json;
};

using KeywordCallback = std::function<void(const KeywordEvent &)>;

// Streaming multi-keyword detector. Inference runs on CPU via ONNX Runtime.
// FeedAudio()/FeedPcm16() are synchronous and invoke callbacks on the same
// thread.
class KeywordDetector {
 public:
  explicit KeywordDetector(const DetectorConfig &config);
  ~KeywordDetector();
  KeywordDetector(const KeywordDetector &) = delete;
  KeywordDetector &operator=(const KeywordDetector &) = delete;

  // Registers one keyword and its callback before Start().
  // keyword_line uses sherpa-onnx KWS syntax: "<tokens> @<display>", e.g.
  //   "x iǎo h uì x iǎo h uì @小慧小慧"
  // Optional ":score" / "#threshold" modifiers are passed to sherpa-onnx.
  // Both id and display name must be non-empty and unique.
  void RegisterKeyword(const std::string &id, const std::string &keyword_line,
                       KeywordCallback callback);

  // Builds the spotter and stream from all registered keywords. Call once.
  void Start();

  // Feeds 16 kHz mono float PCM in [-1, 1].
  void FeedAudio(const float *samples, int32_t num_samples,
                 int32_t sample_rate = 16000);

  // Feeds 16 kHz mono signed 16-bit PCM (e.g. arecord raw output).
  void FeedPcm16(const int16_t *samples, int32_t num_samples);

  // Flushes buffered audio after the last Feed*() call (zero-pads the final
  // partial chunk so it is decoded).
  void Flush();

  // Resets the streaming state and buffered audio.
  void Reset();

  double audio_seconds() const;
  bool started() const;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace bm_kws

#endif  // BM1684X_KWS_KEYWORD_DETECTOR_H_
